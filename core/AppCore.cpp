#include "AppCore.h"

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
#include "features/todo/TodoIntent.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "integration/FeishuConnector.h"
#include "integration/ICredentialStore.h"

namespace DeskMate {

AppCore::AppCore(QObject *parent)
    : QObject(parent)
{
}

AppCore::~AppCore()
{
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
    m_settings->load();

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
    m_manual = new FeatureManual(this);

    // WorkBuddy 联动只是众多扩展之一；删除本行，其余功能照常运行
    m_extensions->registerExtension(
        std::make_unique<WorkBuddyLinkExtension>(m_bus));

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
    // T-288：原来这里给对话扩展接了一个 moodTrigger，把"开心/困惑"转成宠物的
    // 叠加动画（simulateClickInteraction / triggerConfusedOverlay）。宠物已删除，
    // 叠加态无处表现，回调随之去掉——不是"忘了接"，是目标不存在了。
    if (m_llm && m_credentialStore) {
        auto conv = std::make_unique<ConversationExtension>(m_llm, m_credentialStore);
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

    // 待办桥（T-276 / D-56）：词表解析 + 不确定就问。
    //
    // 用户原话：「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做」。
    // 所以这里的状态机有三条硬规则：
    //   ① 两个槽都齐 → 建，并**明确说出建了什么**（时间要写成人话，不能只存不告知）
    //   ② 缺一个槽 → **反问**，同时记住"在等哪个槽"，下一句回来时补上
    //   ③ 都没抽到 → 不管（handled=false），交给模型当普通对话
    //
    // 状态机为什么放在组合根而不是 ConversationExtension：
    //   它需要跨两条消息存活（反问 → 用户回答），而 ConversationExtension
    //   的职责是"发消息收回复"。把跨轮状态塞进去会让它同时管两件事。
    if (m_conversation && m_todo) {
        TodoExtension *todo = m_todo;
        // 反问的待补状态。只在"上一次刚问过"时有效，任何一句普通对话都会清掉它
        // （否则用户隔了十句再回"明天九点"，会被错误地接到很久之前的反问上）。
        m_todoAwaiting = std::make_shared<QString>();       // "time" / "title" / 空
        m_todoPendingTitle = std::make_shared<QString>();

        ConversationExtension::TodoBridge bridge =
            [todo, awaiting = m_todoAwaiting, pendingTitle = m_todoPendingTitle]
            (const QString &text) -> ConversationExtension::TodoBridgeResult {
                ConversationExtension::TodoBridgeResult r;
                const QDateTime now = QDateTime::currentDateTime();

                // ---- 情形 A：上一轮刚反问过，这一句是在补槽 ----
                if (!awaiting->isEmpty()) {
                    const QString what = *awaiting;
                    *awaiting = QString();   // 无论成败都清掉，避免一句话被用两次

                    if (what == QLatin1String("time")) {
                        QString ambiguity;
                        const QDateTime due = parseTimeExpression(text, now, &ambiguity);
                        if (!ambiguity.isEmpty()) {
                            *awaiting = QStringLiteral("time");   // 仍不确定，再问一次
                            r.handled = true;
                            r.reply = QStringLiteral("%1请说一个具体日期，比如「12月31日」。")
                                          .arg(ambiguity);
                            return r;
                        }
                        if (!due.isValid()) {
                            // 还是没听出时间。**不能放弃也不能猜**——再问一次，
                            // 并给一个可照抄的例子（用户要的是"照清单说话"）。
                            *awaiting = QStringLiteral("time");
                            r.handled = true;
                            r.reply = QStringLiteral(
                                "我还是没听出时间。可以说「明天九点」「下午三点」「30分钟后」"
                                "或者「12月25日」这样的说法。");
                            return r;
                        }
                        const QString id = todo->add(*pendingTitle, due);
                        const QString title = *pendingTitle;
                        pendingTitle->clear();
                        r.handled = true;
                        r.created = !id.isEmpty();
                        r.reply = r.created
                            ? QStringLiteral("好，已设好：%1 —— %2")
                                  .arg(due.toString(QStringLiteral("M月d日 HH:mm")), title)
                            : QStringLiteral("时间算出来了但没能存进去，请再试一次。");
                        return r;
                    }

                    if (what == QLatin1String("title")) {
                        // 用户补的是"做什么"。时间已经在上一轮记下了，但这里没存 ——
                        // 所以重新解析整句，若仍无时间则再问时间。
                        const TodoIntent again = parseTodoIntent(text, now);
                        if (again.kind == TodoIntentKind::Ready) {
                            const QString id = todo->add(again.title, again.dueAt);
                            r.handled = true;
                            r.created = !id.isEmpty();
                            r.reply = QStringLiteral("好，已设好：%1 —— %2")
                                          .arg(again.dueAt.toString(QStringLiteral("M月d日 HH:mm")),
                                               again.title);
                            return r;
                        }
                        // 只说了事由，没有时间 → 接着问时间
                        *awaiting = QStringLiteral("time");
                        *pendingTitle = text.trimmed();
                        r.handled = true;
                        r.reply = QStringLiteral("好，记下了「%1」。什么时候提醒你？")
                                      .arg(text.trimmed());
                        return r;
                    }
                }

                // ---- 情形 B：正常解析这一句 ----
                const TodoIntent intent = parseTodoIntent(text, now);
                switch (intent.kind) {
                case TodoIntentKind::Ignore:
                    return r;   // handled=false，交给模型

                case TodoIntentKind::Ready: {
                    const QString id = todo->add(intent.title, intent.dueAt);
                    r.handled = true;
                    r.created = !id.isEmpty();
                    r.reply = r.created
                        ? QStringLiteral("好，已设好：%1 —— %2")
                              .arg(intent.dueAt.toString(QStringLiteral("M月d日 HH:mm")),
                                   intent.title)
                        : QStringLiteral("没能存进去（标题或时间无效），请再说一次。");
                    return r;
                }

                case TodoIntentKind::NeedTime: {
                    *awaiting = QStringLiteral("time");
                    *pendingTitle = intent.title;
                    r.handled = true;
                    r.reply = QStringLiteral("好，记下了「%1」。什么时候提醒你？").arg(intent.title);
                    return r;
                }

                case TodoIntentKind::NeedTitle: {
                    // 时间已经解析出来了，但没说做什么。
                    // 这里**不记时间**是刻意的：如果用户半天不回，那条待办不该
                    // 挂着"明天九点"却无事由。等他补完事由再一起解析。
                    *awaiting = QStringLiteral("title");
                    r.handled = true;
                    r.reply = intent.dueAt.isValid()
                        ? QStringLiteral("提醒你做什么？（时间我记下了：%1）")
                              .arg(intent.dueAt.toString(QStringLiteral("M月d日 HH:mm")))
                        : QStringLiteral("提醒你做什么？");
                    return r;
                }

                case TodoIntentKind::Ambiguous: {
                    *awaiting = QStringLiteral("time");
                    *pendingTitle = intent.title;
                    r.handled = true;
                    r.reply = intent.ambiguity;
                    return r;
                }
                }
                return r;
            };

        // 注入给对话扩展。**只此一份**：命令通道（todo-say）经
        // ConversationExtension::invokeTodoBridgeForTest 转发到同一个对象，
        // E24 验的才是真实链路；各存一份就等于验了个复制品。
        m_conversation->setTodoBridge(std::move(bridge));
    }

    // 任务查询桥（T-946 / D-80）：「我有什么任务」→ 经总线 allTasks() 列真实任务。
    // allTasks() 自 T-288 起零调用方（任务视图随宠物删除），这里把它接通——
    // 程序直接列出任务，不经模型转述（任务列表是确定事实，防编造）。
    if (m_conversation && m_bus) {
        CapabilityBus *bus = m_bus;
        m_conversation->setTaskQueryBridge(
            [bus](const QString &text) -> ConversationExtension::TodoBridgeResult {
                ConversationExtension::TodoBridgeResult r;
                // 意图识别：必须同时含「任务」与查询动词，避免「我今天的任务好多」
                // 这类感叹被误拦（D-56 准入标准：脱离查询语境的常用词不单独触发）。
                const bool mentionsTask = text.contains(QStringLiteral("任务"))
                                          || text.contains(QStringLiteral("task", Qt::CaseInsensitive));
                const bool asksList = text.contains(QStringLiteral("什么"))
                                      || text.contains(QStringLiteral("哪些"))
                                      || text.contains(QStringLiteral("列出"))
                                      || text.contains(QStringLiteral("查看"))
                                      || text.contains(QStringLiteral("查一下"))
                                      || text.contains(QStringLiteral("有没有"))
                                      || text.contains(QStringLiteral("多少"));
                if (!mentionsTask || !asksList)
                    return r;   // handled=false，交给模型当普通对话

                r.handled = true;
                const QList<TaskInfo> tasks = bus->allTasks();
                if (tasks.isEmpty()) {
                    r.reply = QStringLiteral("当前没有正在跟踪的任务。WorkBuddy 联动开启后，"
                                             "它会把任务进度同步到这里。");
                    return r;
                }
                QString list = QStringLiteral("当前有 %1 个任务：\n").arg(tasks.size());
                for (const TaskInfo &t : tasks) {
                    QString status;
                    switch (t.status) {
                    case TaskStatus::Running:   status = QStringLiteral("进行中"); break;
                    case TaskStatus::Completed: status = QStringLiteral("已完成"); break;
                    case TaskStatus::Error:     status = QStringLiteral("出错"); break;
                    case TaskStatus::Waiting:   status = QStringLiteral("等待"); break;
                    }
                    list += QStringLiteral("· %1（%2%3）\n")
                                .arg(t.name, status,
                                     t.status == TaskStatus::Running
                                         ? QStringLiteral("，%1%").arg(t.percent) : QString());
                }
                r.reply = list.trimmed();
                return r;
            });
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
    const QString line = arg.isEmpty() ? cmd : cmd + QLatin1Char('|') + arg;
    handleCommand(line, nullptr);
    m_testCaptureReply = false;

    const QByteArray raw = m_testReplySink;
    m_testReplySink.clear();
    if (raw.isEmpty())
        return QJsonObject();
    return QJsonDocument::fromJson(raw.trimmed()).object();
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
