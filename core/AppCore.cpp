#include "AppCore.h"

#include "platform/DataPaths.h"
#include "interfaces/TextBridge.h"   // D-111：存储根收口+一次性迁移
#include "SettingsStore.h"
#include "CapabilityBus.h"
#include "ExtensionManager.h"
#include "AppShell.h"
#include "CommandChannel.h"
#include "platform/SingleInstanceGuard.h"

#include <QLocalSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <memory>

#include "features/workbuddy/WorkBuddyLinkExtension.h"
#include "features/todo/TodoExtension.h"
#include "integration/TodoIntent.h"
#include "integration/TodoIntentParser.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "features/localfiles/LocalFilesExtension.h"
#include "features/rules/RulesExtension.h"   // D-103 外部规则
#include "features/webread/WebReadExtension.h"   // D-101 网页直读
#include "interfaces/TextCatalog.h"
#include "integration/FeishuConnector.h"
#include "integration/ICredentialStore.h"

namespace DeskMate {

AppCore::AppCore(QObject *parent)
    : QObject(parent)
    , m_textIntent(new TodoIntentParser())
{
}

AppCore::~AppCore()
{
    delete m_textIntent;
    m_textIntent = nullptr;
    if (m_settings)
        m_settings->save();
    // 关键顺序：QObject 子对象按创建顺序销毁（Qt deleteChildren 正序遍历），
    // CapabilityBus 创建早于 ExtensionManager，因此会先被销毁；
    // 而扩展析构时会向 bus 注销数据源——必须在 bus 仍存活时先行关闭扩展。
    // 派生类析构体运行时所有子对象尚未销毁，是唯一安全的关闭时机。
    if (m_extensions)
        m_extensions->shutdownAll();
}

bool AppCore::initialize()
{
    if (m_initialized)
        return true;

    // 0. D-111：存储收口——一次性把旧 ~/.workbuddy 运行时数据迁到保存根（幂等）。
    // 后台线程跑（用户「迁移不要卡界面」）；SettingsStore::load 读设置前会
    // waitMigration 等它完成。迁移成功经 storageMigrated 信号发系统通知。
    DataPaths::migrateLegacyAsync();

    // 1. 单实例守护 + 本地命令通道：已有实例运行时激活旧实例并退出
    m_guard = new SingleInstanceGuard(this);
    if (!m_guard->tryLock()) {
        return false;
    }
    connect(m_guard, &SingleInstanceGuard::activationRequested,
            this, &AppCore::onActivationRequested);
    m_channel = new CommandChannel(this, this);
    connect(m_guard, &SingleInstanceGuard::commandReceived,
            this, &AppCore::handleCommand);

    // 2. 配置存储
    m_settings = new SettingsStore(this);
    m_settings->load();   // 内部 waitMigration：启动迁移完成后才读设置
    // D-111：设置页改保存路径的后台迁移完成 → 系统通知（moved=搬动文件数）。
    connect(m_settings, &SettingsStore::saveDirChanged, this, [this](int moved) {
        if (m_bus)
            m_bus->notify(QStringLiteral("storage"), QStringLiteral("数据迁移完成"),
                          QStringLiteral("已把 %1 个文件迁到新保存路径，旧路径内容已清理。")
                              .arg(moved));
    });

    // 3. 能力总线 + 扩展管理器
    m_bus = new CapabilityBus(this);
    m_extensions = new ExtensionManager(m_bus, m_settings, this);

    // 4. 注册扩展（新功能在此注册即接入）
    // T-288：原来这里先造 PetModel + PetEngine（宠物本体），现已删除。
    // 主窗的宿主是 AppShell，由 app 层在 QML 引擎建好后注入（setShell）。
    setupExtensions();

    m_initialized = true;
    return true;
}

void AppCore::setupExtensions()
{
    // 功能手册（T-277 / REQ-277）：能力表的持有者。
    //
    // 为什么在这里 new 而不是在 app/main.cpp：手册的数据是"程序会做什么"，
    // 属于产品事实，不是视图细节。放在组合根里，自测可以直接拿到它做断言
    //（见 E25），不必为了验证条目数去开窗口。
    //
    // 它不实现 IFeature：没有启停语义、没有定时器、没有外部依赖，
    // 只是把一张表暴露给界面。硬套 IFeature 会多出四个空方法。
    // D-100：注入总线——功能页条目从工具注册表按 category 自动派生（分类规则见 FeatureManual.h）。
    m_manual = new FeatureManual(m_bus, this);

    // WorkBuddy 联动只是众多扩展之一；删除本行，其余功能照常运行
    m_extensions->registerExtension(
        std::make_unique<WorkBuddyLinkExtension>(m_bus));

    // 本地文件插件（D-92 / T-975）：首个参考插件。
    // 新插件接入样板=本行 + 目录 + CMake 源清单 + 测试，核心逻辑零改动。
    // D-137：用户文件目录固定为 保存根/用户文件，不再注入 settings（路径唯一来源 DataPaths）。
    m_extensions->registerExtension(
        std::make_unique<LocalFilesExtension>(m_bus));

    // 外部规则插件（D-103 / T-986）：业务规则（工时口径等）从规则目录加载，
    // 不硬编码。match_rule 只按文件名匹配，读内容解析复用 read_file。
    m_extensions->registerExtension(
        std::make_unique<RulesExtension>(m_bus, m_settings));

    // 网页直读插件（D-101 / T-984）：用户给 URL 直接抓正文，零搜索 API 成本。
    // 安全闸门（开关/白名单/全网限额/站点令牌）全在插件内经过 WebPolicy，
    // 核心不新增任何网络逻辑。未注入 http 时不注册（自测无网络环境可跑）。
    if (m_http && m_settings && m_credentialStore) {
        auto web = std::make_unique<WebReadExtension>(m_bus, m_settings, m_http, m_credentialStore);
        m_webRead = web.get();
        m_extensions->registerExtension(std::move(web));
    }

    // 待办提醒（REQ-204）：构造注入 bus + 调度器 + 通知出口。
    // 先以裸指针引用再移入 unique_ptr：扩展由 ExtensionManager 独占生命周期，
    // 命令通道（todo-add/list/remove）经 m_todo 访问同一实例。
    if (m_scheduler) {
        // T-934：sink 形参已删（原 T-288 恒传 nullptr 的死参数）。
        // 通知统一走 CapabilityBus::notify() → 外壳订阅 → 抑制规则，
        // 不再需要 INotificationSink 这条第二注入路径。
        auto todo = std::make_unique<TodoExtension>(m_bus, m_scheduler);
        m_todo = todo.get();
        m_extensions->registerExtension(std::move(todo));
    }

    // AI 对话（D-19 / T-205 + T-206）：LLM 客户端与凭据存储由组合根注入。
    // D-92：注入能力总线——对话经工具注册表调用插件能力（function calling），
    // 不再持有待办/任务查询的硬编码桥。
    if (m_llm && m_credentialStore) {
        auto conv = std::make_unique<ConversationExtension>(m_llm, m_credentialStore, m_bus);
        m_conversation = conv.get();
        m_extensions->registerExtension(std::move(conv));
    }

    // 飞书连接（REQ-232）：用户要的是"能在DeskMate上连上飞书，然后自己去问"。
    // 连接器不依赖 LLM，因此独立于对话扩展注册——没配 AI 接口也能连接与查询，
    // 只是答案要自己看原始数据。顺序上先注册飞书，再让对话扩展拿到它（见下）。
    {
        // 连接器（含 OAuth 后端）由组合根创建后注入。内核不 include integration/，
        // 因此这里只按 FeishuConnector*（已在前置声明中声明）接收，不涉及后端细节。
        m_feishuConnector = m_injectedConnector;
        m_injectedConnector = nullptr;
        if (!m_feishuConnector)
            m_feishuConnector = new FeishuConnector(this);
        m_feishuConnector->setParent(this);

        auto feishu = std::make_unique<FeishuExtension>(m_feishuConnector, m_credentialStore);
        m_feishu = feishu.get();
        m_extensions->registerExtension(std::move(feishu));
    }

    // 对话里问飞书数据：把查询能力交给对话扩展（std::function 注入，
    // 避免 ConversationExtension 直接依赖飞书扩展，符合"扩展之间不硬绑定"）。
    if (m_conversation && m_feishu) {
        FeishuExtension *f = m_feishu;
        m_conversation->setFeishuBridge(
            [f](const QString &text, QString *dataOut, QString *errorOut) -> QString {
                // 先判"是不是在问连接状态"（T-243）。这一步必须在意图匹配之前：
                // "飞书连接成功了吗"不含任何能力关键词，会直接漏给模型，
                // 而模型不知道真实状态，会编一句"我本身不支持接入飞书"。
                if (FeishuExtension::isStatusQuery(text)) {
                    if (dataOut)
                        *dataOut = f->describeStatus();
                    // errorOut 留空 = 这次"取数"是成功的，让对话层把 dataOut
                    // 当成事实交给模型转述；这里不能用错误路径，否则模型会
                    // 把正常的状态说明讲成"出错了"。
                    return QStringLiteral("status");
                }

                const QString cap = FeishuExtension::matchIntent(text);
                if (cap.isEmpty())
                    return QString();
                if (!f->runIntent(cap, text, dataOut, errorOut))
                    return cap;   // 命中了能力但执行失败：调用方据 errorOut 组织提示
                return cap;
            });
    }

    // ---- D-108 / T-991：已配能力上下文（组合根接线）----
    // 截图实证根因：对话上下文从未注入真实配置，模型声称「没有令牌/没有检索权限」。
    // 这里现算元数据清单（不含令牌值，R7）注入对话 system，模型据此路由且不得否认。
    // 路由优先级唯一事实源 docs/dev/CAPABILITY-ROUTING.md（门禁 B13 守覆盖与提示词）。
    if (m_conversation && m_settings) {
        SettingsStore *st = m_settings;
        FeishuExtension *f = m_feishu;
        ICredentialStore *cs = m_credentialStore;
        m_conversation->setCapabilityContextProvider([st, f, cs]() -> QString {
            QStringList lines;
            // ① 站点令牌（host→鉴权方式 + 规则文档里的模板有无；D-109 检索默认即可搜）
            const QVariantMap hosts = st->webTokenHosts();
            if (hosts.isEmpty()) {
                lines << QStringLiteral("- 站点令牌：未配置（需登录站点须先在设置页配令牌）");
            } else {
                for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it) {
                    const QString h = it.key();
                    QString line = QStringLiteral("- 站点 %1：已配%2令牌（%3）")
                        .arg(h, st->webTokenAccess(h) == QLatin1String("write")
                                  ? QStringLiteral("只写") : QStringLiteral("只读"),
                             it.value().toString());
                    // T-998 / D-115：模板来自规则目录的站点模板规则文档；未配时读网页可能撞登录墙。
                    if (!st->webApiTemplate(h).isEmpty())
                        line += QStringLiteral("，规则文档已配读取API模板（fetch_url 自动走API）");
                    // D-109：配只读令牌即可 search_site 搜（默认通用模板）；规则文档模板可覆盖。
                    if (st->webTokenAccess(h) != QLatin1String("write")) {
                        line += st->webSearchTemplate(h).isEmpty()
                            ? QStringLiteral("，可 search_site 按关键词搜（默认检索模板）")
                            : QStringLiteral("，可 search_site 按关键词搜（规则文档已配自定义检索模板）");
                    }
                    lines << line;
                }
            }
            // ② 全网搜索服务（D-109：Key 有无 + 全网开关状态，只报元数据不报 Key 值）
            const bool hasSearchKey = cs && cs->get(QStringLiteral("web.searchKey")).has_value()
                                      && !cs->get(QStringLiteral("web.searchKey"))->isEmpty();
            const bool openNet = st->webOpenNet();
            lines << QStringLiteral("- 全网开关：%1（关→只在配置的地方查；开→可全网搜/任意网页）")
                         .arg(openNet ? QStringLiteral("已开启") : QStringLiteral("未开启"));
            lines << (hasSearchKey
                ? QStringLiteral("- 全网搜索：已配 Key（开关开时可 web_search 查全网实时信息，免费额度）")
                : QStringLiteral("- 全网搜索：未配 Key（web_search 须先在设置页「搜索服务」配 Key）"));
            // ③ 规则目录（业务口径来源）
            lines << QStringLiteral("- 规则目录：%1（业务口径先 match_rule 匹配文件名再 read_file 解析）")
                         .arg(st->ruleDir());
            // ④ 飞书连接态
            lines << (f && f->isConnected()
                ? QStringLiteral("- 飞书：已连接（已授权能力可 query_feishu 直查：考勤/待办/日历/云文档搜索等表内能力）")
                : QStringLiteral("- 飞书：未连接（相关查询须先引导用户到设置页授权）"));
            // ⑤ 保存目录（落盘口径 D-108②；T-1018 用户文件与程序数据分开；D-137 固定为 保存根/用户文件）
            lines << QStringLiteral("- 保存目录：%1（程序数据根：会话/设置/日志）").arg(st->saveDir());
            lines << QStringLiteral("- 用户文件目录：%1（固定位于保存目录下，不是可配置项；write_file 纯文件名落此并按类别分子文件夹：文档/表格/图片/代码/数据/其他）").arg(DataPaths::defaultUserFilesDir());
            // ⑥ 网页访问口径（D-109：开关开任意公网；开关关仅已配令牌站点；内网IP恒拒绝）
            lines << QStringLiteral("- 网页：http/https；全网开关开→任意公网可读，关→仅已配令牌站点；内网/本机 IP 出于安全恒拒绝");
            return lines.join(QLatin1Char('\n'));
        });
    }

    // ---- D-92：工具注册（组合根接线，属装配白名单）----
    // 待办与任务查询不再是硬编码桥：注册为工具，AI 侧经 function calling 调用，
    // 本地侧经 /技能菜单调用——同一 handler，一份事实源。
    // 待办选项①：对话里由模型提槽（缺时间自然追问）；本地关键词解析保留给
    // 待办页输入框与 /提醒（parseTodoIntent 不动，D-56 词表准入保留）。
    if (m_todo && m_bus) {
        TodoExtension *todo = m_todo;
        CapabilityBus::ToolSpec createTodo;
        createTodo.name = QStringLiteral("create_todo");
createTodo.category = QStringLiteral("todo");
        createTodo.title = TextBridge::t("#000425");
        createTodo.description = QStringLiteral("创建待办提醒。事由+时间齐全才建；缺时间必须追问，不得假设。");
        createTodo.aliases = QStringList{QStringLiteral("提醒"), QStringLiteral("设待办"), QStringLiteral("加提醒")};
        createTodo.synonyms = QStringList{QStringLiteral("提醒我"), QStringLiteral("记得"), QStringLiteral("别忘"),
                                          QStringLiteral("记一下"), QStringLiteral("到时候叫我"),
                                          QStringLiteral("设提醒"), QStringLiteral("加提醒")};
        createTodo.examples = QStringList{QStringLiteral("/设提醒 明天九点 交周报"),
                                          QStringLiteral("明天九点提醒我交周报")};
        QJsonObject tparam;
        tparam.insert(QStringLiteral("name"), QStringLiteral("text"));
        tparam.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        createTodo.params = QJsonArray{tparam};
        QJsonObject params;
        params.insert(QStringLiteral("type"), QStringLiteral("object"));
        QJsonObject props;
        QJsonObject titleProp;
        titleProp.insert(QStringLiteral("type"), QStringLiteral("string"));
        titleProp.insert(QStringLiteral("description"), QStringLiteral("待办事由"));
        props.insert(QStringLiteral("title"), titleProp);
        QJsonObject dueProp;
        dueProp.insert(QStringLiteral("type"), QStringLiteral("string"));
        dueProp.insert(QStringLiteral("description"),
                       QStringLiteral("提醒时间，ISO 格式如 2026-12-18T09:00:00；无期限可省略"));
        props.insert(QStringLiteral("dueAt"), dueProp);
        // /提醒 走自然语言：handler 内部用 parseTodoIntent 解析（与待办页同一解析器）
        QJsonObject textProp;
        textProp.insert(QStringLiteral("type"), QStringLiteral("string"));
        textProp.insert(QStringLiteral("description"), QStringLiteral("自然语言，如 明天九点 交周报"));
        props.insert(QStringLiteral("text"), textProp);
        params.insert(QStringLiteral("properties"), props);
        params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("title")});
        createTodo.paramsJson = params;
        createTodo.localCallable = true;
        createTodo.slashUsage = QStringLiteral("/设提醒");
        // D-98：**动作回执**类保持直呈——做没做成是确定事实，
        // 不经模型转述防编造（与取数类相反）。
        createTodo.directResult = true;   // 建没建成是确定事实，直呈防编造（D-80）
        ITextIntent *parser = m_textIntent;
        createTodo.handler = [todo, parser](const QJsonObject &args) -> QJsonObject {
            QJsonObject out;
            const QString text = args.value(QStringLiteral("text")).toString().trimmed();
            QString title = args.value(QStringLiteral("title")).toString().trimmed();
            QDateTime due;
            if (!text.isEmpty()) {
                // /提醒 路径：经 ITextIntent 接口解析（当前实现=待办页同一纯函数解析器）。
                // explicitIntent=true：/设提醒 是显式意图，裸 "明天九点 交周报" 也抽槽。
                const TextIntentResult intent = parser->parse(text, QDateTime::currentDateTime(), true);
                if (intent.kind == TextIntentResult::Ready) {
                    title = intent.title;
                    due = intent.dueAt;
                } else if (intent.kind == TextIntentResult::NeedTime) {
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("error"),
                               Text::Todo::kAskTime.arg(intent.title));
                    return out;
                } else if (intent.kind == TextIntentResult::NeedTitle) {
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("error"), Text::Todo::kAskTitle);
                    return out;
                } else if (intent.kind == TextIntentResult::Ambiguous) {
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("error"), intent.ambiguity);
                    return out;
                } else {
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("error"),
                               Text::Todo::kNotUnderstood);
                    return out;
                }
            } else {
                const QString dueStr = args.value(QStringLiteral("dueAt")).toString();
                if (!dueStr.isEmpty())
                    due = QDateTime::fromString(dueStr, Qt::ISODate);
            }
            if (title.isEmpty()) {
                out.insert(QStringLiteral("ok"), false);
                out.insert(QStringLiteral("error"), Text::Todo::kEmptyTitle);
                return out;
            }
            const QString id = todo->add(title, due);
            if (id.isEmpty()) {
                out.insert(QStringLiteral("ok"), false);
                out.insert(QStringLiteral("error"), Text::Todo::kSaveFailed);
                return out;
            }
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"),
                       due.isValid()
                           ? Text::Todo::kCreated
                                 .arg(due.toString(QStringLiteral("M月d日 HH:mm")), title)
                           : Text::Todo::kCreatedNoDue.arg(title));
            return out;
        };
        m_bus->registerTool(createTodo);
    }

    // 任务查询工具（T-946 / D-80 原则保留）：程序直接列真实任务，不经模型转述。
    if (m_bus) {
        CapabilityBus::ToolSpec listTasks;
        listTasks.name = QStringLiteral("list_tasks");
listTasks.category = QStringLiteral("task");
        listTasks.title = TextBridge::t("#000426");
        listTasks.description = QStringLiteral("列出当前跟踪的任务及进度。");
        listTasks.aliases = QStringList{QStringLiteral("看任务"), QStringLiteral("任务列表")};
        listTasks.synonyms = QStringList{QStringLiteral("在做什么"), QStringLiteral("有哪些任务"),
                                         QStringLiteral("任务进度"), QStringLiteral("任务列表"),
                                         QStringLiteral("查任务"), QStringLiteral("看任务"),
                                         QStringLiteral("我有什么任务"), QStringLiteral("我的任务"),
                                         QStringLiteral("有什么任务"), QStringLiteral("任务")};
        listTasks.examples = QStringList{QStringLiteral("/查任务"), QStringLiteral("我有什么任务")};
        listTasks.params = QJsonArray();   // 无参数
        QJsonObject params;
        params.insert(QStringLiteral("type"), QStringLiteral("object"));
        params.insert(QStringLiteral("properties"), QJsonObject());
        listTasks.paramsJson = params;
        listTasks.localCallable = true;
        listTasks.slashUsage = QStringLiteral("/查任务");
        // D-98：取数类→交 AI 加工（用户可能问「还有几个没做完/进度如何」，
        // 需要结论而不是原始列表）。防编造靠系统提示约束。
        listTasks.directResult = false;
        CapabilityBus *bus = m_bus;
        listTasks.handler = [bus](const QJsonObject &) -> QJsonObject {
            QJsonObject out;
            out.insert(QStringLiteral("ok"), true);
            const QList<TaskInfo> tasks = bus->allTasks();
            if (tasks.isEmpty()) {
                out.insert(QStringLiteral("result"),
                           Text::Task::kEmpty);
                return out;
            }
            QString list = Text::Task::kListHeader.arg(tasks.size());
            for (const TaskInfo &t : tasks) {
                QString status;
                switch (t.status) {
                case TaskStatus::Running:   status = Text::Task::kRunning; break;
                case TaskStatus::Completed: status = Text::Task::kCompleted; break;
                case TaskStatus::Error:     status = Text::Task::kError; break;
                case TaskStatus::Waiting:   status = Text::Task::kWaiting; break;
                }
                list += Text::Task::kItem
                            .arg(t.name, status,
                                 t.status == TaskStatus::Running
                                     ? Text::Task::kPercent.arg(t.percent) : QString());
            }
            out.insert(QStringLiteral("result"), list.trimmed());
            return out;
        };
        m_bus->registerTool(listTasks);

        // ---- D-97 / B7 门禁：待办的"查/完成/删除"也必须是工具 ----
        // 之前只有 create_todo 注册，用户说「我有哪些待办」「把喝水那条标完成」
        // 模型都看不到对应工具（与飞书同一类缺陷：能力存在但没注册 = 对用户不存在）。
        TodoExtension *todoExt = m_todo;
        CapabilityBus::ToolSpec listTodos;
        listTodos.name = QStringLiteral("list_todos");
listTodos.category = QStringLiteral("todo");
        listTodos.title = TextBridge::t("#000427");
        listTodos.description = QStringLiteral("列出当前全部待办提醒（含时间）。程序直呈真实数据，不经模型转述。");
        // D-98：取数类→交 AI 加工（可能跟着问「哪条快到点了」）。
        listTodos.directResult = false;
        listTodos.localCallable = true;
        listTodos.slashUsage = QStringLiteral("/查待办");
        listTodos.aliases = QStringList{QStringLiteral("待办列表"), QStringLiteral("看提醒")};
        listTodos.synonyms = QStringList{QStringLiteral("有什么提醒"), QStringLiteral("待办有哪些"),
                                         QStringLiteral("查待办"), QStringLiteral("看提醒"),
                                         QStringLiteral("待办列表"), QStringLiteral("我的待办"),
                                         QStringLiteral("待办"), QStringLiteral("提醒")};
        listTodos.examples = QStringList{QStringLiteral("/查待办"), QStringLiteral("我有哪些待办")};
        QJsonObject ltParams;
        ltParams.insert(QStringLiteral("type"), QStringLiteral("object"));
        ltParams.insert(QStringLiteral("properties"), QJsonObject());
        listTodos.paramsJson = ltParams;
        listTodos.handler = [todoExt](const QJsonObject &) -> QJsonObject {
            QJsonObject out;
            const QJsonArray arr = todoExt->listJson();
            if (arr.isEmpty()) {
                out.insert(QStringLiteral("ok"), true);
                out.insert(QStringLiteral("result"), QStringLiteral("当前没有待办提醒。"));
                return out;
            }
            QString list;
            for (const QJsonValue &v : arr) {
                const QJsonObject o = v.toObject();
                list += QStringLiteral("· %1（%2）id=%3\n")
                            .arg(o.value(QStringLiteral("title")).toString(),
                                 o.value(QStringLiteral("dueAt")).toString(),
                                 o.value(QStringLiteral("id")).toString());
            }
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"), list.trimmed());
            return out;
        };
        m_bus->registerTool(listTodos);

        CapabilityBus::ToolSpec completeTodo;
        completeTodo.name = QStringLiteral("complete_todo");
completeTodo.category = QStringLiteral("todo");
        completeTodo.title = TextBridge::t("#000428");
        completeTodo.description = QStringLiteral("把指定待办标记为已完成。需要待办 id（先用 list_todos 查）。");
        // D-98：**动作回执**类保持直呈——做没做成是确定事实，
        // 不经模型转述防编造（与取数类相反）。
        completeTodo.directResult = true;
        completeTodo.localCallable = true;
        completeTodo.slashUsage = QStringLiteral("/完成待办");
        completeTodo.aliases = QStringList{QStringLiteral("做完待办"), QStringLiteral("待办完成")};
        completeTodo.synonyms = QStringList{QStringLiteral("标记完成"), QStringLiteral("标完成"),
                                            QStringLiteral("待办完成"), QStringLiteral("做完待办")};
        completeTodo.examples = QStringList{QStringLiteral("/完成待办 3")};
        // T-1037（D-142）：本地提参的参数名必须与 handler 读取的键一致（handler 读 args["id"]）。
        // 曾误写成字面量 "nl"，导致本地 /完成待办、/删待办 永远拿不到 id（AI 走 paramsJson 不受影响）。
        QJsonObject ctParam;
        ctParam.insert(QStringLiteral("name"), QStringLiteral("id"));
        ctParam.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        completeTodo.params = QJsonArray{ctParam};
        QJsonObject ctParams;
        ctParams.insert(QStringLiteral("type"), QStringLiteral("object"));
        QJsonObject ctProps;
        QJsonObject idProp;
        idProp.insert(QStringLiteral("type"), QStringLiteral("string"));
        idProp.insert(QStringLiteral("description"), QStringLiteral("待办 id（数字），可先用 list_todos 查"));
        ctProps.insert(QStringLiteral("id"), idProp);
        ctParams.insert(QStringLiteral("properties"), ctProps);
        ctParams.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("id")});
        completeTodo.paramsJson = ctParams;
        completeTodo.handler = [todoExt](const QJsonObject &args) -> QJsonObject {
            QJsonObject out;
            const QString id = args.value(QStringLiteral("id")).toString().trimmed();
            if (id.isEmpty()) {
                out.insert(QStringLiteral("ok"), false);
                out.insert(QStringLiteral("error"), QStringLiteral("要完成哪一条？请先用 /查待办 看 id。"));
                return out;
            }
            const bool done = todoExt->complete(id);
            out.insert(QStringLiteral("ok"), done);
            if (done)
                out.insert(QStringLiteral("result"), QStringLiteral("待办 %1 已标记完成。").arg(id));
            else
                out.insert(QStringLiteral("error"), QStringLiteral("没有 id=%1 的待办。").arg(id));
            return out;
        };
        m_bus->registerTool(completeTodo);

        CapabilityBus::ToolSpec removeTodo;
        removeTodo.name = QStringLiteral("remove_todo");
removeTodo.category = QStringLiteral("todo");
        removeTodo.title = TextBridge::t("#000429");
        removeTodo.description = QStringLiteral("删除指定待办（不是标记完成）。需要待办 id。");
        // D-98：**动作回执**类保持直呈——做没做成是确定事实，
        // 不经模型转述防编造（与取数类相反）。
        removeTodo.directResult = true;
        removeTodo.localCallable = true;
        removeTodo.slashUsage = QStringLiteral("/删待办");
        removeTodo.aliases = QStringList{QStringLiteral("删除待办"), QStringLiteral("移除提醒")};
        removeTodo.synonyms = QStringList{QStringLiteral("删除待办"), QStringLiteral("删待办"),
                                          QStringLiteral("移除提醒"), QStringLiteral("删掉这条待办")};
        removeTodo.examples = QStringList{QStringLiteral("/删待办 3")};
        removeTodo.params = QJsonArray{ctParam};
        removeTodo.paramsJson = ctParams;
        removeTodo.handler = [todoExt](const QJsonObject &args) -> QJsonObject {
            QJsonObject out;
            const QString id = args.value(QStringLiteral("id")).toString().trimmed();
            if (id.isEmpty()) {
                out.insert(QStringLiteral("ok"), false);
                out.insert(QStringLiteral("error"), QStringLiteral("要删哪一条？请先用 /查待办 看 id。"));
                return out;
            }
            const bool ok = todoExt->remove(id);
            out.insert(QStringLiteral("ok"), ok);
            if (ok)
                out.insert(QStringLiteral("result"), QStringLiteral("待办 %1 已删除。").arg(id));
            else
                out.insert(QStringLiteral("error"), QStringLiteral("没有 id=%1 的待办。").arg(id));
            return out;
        };
        m_bus->registerTool(removeTodo);
    }

    // ---- D-97：飞书查询注册为工具（根治"模型说我没有考勤工具"）----
    //
    // 为什么必须注册（用户实测的真实缺陷）：
    //   飞书能力此前只走 m_feishuBridge 关键词桥，**不在 CapabilityBus 里**。
    //   而 buildToolsJson() 只声明注册表里的工具，于是模型看到的工具清单只有
    //   read_file / list_dir / create_todo / list_tasks 四个——它回答
    //   "我没有能拉取飞书打卡数据的工具"**是实话**，不是模型幻觉。
    //   更糟的是它先编了一个 1220001 报错来假装取过数（用户记录里已承认）。
    //   注册之后：① 模型知道有飞书能力，不会再否认；② /技能菜单可见；
    //   ③ 无 AI 时也能经 IntentResolver 本地执行——授权一次即可用。
    //
    // 后期新增飞书能力（更多接口）：在 FeishuCapabilities 表里加一条 + 后端实现，
    // 本工具的 capability 枚举随之扩展，**不改对话管线**（与 D-92 插件化一致）。
    if (m_feishu && m_bus) {
        FeishuExtension *f = m_feishu;
        CapabilityBus::ToolSpec queryFeishu;
        queryFeishu.name = QStringLiteral("query_feishu");
queryFeishu.category = QStringLiteral("feishu");
        queryFeishu.title = TextBridge::t("#000430");
        queryFeishu.description = QStringLiteral(
            "查询飞书真实数据：用户已授权的能力（考勤打卡/待办/日历/云文档与知识库搜索等表内能力，"
            "工时需自行按规则计算；云文档搜索按正文全文检索，text 里带关键词）。"
            "必须先在设置页完成飞书授权；未授权时如实返回引导，不得编造数据。");
        // D-98：飞书是**取数类**工具，结果交 AI 加工，不直呈原始数据。
        // 用户原话：「读取文件，或者获取飞书消息，不需要原样吐出来，只是需要传给 AI，
        // 然后执行我们的任务就好了。」原先设 directResult=true 把整张打卡表
        // 原样贴给用户，既噪音又没完成"算工时"这类真实诉求。
        // 防编造靠**提示词约束**（只能依据给定数据、缺失区间必须说明），
        // 而不是靠把原始数据糊到用户脸上。
        queryFeishu.directResult = false;
        queryFeishu.localCallable = true;
        queryFeishu.slashUsage = QStringLiteral("/查飞书");
        queryFeishu.aliases = QStringList{QStringLiteral("飞书"), QStringLiteral("查考勤"),
                                          QStringLiteral("查打卡"), QStringLiteral("查云文档"),
                                          QStringLiteral("搜云文档")};
        queryFeishu.synonyms = QStringList{QStringLiteral("考勤"), QStringLiteral("打卡"),
                                           QStringLiteral("工时"), QStringLiteral("上下班"),
                                           QStringLiteral("出勤"), QStringLiteral("加班"),
                                           QStringLiteral("飞书待办"), QStringLiteral("日程"),
                                           QStringLiteral("云文档"), QStringLiteral("知识库"),
                                           QStringLiteral("飞书文档")};
        queryFeishu.examples = QStringList{QStringLiteral("/查飞书 本月考勤"),
                                           QStringLiteral("查一下我这个月的打卡")};
        QJsonObject fparam;
        fparam.insert(QStringLiteral("name"), QStringLiteral("text"));
        fparam.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        queryFeishu.params = QJsonArray{fparam};
        QJsonObject fparams;
        fparams.insert(QStringLiteral("type"), QStringLiteral("object"));
        QJsonObject fprops;
        QJsonObject qProp;
        qProp.insert(QStringLiteral("type"), QStringLiteral("string"));
        qProp.insert(QStringLiteral("description"),
                     QStringLiteral("要查什么，含日期说法，如「本月考勤」「上周打卡」「待办」「日程」，或其它飞书已授权能力"));
        fprops.insert(QStringLiteral("text"), qProp);
        fparams.insert(QStringLiteral("properties"), fprops);
        fparams.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("text")});
        queryFeishu.paramsJson = fparams;
        queryFeishu.handler = [f](const QJsonObject &args) -> QJsonObject {
            QJsonObject out;
            const QString text = args.value(QStringLiteral("text")).toString();
            QString dataText, err;
            // 状态询问优先（"飞书连上了吗"不含能力词）
            QString cap;
            if (FeishuExtension::isStatusQuery(text)) {
                cap = QStringLiteral("status");
                dataText = f->describeStatus();
            } else {
                cap = FeishuExtension::matchIntent(text);
                if (cap.isEmpty()) {
                    out.insert(QStringLiteral("ok"), false);
                    out.insert(QStringLiteral("error"),
                               QStringLiteral("没说清查哪一类。可以查飞书已授权能力（考勤打卡 / 待办 / 日历 / 云文档搜索等），"
                                              "带上日期或关键词（如「本月考勤」「搜云文档 季度总结」）。"));
                    return out;
                }
                f->runIntent(cap, text, &dataText, &err);
            }
            if (!err.isEmpty()) {
                out.insert(QStringLiteral("ok"), false);
                out.insert(QStringLiteral("error"), err);
                return out;
            }
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"), dataText);
            return out;
        };
        m_bus->registerTool(queryFeishu);
    }


    // 跨重启保持连接（T-243）：用户要求"上一次连上的，下次打开还是连着"。
    //
    // 必须在扩展注册完之后做：此时凭据管理器与后端已就绪，能读到上次授权的 token。
    // 放到这里的另一层原因——它要发起一次真实网络请求（probe → user_info），
    // 放在构造期会拖慢窗口出现；构造只装配，真正"联网确认"留到这一步。
    if (m_feishu)
        m_feishu->restoreSessionOnStartup();

    // 跨重启恢复 AI 接口连接（T-249）：用户的诉求是"上一次配置了就自动连上，
    // 不需要我每次都主动说一句"。
    //
    // 为什么之前没有这段：`checkModelConnection()` 只挂在调试命令通道
    // （`conv-check-model`）上，只有验证脚本会调，用户点开程序时**从来没跑过**。
    // 于是"上次连接成功：X 前"这个信息永远停在验证脚本跑过的那一次。
    //
    // 为什么可以在这里同步调用：`checkModelConnection()` 本身是**异步**的
    // （`m_llm->chat()` 返回 requestId，结果走信号回来），不会阻塞窗口出现。
    // 这与上面飞书那次同步 probe 不同，不必再挪到定时器里。
    if (m_conversation)
        m_conversation->restoreModelConnectionOnStartup();
}

void AppCore::setLlmClient(ILlmClient *llm)
{
    m_llm = llm;
}

void AppCore::setCredentialStore(ICredentialStore *store)
{
    m_credentialStore = store;
}

void AppCore::setScheduler(IScheduler *scheduler)
{
    m_scheduler = scheduler;
}

// 登记主窗。**这不是可选的**：onActivationRequested（第二次启动时把窗口
// 唤回前台）靠 m_window 工作，不登记就整条链路静默失效——
// 用户双击两次 exe，第二次只会"没反应"，而日志里什么错都没有。
//
// T-288 修正：宠物路径时代 main.cpp 调的是本函数（它会顺带把窗口交给
// PetEngine 做置顶/任务栏隐藏）。迁到主窗后 main.cpp 改调 shell->attachWindow()，
// 于是这里再没人调用，m_window 恒为 null——而两条断言都验不到它
//（外壳断言只查 isWindowVisible，"从托盘恢复"走的是 showWindow()）。
// 现在由 main.cpp 同时调用两处：shell 管窗口标志，AppCore 管"记下它是谁"。
void AppCore::attachWindow(QWindow *window)
{
    m_window = window;
}

void AppCore::onActivationRequested()
{
    // 已有实例收到二次启动信号：把窗口唤回前台
    if (!m_window)
        return;

    m_window->show();
    m_window->requestActivate();
}

// ---- 本地命令通道（E2E 测试支撑）----

// 命令回复的唯一下游。两条出路：
//   ① 有 socket（正常运行时，来自 SingleInstanceGuard）→ 写回客户端
//   ② 无 socket 但在测试捕获态（handleCommandForTest）→ 写进成员串
// 这样测试入口与真实链路共用**同一条** handleCommand 代码，
// 断言的才是产品行为，而不是"我另抄的一份能跑"。
void AppCore::replyTo(const QJsonObject &obj, QLocalSocket *client)
{
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact) + "\n";
    if (client) {
        client->write(payload);
        client->flush();
        return;
    }
    if (m_testCaptureReply)
        m_testReplySink += payload;
}

QJsonObject AppCore::handleCommandForTest(const QString &cmd, const QString &arg)
{
    // 走**真实的** handleCommand，只把"回写通道"换成一个内存捕获器。
    //
    // 第一版踩的坑：用一个未连接的 QLocalSocket 当替身，结果
    // writeJsonReply 的 write+flush 在未连接状态下把数据丢了，readAll() 拿回空，
    // 断言看到 handled=false。而真机脚本跑同一条命令 4/4 全过——
    // **替身选错会被误读成产品缺陷**，这是最容易浪费半天的一种假 FAIL。
    //
    // 现在：写进一个成员串 m_testReplySink，写完立刻取走并清空。
    // 它与 socket 通道互斥使用（测试入口只在进程内断言里调，不并发）。
    m_testReplySink.clear();
    m_testCaptureReply = true;
    // D-92：用**空格**拼接，与真实 IPC 线格式一致（handleCommand 按空格切 cmd/arg）。
    // 原来用 '|' 拼接是给 todo-say/tasks-say 那种"整句含空格"的命令用的；
    // 那两条命令已删，而 tool-run 协议本身用 '|' 分隔 name/args——再用 '|' 拼
    // 会出现双 '|'（"tool-run|list_tasks|{}"），cmd 被解析成整串 → 未知命令。
    const QString line = arg.isEmpty() ? cmd : cmd + QLatin1Char(' ') + arg;
    // T-1011：进程内断言无 socket 客户端，临时信任以放行写命令（验真实分发链路）。
    if (m_channel) m_channel->setTrusted(true);
    handleCommand(line, nullptr);
    if (m_channel) m_channel->setTrusted(false);
    m_testCaptureReply = false;

    const QByteArray raw = m_testReplySink;
    m_testReplySink.clear();
    if (raw.isEmpty())
        return QJsonObject();
    return QJsonDocument::fromJson(raw.trimmed()).object();
}

void AppCore::setCommandChannelTrusted(bool trusted)
{
    if (m_channel) m_channel->setTrusted(trusted);
}

void AppCore::setCredentialProbe(std::function<std::optional<QString>(const QString &)> probe)
{
    m_credentialProbe = std::move(probe);
}

void AppCore::handleCommand(const QString &line, QLocalSocket *client)
{
    // T-937：命令分发已抽入 CommandChannel（友元，直接访问扩展指针）。
    if (m_channel)
        m_channel->handleCommand(line, client);
}


} // namespace DeskMate
