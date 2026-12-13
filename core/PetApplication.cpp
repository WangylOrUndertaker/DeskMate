#include "PetApplication.h"

#include "SettingsStore.h"
#include "CapabilityBus.h"
#include "ExtensionManager.h"
#include "PetEngine.h"
#include "platform/SingleInstanceGuard.h"

#include <QLocalSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>

#include "features/pet/PetModel.h"
#include "features/workbuddy/WorkBuddyLinkExtension.h"
#include "features/todo/TodoExtension.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "integration/FeishuConnector.h"
#include "integration/ICredentialStore.h"

namespace SpiritPet {

PetApplication::PetApplication(QObject *parent)
    : QObject(parent)
{
}

PetApplication::~PetApplication()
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

bool PetApplication::initialize()
{
    if (m_initialized)
        return true;

    // 1. 单实例守护 + 本地命令通道：已有实例运行时激活旧实例并退出
    m_guard = new SingleInstanceGuard(this);
    if (!m_guard->tryLock()) {
        return false;
    }
    connect(m_guard, &SingleInstanceGuard::activationRequested,
            this, &PetApplication::onActivationRequested);
    connect(m_guard, &SingleInstanceGuard::commandReceived,
            this, &PetApplication::handleCommand);

    // 2. 配置存储
    m_settings = new SettingsStore(this);
    m_settings->load();

    // 3. 能力总线 + 扩展管理器
    m_bus = new CapabilityBus(this);
    m_extensions = new ExtensionManager(m_bus, m_settings, this);

    // 4. 宠物本体（模型 + 引擎；窗口由 QML 创建后经 attachWindow 接入）
    m_model = new PetModel(this);
    m_engine = new PetEngine(m_bus, m_extensions, m_settings, this);
    m_engine->setModel(m_model);

    // 5. 注册扩展（新功能在此注册即接入）
    setupExtensions();

    m_initialized = true;
    return true;
}

void PetApplication::setupExtensions()
{
    // WorkBuddy 联动只是众多扩展之一；删除本行，其余功能照常运行
    m_extensions->registerExtension(
        std::make_unique<WorkBuddyLinkExtension>(m_bus));

    // 待办提醒（REQ-204）：构造注入 bus + 调度器 + 通知出口。
    // 先以裸指针引用再移入 unique_ptr：扩展由 ExtensionManager 独占生命周期，
    // 命令通道（todo-add/list/remove）经 m_todo 访问同一实例。
    if (m_scheduler) {
        auto todo = std::make_unique<TodoExtension>(m_bus, m_scheduler, m_engine);
        m_todo = todo.get();
        m_extensions->registerExtension(std::move(todo));
    }

    // AI 对话（D-19 / T-205 + T-206）：LLM 客户端与凭据存储由组合根注入。
    // 情绪联动经 std::function 回调，扩展不直接依赖 PetEngine。
    if (m_llm && m_credentialStore) {
        auto conv = std::make_unique<ConversationExtension>(m_llm, m_credentialStore);
        m_conversation = conv.get();
        m_conversation->setMoodTrigger([this](const QString &mood) {
            if (m_engine) {
                if (mood == QLatin1String("happy"))
                    m_engine->simulateClickInteraction();   // 复用点击互动的 Happy 叠加态
                else if (mood == QLatin1String("confused"))
                    m_engine->triggerConfusedOverlay();
            }
        });
        m_extensions->registerExtension(std::move(conv));
    }

    // 飞书连接（REQ-232）：用户要的是"能在灵宠上连上飞书，然后自己去问"。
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

void PetApplication::setLlmClient(ILlmClient *llm)
{
    m_llm = llm;
}

void PetApplication::setCredentialStore(ICredentialStore *store)
{
    m_credentialStore = store;
}

void PetApplication::setScheduler(IScheduler *scheduler)
{
    m_scheduler = scheduler;
}

void PetApplication::attachWindow(QWindow *window)
{
    m_window = window;
    // QML 根窗口就绪后接入系统能力（置顶 + 任务栏隐藏 + 交互信号）
    if (m_engine)
        m_engine->attachWindow(window);
}

void PetApplication::onActivationRequested()
{
    // 已有实例收到二次启动信号：把窗口唤回前台
    if (!m_window)
        return;

    m_window->show();
    m_window->requestActivate();
}

// ---- 本地命令通道（E2E 测试支撑）----

static void writeJsonReply(QLocalSocket *client, const QJsonObject &obj)
{
    if (!client)
        return;
    client->write(QJsonDocument(obj).toJson(QJsonDocument::Compact) + "\n");
    client->flush();
}

void PetApplication::setCredentialProbe(std::function<std::optional<QString>(const QString &)> probe)
{
    m_credentialProbe = std::move(probe);
}

void PetApplication::handleCommand(const QString &line, QLocalSocket *client)
{
    const QString cmd = line.section(' ', 0, 0).trimmed().toLower();
    const QString arg = line.section(' ', 1).trimmed();

    if (cmd == QStringLiteral("status")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_engine)
            reply["status"] = m_engine->statusJson();
        writeJsonReply(client, reply);
        return;
    }

    if (cmd == QStringLiteral("set-clickthrough")) {
        const bool on = (arg == QLatin1String("1") || arg.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        if (m_engine)
            m_engine->setClickThrough(on);
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        reply["clickThrough"] = m_engine ? m_engine->isClickThrough() : false;
        writeJsonReply(client, reply);
        return;
    }

    if (cmd == QStringLiteral("snapshot")) {
        bool ok = false;
        if (m_engine)
            ok = m_engine->snapshotTo(arg);
        QJsonObject reply;
        reply["ok"] = ok;
        reply["cmd"] = cmd;
        reply["path"] = arg;
        writeJsonReply(client, reply);
        return;
    }

    if (cmd == QStringLiteral("quit")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        writeJsonReply(client, reply);
        emit quitRequested();
        return;
    }

    // open-settings：打开设置面板（自动化截图/验证用；等价于右键菜单"打开设置"）
    if (cmd == QStringLiteral("open-settings")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        writeJsonReply(client, reply);
        if (m_engine)
            m_engine->openSettings();
        return;
    }

    // open-chat：打开对话面板（自动化验证用；等价于右键菜单"打开对话"）。
    // T-213 之后单击宠物不再弹对话卡片，E14 改走这条与菜单项等价、又不依赖 GUI 点击的路径。
    if (cmd == QStringLiteral("open-chat")) {
        QJsonObject reply;
        reply["ok"] = m_conversation != nullptr;
        reply["cmd"] = cmd;
        if (m_conversation) {
            m_conversation->openPanel();
            reply["panelRequestCount"] = m_conversation->panelRequestCount();
        }
        writeJsonReply(client, reply);
        return;
    }

    // cred-probe <key>：读取由组合根注入的凭据读取器（不暴露 secret 本身，只报告存在性与长度）。
    // 供 E2E 验证"进程 A 写入 → 进程 B（宠物）可读"的跨进程持久化。
    if (cmd == QStringLiteral("cred-probe")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (!m_credentialProbe) {
            reply["probe"] = QStringLiteral("unavailable");
        } else {
            const auto v = m_credentialProbe(arg);
            reply["exists"] = v.has_value();
            reply["length"] = v ? v->size() : 0;
        }
        writeJsonReply(client, reply);
        return;
    }

    // ---- 待办提醒命令（REQ-204 / T-204）----
    // todo-add <title> <+ms|ISO时间>：添加待办，返回 {ok, id}
    // todo-list：返回 {ok, todos:[{id,title,dueAt,reminded}]}
    // todo-remove <id>：删除待办，返回 {ok, removed}
    if (cmd == QStringLiteral("todo-add")) {
        // 参数格式：<标题> | <时间>，用 " | " 分隔以免标题含空格产生歧义
        const int sep = arg.lastIndexOf(QStringLiteral("|"));
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (sep < 0 || !m_todo) {
            reply["ok"] = false;
            reply["error"] = m_todo ? QStringLiteral("格式：todo-add <标题> | <+ms 或 ISO时间>")
                                    : QStringLiteral("待办扩展未启用");
        } else {
            const QString title = arg.left(sep).trimmed();
            const QString when = arg.mid(sep + 1).trimmed();
            QDateTime due;
            if (when.startsWith(QLatin1String("+")))
                due = QDateTime::currentDateTime().addMSecs(when.mid(1).toLongLong());
            else
                due = QDateTime::fromString(when, Qt::ISODate);
            const QString id = m_todo->add(title, due);
            reply["ok"] = !id.isEmpty();
            if (id.isEmpty())
                reply["error"] = QStringLiteral("时间无效或标题为空");
            else
                reply["id"] = id;
        }
        writeJsonReply(client, reply);
        return;
    }

    if (cmd == QStringLiteral("todo-list")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        reply["todos"] = m_todo ? m_todo->listJson() : QJsonArray();
        writeJsonReply(client, reply);
        return;
    }

    if (cmd == QStringLiteral("todo-remove")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = true;
        reply["removed"] = m_todo ? m_todo->remove(arg) : false;
        writeJsonReply(client, reply);
        return;
    }

    // conv-status：对话扩展诊断（点击宠物是否触发 openPanel / 配置是否就绪）
    if (cmd == QStringLiteral("conv-status")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_conversation) {
            reply["present"] = true;
            reply["panelRequestCount"] = m_conversation->panelRequestCount();
            reply["configured"] = m_conversation->configured();
            reply["baseUrl"] = m_conversation->apiBaseUrl();
            reply["model"] = m_conversation->apiModel();
            reply["apiKeySet"] = m_conversation->apiKeySet();
            reply["busy"] = m_conversation->busy();
            reply["streamingText"] = m_conversation->streamingText();
            reply["lastError"] = m_conversation->lastError();
            reply["messageCount"] = m_conversation->messagesJson().size();
            reply["usingDefault"] = m_conversation->usingDefault();
            reply["customEnabled"] = m_conversation->customEnabled();
            reply["customReady"] = m_conversation->customReady();
        } else {
            reply["present"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-send <text>：经对话扩展发送一条消息（自动化验证真实 LLM 交互）
    if (cmd == QStringLiteral("conv-send")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_conversation ? m_conversation->sendMessage(arg) : false;
        writeJsonReply(client, reply);
        return;
    }

    // conv-send-images <text>|<path1>,<path2>：带图片发送（T-240 自动化验证用）
    if (cmd == QStringLiteral("conv-send-images")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        QStringList imgs;
        if (m_conversation) {
            const int sep = arg.indexOf(QLatin1Char('|'));
            const QString text = sep < 0 ? arg : arg.left(sep);
            const QString paths = sep < 0 ? QString() : arg.mid(sep + 1);
            for (const QString &p : paths.split(QLatin1Char(',')))
                if (!p.trimmed().isEmpty())
                    imgs.append(p.trimmed());
            reply["ok"] = m_conversation->sendMessageWithImages(text, imgs);
            reply["imageCount"] = imgs.size();
            reply["lastError"] = m_conversation->lastError();
            reply["supportsImages"] = m_conversation->supportsImages();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-supports-images：当前通道是否支持图片输入（T-240）
    if (cmd == QStringLiteral("conv-supports-images")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_conversation != nullptr;
        reply["supportsImages"] = m_conversation ? m_conversation->supportsImages() : false;
        reply["usingDefault"] = m_conversation ? m_conversation->usingDefault() : false;
        writeJsonReply(client, reply);
        return;
    }

    // conv-check-model：触发一次模型连通性自检（T-243 自动化验证用）。
    // 注意它是**异步**的：命令立即返回，真实结果要稍后读 conn-check-state。
    if (cmd == QStringLiteral("conv-check-model")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_conversation != nullptr;
        if (m_conversation)
            m_conversation->checkModelConnection();
        writeJsonReply(client, reply);
        return;
    }

    // conn-check-state：读连通性自检的结果（含上次成功时间与失败原因）
    if (cmd == QStringLiteral("conn-check-state")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_conversation != nullptr;
        if (m_conversation) {
            reply["checking"] = m_conversation->connChecking();
            reply["lastOkAt"] = m_conversation->lastModelOkAt();
            reply["failReason"] = m_conversation->lastModelFailReason();
            reply["text"] = m_conversation->connCheckText();
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-custom <0|1>：打开/关闭"使用自定义接口"开关（自动化验证用）
    if (cmd == QStringLiteral("conv-custom")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_conversation) {
            m_conversation->setCustomEnabled(arg.trimmed() != QStringLiteral("0"));
            reply["ok"] = true;
            reply["customEnabled"] = m_conversation->customEnabled();
            reply["usingDefault"] = m_conversation->usingDefault();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // T-237：conv-import 已删除（拖放/文件导入功能按用户要求砍掉，只剩手动输入）。
    // 自动化验证仍可用 conv-set-api 直接写三项配置 + conv-save 落盘。

    // conv-set-api <baseUrl>|<model>|<key>：直接写入自定义接口三项配置（自动化验证用）。
    // 存在的理由：手动输入的界面路径无法在无鼠标环境合成，需要一条等价的程序入口。
    if (cmd == QStringLiteral("conv-set-api")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_conversation) {
            const QStringList parts = arg.split(QLatin1Char('|'));
            const QString url = parts.value(0).trimmed();
            const QString model = parts.value(1).trimmed();
            const QString key = parts.value(2).trimmed();
            m_conversation->saveApiConfig(url, model, key);
            reply["ok"] = true;
            reply["customReady"] = m_conversation->customReady();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-save：把当前内存中的自定义配置落盘（等价于设置页的"立即保存"；自动化验证用）
    if (cmd == QStringLiteral("conv-save")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_conversation) {
            m_conversation->saveApiConfig(m_conversation->apiBaseUrl(), m_conversation->apiModel(), "");
            reply["ok"] = true;
            reply["customReady"] = m_conversation->customReady();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // ---- 飞书连接命令（REQ-232）----
    // feishu-status：连接状态 + 后端 + 能力清单（自动化断言与用户排查都用它）
    if (cmd == QStringLiteral("feishu-status")) {
        QJsonObject reply;
        reply["ok"] = m_feishu != nullptr;
        reply["cmd"] = cmd;
        if (m_feishu && m_feishuConnector) {
            reply["present"] = true;
            reply["state"] = static_cast<int>(m_feishuConnector->state());
            reply["stateText"] = m_feishu->stateText();
            reply["backend"] = m_feishuConnector->backendId();
            reply["backendName"] = m_feishuConnector->backendDisplayName();
            reply["backendAvailable"] = m_feishuConnector->backendAvailable();
            reply["lastError"] = m_feishu->lastError();   // 扩展会优先返回授权失败原因
            reply["appId"] = m_feishu->appId();
            reply["appCredentialsReady"] = m_feishu->appCredentialsReady();
            reply["authorizedUser"] = m_feishu->authorizedUser();
            reply["authorizing"] = m_feishu->isAuthorizing();
            QJsonArray caps;
            for (const QVariant &v : m_feishu->capabilityList()) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["name"] = m.value(QStringLiteral("name")).toString();
                o["scopes"] = m.value(QStringLiteral("scopes")).toString();
                caps.append(o);
            }
            reply["capabilities"] = caps;
        } else {
            reply["present"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-cred-selftest <字符数>：验证凭据存储的超长值分片读写（T-248）
    //
    // 为什么要留这个命令（而不是只在测试脚本里模拟）：
    // 分片逻辑在 C++ 侧实现，Python 只能模拟同样的约定，不能证明**真实代码**
    // 走通了。这个命令直接调 WindowsCredentialStore::set/get/remove，
    // 是唯一能证明"程序自己的凭据层能存超长 token"的手段。
    // 会写一个临时键 SpiritPet/_credSelfTest，结束后删除，不动真实凭证。
    if (cmd == QStringLiteral("feishu-cred-selftest")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const int n = qBound(1, arg.trimmed().toInt(), 200000);
        // 构造含多字节字符的值，顺便验证"按字符切块后字节数仍不超限"
        QString value;
        while (value.size() < n)
            value += QStringLiteral("u-测试ABC0123456789");
        value = value.left(n);

        reply["requestedChars"] = n;
        reply["utf8Bytes"] = value.toUtf8().size();

        const bool wrote = m_credentialStore->set(QStringLiteral("_credSelfTest"), value);
        reply["writeOk"] = wrote;
        reply["writeErrno"] = static_cast<double>(m_credentialStore->lastError());

        if (wrote) {
            const auto back = m_credentialStore->get(QStringLiteral("_credSelfTest"));
            reply["readOk"] = back.has_value();
            reply["roundTripEqual"] = back.has_value() && *back == value;
            reply["readChars"] = back.has_value() ? back->size() : 0;
            m_credentialStore->remove(QStringLiteral("_credSelfTest"));
            const auto gone = m_credentialStore->get(QStringLiteral("_credSelfTest"));
            reply["cleanupOk"] = !gone.has_value();
        }
        reply["ok"] = wrote && reply.value("roundTripEqual").toBool()
                      && reply.value("cleanupOk").toBool();
        writeJsonReply(client, reply);
        return;
    }

    // feishu-auth-snapshot-selftest：验证「授权快照 → 清空 → 还原」这条链路（T-249）
    //
    // 为什么需要它：自测 E20 为了造"未连接"状态会调 disconnectFeishu()，而它按语义
    // 会连 token 一起清掉（对用户点"断开"来说这是正确的）。修法是断言前快照、断言后
    // 还原——但**如果本机当前没有授权，E20 只会打印「无需还原」，等于什么也没验**。
    // 2026-12-13 就正好是这个情况：E20 之前已经把真实 token 删掉了，自测全绿却证明不了
    // 还原有效。所以这条命令自己造一份假 token 来验，不依赖用户状态。
    //
    // 与 feishu-cred-selftest 的分工：那条验"凭据层能不能存超长值"，
    // 这条验"授权状态能不能原样往返"。两者都会还原现场，不动真实凭证。
    if (cmd == QStringLiteral("feishu-auth-snapshot-selftest")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            // 先记下真实状态，结束时原样写回
            const QString realSnapshot = m_feishu->exportAuthState();
            reply["hadRealAuth"] = !realSnapshot.isEmpty();

            // 造一份假授权（含超长 token，顺带覆盖分片路径）
            QString fakeAccess;
            while (fakeAccess.size() < 3000)
                fakeAccess += QStringLiteral("u-fake-test-0123456789");
            fakeAccess = fakeAccess.left(3000);
            const QString fakeRefresh = QStringLiteral("ur-fake-refresh-token");

            QJsonObject fake;
            fake.insert(QStringLiteral("a"), fakeAccess);
            fake.insert(QStringLiteral("r"), fakeRefresh);
            fake.insert(QStringLiteral("s"), QStringLiteral("contact:user.base:readonly"));
            fake.insert(QStringLiteral("ae"), QStringLiteral("9999999999"));
            fake.insert(QStringLiteral("re"), QStringLiteral("9999999999"));
            const QString fakeJson =
                QString::fromUtf8(QJsonDocument(fake).toJson(QJsonDocument::Compact));

            reply["importFakeOk"] = m_feishu->importAuthState(fakeJson);
            const QString snap = m_feishu->exportAuthState();
            reply["snapshotLen"] = snap.size();

            // 关键一段：清空后必须真的读不到，否则"还原"什么也没证明
            m_feishu->disconnectFeishu();
            reply["afterClearEmpty"] = m_feishu->exportAuthState().isEmpty();

            // 还原，逐字段比对（不只比长度——长度相同、内容不同也算失败）
            const bool restored = m_feishu->importAuthState(snap);
            const QString backJson = m_feishu->exportAuthState();
            const QJsonObject back = QJsonDocument::fromJson(backJson.toUtf8()).object();
            reply["restoreOk"] = restored;
            reply["accessTokenRoundTrip"] =
                back.value(QStringLiteral("a")).toString() == fakeAccess;
            reply["refreshTokenRoundTrip"] =
                back.value(QStringLiteral("r")).toString() == fakeRefresh;
            reply["scopeRoundTrip"] =
                back.value(QStringLiteral("s")).toString()
                == QLatin1String("contact:user.base:readonly");

            // 现场还原：有真实授权就写回，本来没有就清干净（别留下测试用的假 token）
            if (realSnapshot.isEmpty()) {
                m_feishu->disconnectFeishu();
                reply["cleanupOk"] = m_feishu->exportAuthState().isEmpty();
            } else {
                reply["cleanupOk"] = m_feishu->importAuthState(realSnapshot)
                                     && m_feishu->exportAuthState() == realSnapshot;
            }

            reply["ok"] = reply.value("importFakeOk").toBool()
                          && reply.value("afterClearEmpty").toBool()
                          && reply.value("restoreOk").toBool()
                          && reply.value("accessTokenRoundTrip").toBool()
                          && reply.value("refreshTokenRoundTrip").toBool()
                          && reply.value("scopeRoundTrip").toBool();
        } else {
            reply["ok"] = false;
            reply["error"] = "飞书扩展未注册";
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-inject-auth：往凭据管理器写一份**假**授权，专供"自测会不会删授权"的验证（T-249）
    //
    // 为什么必须能注入：验证"跑自测不删授权"需要先有授权。真实授权要人点浏览器同意，
    // 自动化跑不出来；而 `feishu-auth-snapshot-selftest` 那条命令验完就清理，不能当前置。
    // 这里只写假 token，配合 `feishu-inject-auth clear` 清除，别让假数据留在用户机器上。
    if (cmd == QStringLiteral("feishu-inject-auth")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (!m_feishu) {
            reply["ok"] = false;
            reply["error"] = "飞书扩展未注册";
            writeJsonReply(client, reply);
            return;
        }
        if (arg.trimmed() == QLatin1String("clear")) {
            m_feishu->disconnectFeishu();
            reply["ok"] = m_feishu->exportAuthState().isEmpty();
            reply["cleared"] = true;
        } else {
            // 3000 字符：同时覆盖"超 2560 上限必须分片"这条路径
            QString fakeAccess;
            while (fakeAccess.size() < 3000)
                fakeAccess += QStringLiteral("u-injected-fake-0123456789");
            QJsonObject fake;
            fake.insert(QStringLiteral("a"), fakeAccess.left(3000));
            fake.insert(QStringLiteral("r"), QStringLiteral("ur-injected-fake-refresh"));
            fake.insert(QStringLiteral("s"), QStringLiteral("contact:user.base:readonly"));
            fake.insert(QStringLiteral("ae"), QStringLiteral("9999999999"));
            fake.insert(QStringLiteral("re"), QStringLiteral("9999999999"));
            const QString json =
                QString::fromUtf8(QJsonDocument(fake).toJson(QJsonDocument::Compact));
            reply["ok"] = m_feishu->importAuthState(json);
            reply["injected"] = true;
            reply["snapshotLen"] = m_feishu->exportAuthState().size();
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-set-app <appId>|<appSecret>：写入飞书应用凭证（存凭据管理器）
    if (cmd == QStringLiteral("feishu-set-app")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            const int sep = arg.indexOf(QStringLiteral("|"));
            const QString id = sep < 0 ? arg.trimmed() : arg.left(sep).trimmed();
            const QString sec = sep < 0 ? QString() : arg.mid(sep + 1).trimmed();
            m_feishu->saveAppCredentials(id, sec);
            reply["ok"] = true;
            reply["appCredentialsReady"] = m_feishu->appCredentialsReady();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-clear-app：清空 App 凭证与授权（用户换飞书应用 / 彻底断开时用）
    if (cmd == QStringLiteral("feishu-clear-app")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            m_feishu->clearAppCredentials();
            reply["ok"] = true;
            reply["appCredentialsReady"] = m_feishu->appCredentialsReady();
            reply["appId"] = m_feishu->appId();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-auth-url：发起授权并返回授权链接（不自动开浏览器，便于自动化/无桌面环境取链接）
    if (cmd == QStringLiteral("feishu-auth-url")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            QString url;
            QMetaObject::Connection c = QObject::connect(
                m_feishu, &FeishuExtension::authUrlReady,
                [&url](const QString &u) { url = u; });
            const bool started = m_feishu->startAuthorization();
            QObject::disconnect(c);
            reply["ok"] = started;
            reply["authUrl"] = url;
            reply["authorizing"] = m_feishu->isAuthorizing();
            if (!started)
                reply["error"] = m_feishu->lastError();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-check：轻量连通性自检，返回可直接展示的中文结论（T-243）
    if (cmd == QStringLiteral("feishu-check")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            reply["ok"] = true;
            reply["result"] = m_feishu->checkConnection();
            reply["stateText"] = m_feishu->stateText();
            reply["connected"] = m_feishu->isConnected();
            reply["lastConnectedAt"] = m_feishu->lastConnectedAt();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-connect：发起连接（真实探测，可能较慢）
    if (cmd == QStringLiteral("feishu-connect")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            m_feishu->connectFeishu();
            reply["ok"] = true;
            reply["state"] = m_feishuConnector ? static_cast<int>(m_feishuConnector->state()) : -1;
            reply["stateText"] = m_feishu->stateText();
            reply["lastError"] = m_feishu->lastError();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-disconnect：断开
    if (cmd == QStringLiteral("feishu-disconnect")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            m_feishu->disconnectFeishu();
            reply["ok"] = true;
            reply["state"] = m_feishuConnector ? static_cast<int>(m_feishuConnector->state()) : -1;
            reply["stateText"] = m_feishu->stateText();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // feishu-query <capability> [from] [to]：查询一个能力（不依赖真实授权也可验证拒绝路径）
    if (cmd == QStringLiteral("feishu-query")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_feishu) {
            const QStringList parts = arg.split(QStringLiteral("|"));
            const QVariantMap r = m_feishu->queryCapability(parts.value(0).trimmed(),
                                                            parts.value(1).trimmed(),
                                                            parts.value(2).trimmed());
            reply["ok"] = r.value(QStringLiteral("ok")).toBool();
            reply["error"] = r.value(QStringLiteral("error")).toString();
            reply["hint"] = r.value(QStringLiteral("hint")).toString();
            reply["data"] = r.value(QStringLiteral("data")).toString();
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-inject <role> | <content>：注入一条消息（不经网络、不消耗额度），仅用于自动化截图验证界面。
    // 同时打开对话面板。返回注入前的历史长度，调用方可经 conv-truncate 恢复现场。
    if (cmd == QStringLiteral("conv-inject")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_conversation) {
            const int sep = arg.indexOf(QStringLiteral("|"));
            const QString role = (sep < 0 ? QStringLiteral("user") : arg.left(sep).trimmed());
            const QString content = (sep < 0 ? arg : arg.mid(sep + 1).trimmed());
            reply["before"] = m_conversation->injectMessageForTest(role, content);
            m_conversation->openPanel();
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // conv-truncate <n>：把对话历史截断到前 n 条（配合 conv-inject 恢复用户真实对话记录）
    if (cmd == QStringLiteral("conv-truncate")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_conversation) {
            m_conversation->truncateHistoryForTest(arg.trimmed().toInt());
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        writeJsonReply(client, reply);
        return;
    }

    // activate 及任何未知命令：保持旧行为——激活窗口
    QJsonObject reply;
    reply["ok"] = true;
    reply["cmd"] = cmd.isEmpty() ? QStringLiteral("activate") : cmd;
    writeJsonReply(client, reply);
    onActivationRequested();
}

} // namespace SpiritPet
