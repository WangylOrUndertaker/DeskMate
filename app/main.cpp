#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQmlError>
#include <QDir>
#include <QFile>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>
#include <QImage>
#include <QPainter>
#include <QDebug>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTimeZone>
#include <QLocalSocket>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QEventLoop>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QMouseEvent>
#include <QQuickItem>
#include <QScreen>
#include <QTcpServer>
#include <QMutex>
#include <QMutexLocker>
#include <algorithm>

#include "platform/SingleInstanceGuard.h"
#include "platform/WindowDragHelper.h"
#include "integration/Scheduler.h"
#include "integration/MockConnector.h"
#include "integration/WindowsCredentialStore.h"
#include "integration/OpenAiLlmClient.h"

#include <windows.h>

#include "core/AppCore.h"
#include "core/AppShell.h"
#include "selftest.h"
#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"
#include "platform/AutoStart.h"
#include "features/todo/TodoExtension.h"
#include "features/todo/TodoIntent.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "integration/FeishuConnector.h"
#include "integration/FeishuOAuthBackend.h"
#include "integration/IFeishuBackend.h"
#include "integration/HttpClient.h"
#include "integration/FeishuCapabilities.h"

// ---- 日志出口（T-217）----
// 程序是 GUI 子系统（CMakeLists: WIN32_EXECUTABLE），双击运行不会分配控制台，
// 从 PowerShell 启动也不会自动附加到父控制台 → stdout/stderr 无处可去，qInfo 全部丢失。
// 自动化（selftest.ps1 / e2e_test.py）靠解析日志断言，因此必须留一个可靠的落盘通道：
//   DeskMate.exe --selftest --log <file>   把全部日志写入文件（同时尽量仍写 stderr）
// 不传 --log 时行为与以前一致（照常写 stderr，只是没有控制台时看不到）。
static QString g_logFilePath;
static QtMessageHandler g_prevMessageHandler = nullptr;

static void fileLogHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    static QMutex mutex;
    QMutexLocker locker(&mutex);
    QFile f(g_logFilePath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        const char *level = "INFO";
        switch (type) {
        case QtDebugMsg:    level = "DEBUG"; break;
        case QtInfoMsg:     level = "INFO"; break;
        case QtWarningMsg:  level = "WARN"; break;
        case QtCriticalMsg: level = "CRIT"; break;
        case QtFatalMsg:    level = "FATAL"; break;
        }
        f.write(QStringLiteral("[%1] %2\n").arg(QLatin1String(level), msg).toUtf8());
        f.close();
    } else {
        // 打不开日志文件不能影响主流程，退回默认处理器
        if (g_prevMessageHandler)
            g_prevMessageHandler(type, ctx, msg);
    }
}

int main(int argc, char *argv[])
{
    // 高 DPI 支持
    QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DeskMate"));
    app.setOrganizationName(QStringLiteral("DeskMate"));

    // --selftest：交互自检模式，跑外壳级断言后退出（供交付前验证，不依赖人工点击）
    // --log <file>：日志落盘（T-217，GUI 子系统没有控制台，自动化必须经文件取日志）
    bool selfTest = false;
    const QStringList args = app.arguments();
    selfTest = args.contains(QStringLiteral("--selftest"));

    // --snapshot / --skip-heavy 随宠物路径一起删掉了（T-288 步骤 2）：
    // 前者截的是宠物窗（含气泡窗合成），后者跳的是 E11 的皮肤/尺寸段——
    // 而皮肤与尺寸本身已随 PetModel 删除。留着一个永远走不到 else 的参数
    // 只会让人以为"这个选项还在"。当前主窗截图见 tools/test/capture_shell.py。

    const int logIdx = args.indexOf(QStringLiteral("--log"));
    if (logIdx >= 0 && logIdx + 1 < args.size()) {
        g_logFilePath = args.at(logIdx + 1);
        QFile::remove(g_logFilePath);   // 每次运行覆盖，避免上次残留干扰断言
        g_prevMessageHandler = qInstallMessageHandler(fileLogHandler);
    }

    // 透明窗口需要 OpenGL 支持 alpha 通道
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);

    // 组合根注入 ①：调度器实例由 app 层创建，内核与扩展只持有 IScheduler*（ARCHITECTURE R8）。
    // 必须在 AppCore::initialize() 之前存在——待办扩展（T-204）在注册时即取得该指针。
    // 栈对象析构顺序为构造逆序：scheduler 先于 petApp 构造 → 晚于 petApp 析构，
    // 保证扩展 shutdown() 解除引用后调度器才被销毁，不会留下悬挂定时器回调。
    DeskMate::Scheduler scheduler;

    // 组合根注入 ②：凭据存储由 app 层创建并注入内核（内核只持 std::function，不依赖 integration/）。
    // 组合根注入 ③（T-205）：LLM 客户端 + 凭据存储 → AI 对话扩展。
    // 与 WorkBuddy 无关联：接口地址/密钥/模型全部由用户配置，可随时在设置里更换。
    // 两者都必须在 petApp.initialize() 之前注入：setupExtensions() 在 initialize() 内部注册扩展，
    // 届时扩展就要取得这些指针（与调度器同样的道理）。
    // 栈对象析构顺序为构造逆序：先于 petApp 构造 → 晚于 petApp 析构，
    // 保证扩展 shutdown() 解除引用后它们才被销毁（铁律 12）。
    DeskMate::WindowsCredentialStore credentialStore;
    DeskMate::OpenAiLlmClient llmClient;
    // 飞书 OAuth 后端（D-33）：DeskMate**自己**完成授权，不依赖任何外部 CLI。
    // 依赖凭据存储 + HTTP 客户端，都在 app 层组装后注入，内核不认识这些细节。
    DeskMate::HttpClient httpClient;
    // 堆分配：所有权在 initialize() 时转交 AppCore（setParent），
    // 由它随内核一起销毁。绝不能用栈对象——setParent 后会被 Qt 二次析构。
    auto *feishuConnector = new DeskMate::FeishuConnector(
        std::unique_ptr<DeskMate::IFeishuBackend>(
            new DeskMate::FeishuOAuthBackend(&credentialStore, &httpClient)));

    DeskMate::AppCore petApp;
    // 调度器必须在 initialize() 之前注入：setupExtensions() 在 initialize() 内部注册待办扩展，
    // 届时扩展就要取得 IScheduler*（见 AppCore::setupExtensions）
    petApp.setScheduler(&scheduler);
    petApp.setCredentialProbe([&credentialStore](const QString &key) { return credentialStore.get(key); });
    petApp.setLlmClient(&llmClient);
    petApp.setCredentialStore(&credentialStore);
    // 飞书连接器（含 OAuth 后端）所有权转交内核，且必须在 initialize() 之前注入
    petApp.setFeishuConnector(feishuConnector);
    if (!petApp.initialize()) {
        // 已有实例在运行：已通知旧实例激活，本实例静默退出。
        // ⚠ 但 --selftest 时不能静默——自测被单实例拦下会表现为"秒退 + 无日志"，
        // 自动化从日志里读不到任何断言，容易被误认为"跑完了"。明确报错退出。
        if (selfTest) {
            qWarning() << "[DeskMate][selftest] ABORTED: 已有 DeskMate 实例在运行，"
                          "自测无法执行。请先退出已运行的实例（或 Stop-Process DeskMate）后重试。";
            return 2;
        }
        return 0;
    }


    QQmlApplicationEngine engine;

    // 暴露 C++ 对象给 QML（QML 仅做视图层，业务逻辑全部在 C++）
    // AppCore 负责所有对象的创建与连线，这里只做注入
    //
    // T-288：petEngine / petModel 两个 context property 已随宠物删除。
    // 它们原本只服务 Main.qml / PetView.qml / BubbleWindow.qml 那套视图；
    // 主窗视图读的是 appShell。若保留注入，QML 里 `petEngine ? … : …`
    // 的写法会对一个永远为 null 的对象求值——看起来能用，实际永不生效。
    //
    // 名字为什么还叫 petSettings（带"pet"前缀，字面意思已过时）：
    // 它是**活着的**，pages/SettingsPage.qml 有 4 处实际读取（任务通知/开机自启
    // 两个开关的 checked + onToggled）。改名要同时动 C++ 与 QML 两侧，收益只是
    // 名字好听——而改名失败的代价是设置页读不到配置（QML 对不存在的标识符不会
    // 编译报错，只在运行时为 undefined，表现为开关点不动）。**不为美观承担静默
    // 失效的风险。** 真要改的话，判据是：QML 4 处 + C++ 这 1 处同时改，跑 E15
    // 看开关是否仍翻转。（T-935 删 SettingsPanel.qml 后读取方只剩 SettingsPage。）
    DeskMate::SettingsStore *settings = petApp.settings();
    if (settings)
        engine.rootContext()->setContextProperty(QStringLiteral("petSettings"), settings);
    // conversation 必须在 engine.load() 之前注入：QML 在加载时解析标识符，
    // 之后注入的 context property 对已加载组件不可见（曾因注入过晚导致单击无响应）。
    DeskMate::ConversationExtension *conversation = petApp.conversation();
    if (conversation)
        engine.rootContext()->setContextProperty(QStringLiteral("conversation"), conversation);

    // 飞书（REQ-232）：设置页的飞书配置卡片（FeishuSetupCard）与功能页绑定它。
    // T-923 起配置卡片挂回设置页（D-78：D-57 的「功能手册」窗口已无实例化点，
    // 凭证配置与 AI 模型配置同页，用户找「在哪填 App ID」第一反应是设置页）。
    if (DeskMate::FeishuExtension *feishu = petApp.feishu())
        engine.rootContext()->setContextProperty(QStringLiteral("feishu"), feishu);

    // 功能手册的能力表（T-277）：手册页按分类渲染它。
    // 名字用 featureManualModel 而不是 featureManual——后者是 QML 里根窗口的 id，
    // 同名会让 QML 侧读到自己（id 优先于 context property），表现为"分类列表为空"。
    if (DeskMate::FeatureManual *manual = petApp.manual())
        engine.rootContext()->setContextProperty(QStringLiteral("featureManualModel"), manual);

    // ============================================================
    // 主窗口外壳（T-286 形态大改版；T-288 起是唯一形态）
    // ============================================================
    // 窗口本身由 MainWindow.qml 创建，这里只把 function 层接到它上面。
    // 之前这里是 `--shell` 参数分流的第二支，另一支是宠物窗；宠物已删除，
    // 分流随之消失，本段现在是 main 的主线而不是可选分支。
    auto *shell = new DeskMate::AppShell(&app);

    // T-288：外壳是唯一的业务宿主，必须拿到组合根的总线与设置实例。
    // 传的是 petApp 里那两个实例本身，不是拷贝——提醒开关、待办数据
    // 都只有一份，复制就会出现"设了没生效"。
    petApp.setShell(shell);
    shell->setBus(petApp.bus());
    shell->setSettings(petApp.settings());

    // 待办适配：能力层只经命令通道对外，没有 Q_PROPERTY。
    // 在外壳这一层做形状转换，不改能力层的接口形态（理由见 AppShell.h）。
    if (DeskMate::TodoExtension *todo = petApp.todo()) {
        shell->setTodoSource(
            [todo]() -> QVariantList {
                // listJson 已排好序，但 dueAt 是**原始 ISO 字符串**
                // （形如 2026-12-16T09:00:00）。直接显示会变成一长串
                // 机器时间，用户在列表里读不出"什么时候提醒我"。
                //
                // 在这里转成人话：今天/明天/后天 + 时分，其余显示月日。
                // 判断放在适配层而不是 QML：日期语义属于展示逻辑，
                // 但 QML 里做会让每个视图各写一遍、且时区处理容易错。
                QVariantList out;
                const QJsonArray arr = todo->listJson();
                const QDateTime now = QDateTime::currentDateTime();
                for (const QJsonValue &v : arr) {
                    QVariantMap m = v.toObject().toVariantMap();
                    const QDateTime due = QDateTime::fromString(
                        m.value(QStringLiteral("dueAt")).toString(), Qt::ISODate);
                    if (due.isValid()) {
                        const int days = now.date().daysTo(due.date());
                        QString when;
                        if (days == 0)       when = QStringLiteral("今天 ");
                        else if (days == 1)  when = QStringLiteral("明天 ");
                        else if (days == 2)  when = QStringLiteral("后天 ");
                        else if (days < 0)   when = QStringLiteral("已逾期 ");
                        else                 when = QStringLiteral("%1月%2日 ")
                                 .arg(due.date().month()).arg(due.date().day());
                        m.insert(QStringLiteral("dueText"),
                                 when + due.time().toString(QStringLiteral("HH:mm")));
                        // overdue 单独给一个布尔：QML 不该靠字符串前缀
                        // 判断"是不是逾期了"（那是脆弱的隐式契约——
                        // 改一次文案就静默失效）。
                        m.insert(QStringLiteral("overdue"), days < 0);
                    } else {
                        m.insert(QStringLiteral("dueText"), QString());
                    }
                    out.append(m);
                }
                return out;
            },
            [todo](const QString &title, const QDateTime &dueAt) -> QString {
                return todo->add(title, dueAt);
            },
            [todo](const QString &id) -> bool { return todo->complete(id); },
            [todo](const QString &id) -> bool { return todo->remove(id); },
            // T-925/T-926：自然语言→(事由, 时间)。走 **与聊天完全相同** 的
            // parseTodoIntent，避免两处各写一套正则导致"对话里对、待办页不对"。
            // 放在 app 层是因为这里允许依赖 features（core 不允许，见 check-deps.py）。
            [](const QString &raw, QString *title, QDateTime *dueAt, QString *hint) -> bool {
                const DeskMate::TodoIntent r =
                    DeskMate::parseTodoIntent(raw, QDateTime::currentDateTime());
                switch (r.kind) {
                case DeskMate::TodoIntentKind::Ready:
                    if (title) *title = r.title;
                    if (dueAt) *dueAt = r.dueAt;
                    if (hint) hint->clear();
                    return true;
                case DeskMate::TodoIntentKind::Ignore:
                    // 待办页不是闲聊场景，用户就是来记事的：按"没说时间"处理，
                    // 不能静默丢掉他输入的内容。
                    if (hint) *hint = QStringLiteral("没看出什么时候提醒你，加个时间试试，比如「20分钟后」");
                    return false;
                case DeskMate::TodoIntentKind::NeedTime:
                    // **不再偷偷给 1 小时**。历史 bug 正是这个默认值让用户
                    // 以为"我说 1 分钟它也显示一小时"。
                    if (hint) *hint = QStringLiteral("还差个时间，试试「20分钟后」「明天九点」");
                    return false;
                case DeskMate::TodoIntentKind::NeedTitle:
                    if (hint) *hint = QStringLiteral("还差个事由，告诉我要提醒你做什么");
                    return false;
                case DeskMate::TodoIntentKind::Ambiguous:
                    if (hint) *hint = r.ambiguity.isEmpty()
                                          ? QStringLiteral("时间不太确定，能说得更具体吗？")
                                          : r.ambiguity;
                    return false;
                }
                return false;
            });

        // T-288：提醒气泡上的「完成」必须真的处理待办（T-281 的判据）。
        // 这条与上面 setTodoSource 的 completeFn 是**两个入口**：
        //   · completeFn      = 待办页列表里勾选完成
        //   · reminderComplete = 气泡上按「完成」
        // 都指向 todo->complete，但调用时机不同（气泡那条要先收气泡）。
        // 不能省成一条：省了之后气泡上的按钮就只会收气泡、数据不动，
        // 表现是"点了完成，待办还在列表里"。
        shell->setReminderCompleteHandler(
            [todo](const QString &id) { todo->complete(id); });
    }

    engine.rootContext()->setContextProperty(QStringLiteral("appShell"), shell);

    engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
    if (engine.rootObjects().isEmpty()) {
        // ⚠ QQmlApplicationEngine 没有 errors()——那是 QQmlComponent 的。
        // Qt 5 里引擎级的 QML 错误只能从对象树是否建成为空来判断；
        // 具体错误已经由 Qt 自己打到日志（qWarning）里了。
        qCritical() << "[DeskMate] MainWindow.qml load failed（详见上方 QML 报错）";
        return -1;
    }

    QWindow *shellWindow = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    if (shellWindow) {
        shell->attachWindow(shellWindow);
        // T-288：两处都要调，职责不同。
        //   · shell->attachWindow  → 设窗口标志（去 Tool/置顶/无边框），管"长什么样"
        //   · petApp.attachWindow  → 记下这是主窗，管"第二次启动时把谁唤到前台"
        // 只调前者的话，onActivationRequested 里 m_window 恒为 null，
        // 用户重复双击 exe 只会"没反应"且日志无错——宠物路径时代没有这个缺口，
        // 因为那时 main.cpp 调的就是本函数。
        petApp.attachWindow(shellWindow);
        shell->setupTray();
    }

    // --page <name>：指定初始页。供截图核对与冒烟检查用——
    // 否则要核对「设置页长什么样」就得靠人手动点，不可自动化。
    const int pageIdx = args.indexOf(QStringLiteral("--page"));
    if (pageIdx >= 0 && pageIdx + 1 < args.size())
        shell->setCurrentPage(args.at(pageIdx + 1));

    QObject::connect(shell, &DeskMate::AppShell::quitRequested,
                     &app, [&app]() { app.quit(); });

    // 命令通道的 quit 也必须真的退出。
    //
    // 这两个信号**不是同一个**：上面那个是外壳自己在托盘菜单/设置页里
    // 请求退出，下面这个是 `AppCore` 收到管道命令 `quit` 后发出的。
    // T-288 删宠物时把这一行一起删掉了（当时它紧挨着 petEngine 的同类连接），
    // 于是 `quit` 命令变成：**回 ok=true、进程纹丝不动**。
    //
    // 为什么这种缺陷特别难发现：e2e 的 C3 用例只校验「命令返回 ok 且退出码为 0」，
    // 而进程不退出时它根本不返回——表现为测试卡住/超时，看起来像环境问题；
    // 人工更不会察觉，因为点托盘退出走的是上面那条**还活着的**连接。
    // 这次是构建时报 LNK1104 才发现旧进程一直占着 exe。**两条退出路径要分别接线。**
    QObject::connect(&petApp, &DeskMate::AppCore::quitRequested,
                     &app, [&app]() { app.quit(); });

    // 自检模式（--selftest）：断言已拆入 app/selftest.cpp（T-937）。
    if (selfTest)
        DeskMate::runSelfTest(app, shell, petApp);

    const int rc = app.exec();
    delete shell;
    return rc;
}
