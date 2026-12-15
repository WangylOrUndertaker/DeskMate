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
    // 它是**活着的**，SettingsPanel.qml 有 5 处实际读取（178/310/311/317/318）。
    // 改名要同时动 C++ 与 QML 两侧，收益只是名字好听——而改名失败的代价
    // 是设置页读不到配置（QML 对不存在的标识符不会编译报错，只在运行时为
    // undefined，表现为开关点不动）。**不为美观承担静默失效的风险。**
    // 真要改的话，判据是：QML 里 5 处 + C++ 这 1 处同时改，并跑 E15 看开关是否仍翻转。
    DeskMate::SettingsStore *settings = petApp.settings();
    if (settings)
        engine.rootContext()->setContextProperty(QStringLiteral("petSettings"), settings);
    // conversation 必须在 engine.load() 之前注入：QML 在加载时解析标识符，
    // 之后注入的 context property 对已加载组件不可见（曾因注入过晚导致单击无响应）。
    DeskMate::ConversationExtension *conversation = petApp.conversation();
    if (conversation)
        engine.rootContext()->setContextProperty(QStringLiteral("conversation"), conversation);

    // 飞书（REQ-232）：手册页的「飞书办公」分类与其配置卡片绑定它。
    // 注意它已不在设置页——T-277 把飞书配置整体迁到功能手册（REQ-277）。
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

// ============================================================
    // 自检模式（--selftest）：进程内行为断言
    // ============================================================
    // T-288 步骤 3：这里现在是**唯一**一套自测。原来的 E1~E28 全部建立在
    // 「根窗口是宠物窗、petEngine 附着其上」这个前提上，宠物删掉后
    // 它们一条都不成立。按用户拍板的方案 A 重写：
    //
    //   「外壳断言扩到覆盖原有业务能力（窗口置顶/隐藏、托盘往返、
    //     提醒往返、待办往返、页面切换、截图核验），总数可能从 28 降到 20 左右」
    //
    // 编号仍是 E<n> 且连续到 E23——tools/dev/selftest.ps1 与 check-doc-sync.py
    // 按 `E<n>\b` 从日志里抓编号（铁律 17）。门禁不能变，所以要改的是
    // 断言本身，不是它读日志的方式。
    //
    // 为什么敢从 28 降到 20：原来那 28 条里有 11 条只对宠物有意义
    //（情绪叠加态、帧动画、拖拽、点击穿透、皮肤、尺寸、气泡窗几何）。
    // 覆盖它们的是"宠物没了"这个事实本身，再断言只是给已删除的东西写墓碑。
    // 真正要守住的是**用户每天会用到的动作**，那些一条没少。
    if (selfTest) {
        QTimer::singleShot(1200, &app, [shell, &app, &petApp]() {
            int pass = 0, fail = 0;
            // ⚠ 编号必须进输出行。selftest.ps1 用 `E$e\b` 抓行判 PASS；
            //    只写名字不写编号时，门禁会认为"E1 未 PASS"而整体失败，
            //    而那其实是"编号不存在"。两种失败长得一样，必须避免。
            //
            // ⚠⚠ 行尾必须带 "PASS" 字样。门禁的判据是这一行里 `-match 'PASS'`，
            //    不是看 ✅ 图标——图标是人看的，PASS 是机器看的。
            //    第一版只写了 "✅ E1 主窗默认可见"，20 条全绿、退出码 0，
            //    门禁却报「E1~E20 未 PASS」，因为那行里没有 PASS 这两个字母。
            //    这类失败最费时间：产品是对的，报告说全错。
            auto check = [&](int no, bool cond, const char *name) {
                const QString tag = QStringLiteral("E%1").arg(no);
                if (cond) {
                    ++pass;
                    qInfo().noquote() << "  ✅" << tag << name << "PASS";
                } else {
                    ++fail;
                    qWarning().noquote() << "  ❌" << tag << name << "FAILED";
                }
            };

            qInfo().noquote() << "[DeskMate][selftest] 主窗行为断言（E1~E24）：";

            // ---- 窗口与托盘（E1~E5）----------------------------------
            check(1, shell->isWindowVisible(), "主窗默认可见");
            check(2, shell->isTrayCreated(), "托盘图标已创建");
            // 托盘提示是用户唯一能在图形界面里看到产品名的地方。
            // isTrayCreated() 只证明 NIM_ADD 成功，提示文本可以是旧品牌名、
            // 空串或乱码都不影响它返回 true——所以必须单独断言。
            check(3, shell->trayTip() == QStringLiteral("DeskMate"),
                  "托盘提示=DeskMate");
            // 内嵌图标能否加载：hIcon 失败会退回系统默认图标，
            // 表现为"托盘里是个空白方块"。这条在 T-287 首次运行时真的红过，
            // 暴露了托盘一直用系统默认图标的既有 bug。
            // ⚠ 用名称 L"IDI_APPICON"（app.rc 里没 #define，被编成字符串名），
            // 不是 MAKEINTRESOURCEW(1)：后者查 RT_GROUP_ICON 永远失败。
            check(4, static_cast<HICON>(LoadImageW(GetModuleHandle(nullptr),
                                                  L"IDI_APPICON", IMAGE_ICON,
                                                  0, 0, LR_DEFAULTSIZE | LR_SHARED))
                        != nullptr,
                  "exe 内嵌品牌图标可加载");

            // ---- 窗口图标 / 任务栏可见（T-917）-----------------------------
            // E4 只查"exe 里有没有图标资源"，**不查窗口有没有用它**。
            // 两件事完全不同：不设 QWindow::setIcon 时 E4 照样 PASS，
            // 而任务栏显示的是通用默认图标。
            QWindow *mw = shell->window();
            HWND mainHwnd = mw ? reinterpret_cast<HWND>(mw->winId()) : nullptr;
            check(21, mainHwnd
                          && SendMessageW(mainHwnd, WM_GETICON, ICON_BIG, 0) != 0,
                  "窗口大图标已设置（标题栏/任务栏）");
            check(22, mainHwnd
                          && SendMessageW(mainHwnd, WM_GETICON, ICON_SMALL, 0) != 0,
                  "窗口小图标已设置（Alt+Tab）");
            // 任务栏可见的判据是**没有** WS_EX_TOOLWINDOW：
            // Tool 窗口是"辅助浮窗"，Windows 不给它任务栏按钮。
            // 宠物形态用 Qt::Tool 是对的（那时是贴桌面小窗），
            // 换成常驻主窗后必须去掉，否则用户切走就找不回来。
            check(23, mainHwnd
                          && (GetWindowLongW(mainHwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0,
                  "任务栏可见（无 WS_EX_TOOLWINDOW）");
            // 托盘图标尺寸（T-917）。这条挡的是"图标在、但尺寸错"——
            // LR_DEFAULTSIZE 会取 32×32（窗口图标度量），而托盘要的是
            // SM_CXSMICON（16/20/24）。传 32 进去 Explorer 会缩到 16，
            // **缩放必然发虚**，而 E2「托盘图标已创建」照样 PASS。
            // 判据写成"等于系统小图标度量"，与机器 DPI 无关，换屏也成立。
            check(24, shell->trayIconWidth() == GetSystemMetrics(SM_CXSMICON),
                  "托盘图标尺寸=系统小图标度量（不发虚）");
            // 托盘显隐往返：关窗=收进托盘、再点回来。这是"常驻主窗"形态的
            // 核心交互（用户决策：关窗不退出，托盘常驻）。
            shell->hideToTray();
            const bool hidden = !shell->isWindowVisible();
            shell->showWindow();
            const bool shownBack = shell->isWindowVisible();
            check(5, hidden && shownBack, "托盘往返：收进托盘→再唤回");

            // ---- 页面切换（E6~E9）------------------------------------
            check(6, shell->pages().size() == 4, "导航 4 页");
            check(7, shell->currentPage() == QStringLiteral("chat"), "默认页=对话");
            shell->setCurrentPage(QStringLiteral("todo"));
            check(8, shell->currentPage() == QStringLiteral("todo"), "切页生效");
            // 非法页名必须**被拒绝**而不是静默置成空串：静默接受会让
            // currentPage 变成不存在的值，QML 的 Loader 拿到空 source、
            // 内容区一片空白，而 status 里看着"有 page 字段"。
            shell->setCurrentPage(QStringLiteral("__no_such_page__"));
            check(9, shell->currentPage() == QStringLiteral("todo"),
                  "非法页名被拒绝（沿用原页）");

            // ---- 待办往返（E10~E14）----------------------------------
            const QString id = shell->addTodo(QStringLiteral("__selftest__"),
                                              QDateTime::currentDateTime().addSecs(3600));
            check(10, !id.isEmpty(), "新增待办返回 id");
            auto hasTodo = [shell](const QString &tid) {
                for (const QVariant &v : shell->todos())
                    if (v.toMap().value(QStringLiteral("id")).toString() == tid)
                        return true;
                return false;
            };
            check(11, hasTodo(id), "新增后出现在列表");
            check(12, shell->completeTodo(id), "完成待办");
            check(13, !hasTodo(id), "完成后从列表移除");
            // 删除是**另一条命令**，只验 complete 的话"删除按钮没接上"
            // 会一直漏着（两个按钮长得一样，用户分不出哪个坏了）。
            const QString id2 = shell->addTodo(QStringLiteral("__selftest_del__"),
                                               QDateTime::currentDateTime().addSecs(3600));
            check(14, !id2.isEmpty() && shell->removeTodo(id2) && !hasTodo(id2),
                  "删除待办从列表移除");

            // ---- 提醒与通知（E15~E17）--------------------------------
            // 提醒是**业务不是宠物**：到点了必须弹，不管宿主长什么样。
            // 这条链路是删宠物时最容易断的——没人订阅 bus 的 reminderPosted 时，
            // 待办照常存盘、命令照常回 ok，但气泡永远不弹（数据全对、界面全空）。
            //
            // ⚠ T-926 重写 E15。历史版本是：
            //       check(15, !shell->lastNotificationSuppressed(), "…")
            //   而 selftest **从不调用 notify()**，该标志初值就是 false，
            //   所以这条恒为真——它是常量断言，什么都没验。
            //   （外部 AI 读 AI_WORK_GUIDE 时发现的，补充清单第 4 条。）
            //   现在真正跑一遍开关两态，断言"关掉就抑制、打开就放行"**都成立**：
            //   只验一半的话，把 suppressed 硬编码成 false 也能过。
            bool e15Ok = false;
            if (DeskMate::SettingsStore *st = petApp.settings()) {
                const bool saved = st->taskNotification();
                // ① 关掉 → 必须被抑制
                st->setTaskNotification(false);
                shell->notify(QStringLiteral("selftest"), QStringLiteral("should be suppressed"));
                const bool offSuppressed = shell->lastNotificationSuppressed();
                // ② 打开 → 不得被抑制
                st->setTaskNotification(true);
                shell->notify(QStringLiteral("selftest"), QStringLiteral("should pass"));
                const bool onSuppressed = shell->lastNotificationSuppressed();
                // ③ 还原用户原值，自测不能改用户的设置
                st->setTaskNotification(saved);
                e15Ok = offSuppressed && !onSuppressed;
            }
            check(15, e15Ok, "任务通知开关：关掉被抑制、打开放行（两态都验）");
            // dismissReminder 必须能在"当前没有提醒"时安全调用。
            // QML 的气泡按钮直接连它，用户连点两下就会走到这个状态。
            shell->dismissReminder();
            check(16, !shell->reminderVisible(), "无提醒时收起是空操作");
            // statusJson 是命令通道与所有脚本的共同事实来源。
            // 这里断言它是**合法 JSON 且含 shell 段**——外壳没接上时
            // 会缺整段，而缺段在 JSON 里不报错，只是少了几个键。
            const QJsonObject st = shell->statusJson();
            check(17, st.contains(QStringLiteral("shell"))
                          && st.value(QStringLiteral("shell")).toObject()
                                 .value(QStringLiteral("trayTip")).toString()
                             == QStringLiteral("DeskMate"),
                  "statusJson 报告外壳状态");

            // ---- 提醒往返的真链路（E18~E20）--------------------------
            // 加一条**立即到点**的待办 → 调度器触发 → bus 发信号 →
            // 外壳记下 → reminderVisible 变 true → 完成后隐藏。
            // 这是唯一需要跨事件循环的断言：addTodo 里"已过期即立即到期"
            // 走的是直接调用，但仍要等一次事件循环把通知投递出去。
            const QString rid = shell->addTodo(
                QStringLiteral("__selftest_reminder__"),
                QDateTime::currentDateTime().addMSecs(-1000));
            check(18, !rid.isEmpty() && shell->reminderVisible(),
                  "到点待办弹出提醒");
            // 提醒里带的 id 必须是这一条：拿错 id 的话按「完成」
            // 会把**别的**待办标记完成，而气泡内容看着完全正常。
            check(19, shell->reminderId() == rid, "提醒指向正确的待办");
            // 完成后：气泡收起，且待办真的不在列表里（不是只收了气泡）。
            shell->completeReminder();
            check(20, !shell->reminderVisible() && !hasTodo(rid),
                  "完成后收起气泡且待办已完成");

            qInfo().noquote() << QStringLiteral("[DeskMate][selftest] 结果：%1 PASS / %2 FAIL")
                                     .arg(pass).arg(fail);
            app.exit(fail == 0 ? 0 : 1);
        });
    }

    const int rc = app.exec();
    delete shell;
    return rc;
}
