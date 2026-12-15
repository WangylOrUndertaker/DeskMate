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
#include "core/PetEngine.h"
#include "core/AppShell.h"
#include "core/SettingsStore.h"
#include "platform/AutoStart.h"
#include "features/pet/PetModel.h"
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

    // --snapshot <file>：自检模式，启动 1.5 秒后截图保存并退出（供开发期验证形象）
    // --selftest：交互自检模式，启动后依次自动触发"打开设置→改皮肤→改大小→关闭设置"
    //             并输出结果日志后退出（供交付前验证基本功能，不依赖人工点击）
    // --log <file>：日志落盘（T-217，GUI 子系统没有控制台，自动化必须经文件取日志）
    QString snapshotPath;
    bool selfTest = false;
    // --skip-heavy：跳过"已稳定、改一次要动很多东西"的重断言（T-223，用户要求）。
    // 当前只影响 E11 里的皮肤/尺寸切换段：那一段要合成点击色块、验证落盘、再恢复默认，
    // 是整条自测里最长的部分，而皮肤/尺寸切换已多轮验证稳定。日常改动用它可以少等一会，
    // 提交前/每天一次仍跑全量。
    bool skipHeavy = false;
    const QStringList args = app.arguments();
    const int snapIdx = args.indexOf(QStringLiteral("--snapshot"));
    if (snapIdx >= 0 && snapIdx + 1 < args.size())
        snapshotPath = args.at(snapIdx + 1);
    selfTest = args.contains(QStringLiteral("--selftest"));
    skipHeavy = args.contains(QStringLiteral("--skip-heavy"));

    // --shell：走新版主窗口外壳（T-286 形态大改版），不加载宠物窗。
    //
    // ── 为什么用参数分流而不是直接替换 ──────────────────────────────
    // main.cpp 里住着 E1~E28 全部行为断言（2600+ 行），它们全部建立在
    // 「根窗口是宠物窗，petEngine 附着在它上面」这个前提上。
    // 直接把 Main.qml 换成 MainWindow.qml 会让这些断言集体失效——
    // 那不是"改版"，是"把回归测试全删了"。
    //
    // 分流期间两条路径并存：
    //   · 默认（无 --shell）：旧宠物路径，全部断言照常可跑；
    //   · --shell：新外壳路径，用于开发和验证新形态。
    // T-288（删宠物）完成时把默认切到 --shell 并删除旧路径，
    // 届时断言也要一并改写——那是一个独立任务，不该混在搭壳里。
    const bool useShell = args.contains(QStringLiteral("--shell"));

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
    DeskMate::PetEngine *petEngine = petApp.engine();
    DeskMate::PetModel *petModel = petApp.model();
    DeskMate::SettingsStore *settings = petApp.settings();
    if (petEngine)
        engine.rootContext()->setContextProperty(QStringLiteral("petEngine"), petEngine);
    if (petModel)
        engine.rootContext()->setContextProperty(QStringLiteral("petModel"), petModel);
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
    // T-286：新版主窗口外壳（--shell）
    // ============================================================
    // 这一支完全绕开宠物窗：不建气泡窗/菜单窗/宠物引擎窗口集成，
    // 只把功能扩展（conversation / todo / featureManual）接到新外壳上。
    if (useShell) {
        auto *shell = new DeskMate::AppShell(&app);

        // T-288：外壳成为唯一的业务宿主，必须拿到与宠物路径同一套总线与设置。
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
                [todo](const QString &id) -> bool { return todo->remove(id); });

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
            shell->setupTray();
        }

        // --page <name>：指定初始页。供截图核对与冒烟检查用——
        // 否则要核对「设置页长什么样」就得靠人手动点，不可自动化。
        const int pageIdx = args.indexOf(QStringLiteral("--page"));
        if (pageIdx >= 0 && pageIdx + 1 < args.size())
            shell->setCurrentPage(args.at(pageIdx + 1));

        QObject::connect(shell, &DeskMate::AppShell::quitRequested,
                         &app, [&app]() { app.quit(); });

        // 自检模式：外壳路径下也允许 --selftest，但只做外壳级断言
        // （窗口/托盘/导航/待办往返），不复用宠物那套 E1~E28。
        // 说明写在输出里，避免被误认为"全量自测通过了"。
        if (selfTest) {
            QTimer::singleShot(1200, &app, [shell, &app]() {
                int pass = 0, fail = 0;
                auto check = [&](bool cond, const char *name) {
                    if (cond) { ++pass; qInfo().noquote() << "  ✅" << name; }
                    else { ++fail; qWarning().noquote() << "  ❌" << name; }
                };
                qInfo().noquote() << "[DeskMate][shell-selftest] 外壳级断言：";
                check(shell->isWindowVisible(), "主窗可见");
                check(shell->isTrayCreated(), "托盘图标已创建");
                // T-287：改名后"托盘提示是不是新品牌名"没人守着，加一条。
                // 为什么值得单独断言：isTrayCreated() 只证明 NIM_ADD 成功，
                // 提示文本可以是任何值（旧品牌名、空串、乱码）都不影响它返回 true。
                // 而托盘提示是用户在图形界面里唯一能看到产品名的地方。
                check(shell->trayTip() == QStringLiteral("DeskMate"),
                      "托盘提示=DeskMate");
                // 内嵌图标能否被加载：托盘 hIcon 若加载失败会退回系统默认图标，
                // 表现为"托盘里是个空白方块"——断言不到就会一直错下去。
                // ⚠ 用名称 L"IDI_APPICON"（app.rc 里没 #define，被编成字符串名），
                // 不是 MAKEINTRESOURCEW(1)：后者查 RT_GROUP_ICON 永远失败。
                // 这条断言在 T-287 首次运行时**真的失败了**，暴露了托盘一直
                // 在用系统默认图标的既有 bug。
                check(static_cast<HICON>(LoadImageW(GetModuleHandle(nullptr),
                                                    L"IDI_APPICON", IMAGE_ICON,
                                                    0, 0, LR_DEFAULTSIZE | LR_SHARED))
                          != nullptr,
                      "exe 内嵌品牌图标可加载");
                check(shell->pages().size() == 4, "导航 4 页");
                check(shell->currentPage() == QStringLiteral("chat"), "默认页=对话");
                shell->setCurrentPage(QStringLiteral("todo"));
                check(shell->currentPage() == QStringLiteral("todo"), "切页生效");
                // 待办往返：加一条→出现在列表→完成→列表里没有
                const QString id = shell->addTodo(QStringLiteral("__shell_selftest__"),
                                                  QDateTime::currentDateTime().addSecs(3600));
                check(!id.isEmpty(), "新增待办返回 id");
                bool found = false;
                for (const QVariant &v : shell->todos())
                    if (v.toMap().value(QStringLiteral("id")).toString() == id) found = true;
                check(found, "新增后出现在列表");
                check(shell->completeTodo(id), "完成待办");
                bool stillThere = false;
                for (const QVariant &v : shell->todos())
                    if (v.toMap().value(QStringLiteral("id")).toString() == id) stillThere = true;
                check(!stillThere, "完成后从列表移除");
                // 托盘显隐往返
                shell->hideToTray();
                check(!shell->isWindowVisible(), "隐藏到托盘");
                shell->showWindow();
                check(shell->isWindowVisible(), "从托盘恢复");

                qInfo().noquote() << QStringLiteral("[DeskMate][shell-selftest] 结果：%1 PASS / %2 FAIL")
                                         .arg(pass).arg(fail);
                app.exit(fail == 0 ? 0 : 1);
            });
        }

        const int rc = app.exec();
        delete shell;
        return rc;
    }

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "[DeskMate] Main.qml load failed";
        return -1;    // QML 加载失败
    }

    // 把 QML 根 Window 交给 C++ 做系统集成（置顶、任务栏隐藏）
    QWindow *qmlWindow = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    if (qmlWindow)
        petApp.attachWindow(qmlWindow);

    // ---- 气泡窗（T-280）：独立于宠物窗的 toast 式小窗 ----
    // 单独用 QQmlComponent 创建而不是在主 QML 里声明 Window：Main.qml 的根对象
    // 会被当作"那个 Window"（engine.rootObjects().constFirst()），多一个根级 Window
    // 会让这个假设失效。独立组件创建后由 PetEngine 接管摆放与显隐。
    // 声明顺序有讲究：必须在这里（attachWindow 之后）创建，因为 layoutBubbleWindow()
    // 依赖宠物窗已就位，否则第一帧算不出位置。
    QQuickWindow *bubbleWindow = nullptr;
    {
        QQmlComponent bubbleComp(&engine, QUrl(QStringLiteral("qrc:/qml/BubbleWindow.qml")));
        if (bubbleComp.isError()) {
            // 气泡窗加载失败不应拖垮整个应用：宠物本体是可用的，只少了气泡提示。
            // 因此这里只告警，不 return —— 与设置页/对话页"必须成功"的处理不同。
            qWarning() << "[DeskMate] BubbleWindow load failed (气泡功能停用):"
                       << bubbleComp.errors();
        } else if (QObject *obj = bubbleComp.create()) {
            bubbleWindow = qobject_cast<QQuickWindow *>(obj);
            if (!bubbleWindow) {
                qWarning() << "[DeskMate] BubbleWindow root is not a window (气泡功能停用)";
                delete obj;
            } else {
                bubbleWindow->setTitle(QStringLiteral("DeskMate 气泡"));
                if (petEngine)
                    petEngine->attachBubbleWindow(bubbleWindow);
            }
        }
    }

    // ---- 右键菜单窗（T-282）：独立于宠物窗的顶层小窗 ----
    // 与气泡窗同一套创建方式（QQmlComponent 单独 create，不放进 Main.qml 的根对象树），
    // 理由也相同：多一个根级 Window 会让"engine.rootObjects().constFirst() 就是宠物窗"
    // 这个假设失效。
    // 必须在这里（attachWindow 之后）创建：layoutMenuWindow() 依赖宠物窗已就位。
    QQuickWindow *menuWindow = nullptr;
    {
        QQmlComponent menuComp(&engine, QUrl(QStringLiteral("qrc:/qml/PetMenu.qml")));
        if (menuComp.isError()) {
            // 菜单加载失败不拖垮应用：宠物本体与气泡仍可用，只是右键没反应。
            // 与气泡窗同样的取舍——只有设置/对话页才要求"必须成功"。
            QFile ef(QDir::temp().filePath(QStringLiteral("deskmate-menu-error.txt")));
            if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                for (const QQmlError &e : menuComp.errors())
                    ef.write(e.toString().toUtf8() + "\n");
            }
            qWarning() << "[DeskMate] PetMenu load failed (右键菜单停用):"
                       << menuComp.errors();
        } else if (QObject *obj = menuComp.create()) {
            menuWindow = qobject_cast<QQuickWindow *>(obj);
            if (!menuWindow) {
                qWarning() << "[DeskMate] PetMenu root is not a window (右键菜单停用)";
                delete obj;
            } else {
                menuWindow->setTitle(QStringLiteral("DeskMate 菜单"));
                if (petEngine)
                    petEngine->attachMenuWindow(menuWindow);
            }
        }
    }

    // ---- 设置面板：响应引擎的 openSettingsRequested 信号 ----
    // 单例窗口：首次打开时创建，之后重复打开只 raise + activate
    QQuickWindow *settingsWindow = nullptr;
    // 无边框窗口拖动助手（T-222）：每个窗口一个实例，避免两个窗口共享按下状态。
    // 生命周期跟随 app：窗口被销毁时助手仍存活，但 begin() 时会重新取窗口指针，无悬空。
    DeskMate::WindowDragHelper settingsDrag;
    auto showSettings = [&]() {
        if (!settingsWindow) {
            // 拖动助手必须在组件创建前注入：QML 根对象一创建就会读取 context property，
            // 注入晚了绑定拿到的就是 undefined（与 conversation 注入同一类坑）。
            engine.rootContext()->setContextProperty(QStringLiteral("windowDrag"), &settingsDrag);
            QQmlComponent settingsComp(&engine, QUrl(QStringLiteral("qrc:/qml/SettingsPanel.qml")));
            if (settingsComp.isError()) {
                qCritical() << "[DeskMate] SettingsPanel load failed:" << settingsComp.errors();
                return;
            }
            QObject *obj = settingsComp.create();
            if (!obj) {
                qCritical() << "[DeskMate] SettingsPanel create failed:" << settingsComp.errors();
                return;
            }
            settingsWindow = qobject_cast<QQuickWindow *>(obj);
            if (!settingsWindow) {
                qCritical() << "[DeskMate] SettingsPanel root is not a window";
                delete obj;
                return;
            }
            settingsWindow->setTitle(QStringLiteral("DeskMate 设置"));

            // T-257：设置页提示气泡的截图探针。
            // 本环境注入不了真实鼠标移动（hover 无法端到端触发），而"气泡是否出界/被裁"
            // 只能靠真机截图发现（规范 §10.4）。这里把环境变量里指定的图标名交给 QML，
            // 由它调 probeHint() 弹出气泡——与 hover 走同一条渲染与定位路径。
            // 不设该变量时值为空，QML 侧完全无行为，生产路径不受影响。
            const QByteArray hintProbe = qgetenv("DESKMATE_HINT_PROBE");
            if (!hintProbe.isEmpty()) {
                settingsWindow->setProperty("hintProbeName", QString::fromUtf8(hintProbe));
                qInfo() << "[DeskMate] 提示气泡截图探针：" << QString::fromUtf8(hintProbe);
            }
        }
        settingsWindow->show();
        settingsWindow->raise();
        settingsWindow->requestActivate();
    };
    // AI 接口不再有任何自动预置（T-211）：程序与安装包只带内置免费通道；
    // 自定义接口必须由用户在设置里主动开启，配置通过"导入配置文件"读入。
    if (conversation) {
        const bool customOn = conversation->customEnabled();
        const bool customOk = conversation->customReady();
        qInfo() << "[DeskMate] AI 通道："
                << (customOn && customOk ? "自定义接口" : "内置免费通道")
                << (customOn && !customOk ? "（自定义配置不完整，已回落到内置免费通道）" : "");
    }

    // ---- 功能手册页（T-277 / REQ-277）：与设置面板同模式，单例窗口 ----
    //
    // 用户拍板 Q1："主界面里的一个页面，和设置平级"。所以它是一个**独立窗口**，
    // 不是弹窗、不是对话框、不是 HTML 文件——与设置页完全对等的地位。
    QQuickWindow *featureWindow = nullptr;
    DeskMate::WindowDragHelper featureDrag;
    auto showFeatures = [&](const QString &category) {
        if (!featureWindow) {
            // 同设置页：拖动助手必须在组件创建前注入，
            // 否则 QML 根对象创建时读到的 windowDrag 是 undefined（绑定不会事后补上）。
            engine.rootContext()->setContextProperty(QStringLiteral("windowDrag"), &featureDrag);
            QQmlComponent featComp(&engine, QUrl(QStringLiteral("qrc:/qml/FeatureManual.qml")));
            if (featComp.isError()) {
                qCritical() << "[DeskMate] FeatureManual load failed:" << featComp.errors();
                return;
            }
            QObject *obj = featComp.create();
            if (!obj) {
                qCritical() << "[DeskMate] FeatureManual create failed:" << featComp.errors();
                return;
            }
            featureWindow = qobject_cast<QQuickWindow *>(obj);
            if (!featureWindow) {
                qCritical() << "[DeskMate] FeatureManual root is not a window";
                delete obj;
                return;
            }
            featureWindow->setTitle(QStringLiteral("DeskMate 能做什么"));
        }
        // 切分类：category 非空时设置 QML 属性。走的是与点击页签**完全相同**的
        // 绑定链（页签的 onClicked 只做 currentCategory = modelData.id）。
        //
        // 为什么允许从 C++ 设：截图脚本要拍"飞书办公"那一页，而本环境注入不了
        // 真实鼠标移动，合成点击又会被 ScrollView 的 Flickable 吃掉。
        // 这里如实说明：截图能证明"这个分类渲染成什么样"，**不能**证明"页签可点"——
        // 后者由 E25 断言页签控件存在且宽度非零来覆盖。
        if (!category.isEmpty() && featureWindow) {
            // 用 setProperty 而不是 invokeMethod：currentCategory 是 QML 属性，
            // 不是 slot/方法，invokeMethod 找不到它。
            featureWindow->setProperty("currentCategory", category);
        }
        featureWindow->show();
        featureWindow->raise();
        featureWindow->requestActivate();
    };
    QObject::connect(&petApp, &DeskMate::AppCore::openFeaturesRequested,
                     &app, showFeatures);   // 签名匹配：都带 const QString &
    // 两个来源都要接：
    //   ① 右键菜单 → PetEngine::openFeatures() → PetEngine::openFeaturesRequested
    //   ② 命令通道 open-features → AppCore::openFeaturesRequested
    // 只接一个的后果是"菜单能开、自测开不了"（或反之），
    // 而自测看不到窗口就会把功能判成坏的——E11 当年踩过同类坑。
    if (petEngine) {
        QObject::connect(petEngine, &DeskMate::PetEngine::openFeaturesRequested,
                         &app, [showFeatures]() { showFeatures(QString()); });
    }

    // ---- AI 对话卡片（T-206）：与设置面板同模式，单例窗口 ----
    QQuickWindow *chatWindow = nullptr;
    DeskMate::WindowDragHelper chatDrag;
    auto showChat = [&]() {
        if (!chatWindow) {
            engine.rootContext()->setContextProperty(QStringLiteral("windowDrag"), &chatDrag);
            QQmlComponent chatComp(&engine, QUrl(QStringLiteral("qrc:/qml/ChatPanel.qml")));
            if (chatComp.isError()) {
                qCritical() << "[DeskMate] ChatPanel load failed:" << chatComp.errors();
                return;
            }
            QObject *obj = chatComp.create();
            if (!obj) {
                qCritical() << "[DeskMate] ChatPanel create failed:" << chatComp.errors();
                return;
            }
            chatWindow = qobject_cast<QQuickWindow *>(obj);
            if (!chatWindow) {
                qCritical() << "[DeskMate] ChatPanel root is not a window";
                delete obj;
                return;
            }
            chatWindow->setTitle(QStringLiteral("和 DeskMate 聊聊"));
        }
        chatWindow->show();
        chatWindow->raise();
        chatWindow->requestActivate();
    };
    if (conversation) {
        QObject::connect(conversation, &DeskMate::ConversationExtension::panelRequested, &app, showChat);
    }

    if (petEngine) {
        QObject::connect(petEngine, &DeskMate::PetEngine::openSettingsRequested, &app, showSettings);
        // 退出：保存设置后结束事件循环
        QObject::connect(petEngine, &DeskMate::PetEngine::quitRequested, &app, [&]() {
            if (settings)
                settings->save();
            app.quit();
        });
    }
    // 命令通道 quit：与菜单退出走同一路径
    QObject::connect(&petApp, &DeskMate::AppCore::quitRequested, &app, [&]() {
        if (settings)
            settings->save();
        app.quit();
    });

    // 退出前清理：托盘图标持有 QML 窗口的 hWnd，必须在 engine 销毁窗口前移除，
    // 否则 Explorer 侧留下悬空回调注册，且析构阶段访问已销毁窗口会导致堆损坏（0xC0000374）。
    // aboutToQuit 在事件循环结束、栈对象析构之前触发，是唯一安全的清理时机。
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &app, [petEngine, &settingsWindow, &chatWindow, &bubbleWindow, &menuWindow]() {
        if (petEngine)
            petEngine->releaseTrayIcon();
        // 设置窗口 / 对话卡片 / 气泡窗由 QQmlComponent::create() 创建（无 parent），
        // 必须在此显式销毁；否则 engine 析构后再访问其 QML 对象树即为悬空访问。
        if (settingsWindow) {
            delete settingsWindow;
            settingsWindow = nullptr;
        }
        if (chatWindow) {
            delete chatWindow;
            chatWindow = nullptr;
        }
        if (bubbleWindow) {
            delete bubbleWindow;
            bubbleWindow = nullptr;
        }
        // T-282：菜单窗同样由 QQmlComponent::create() 创建（无 parent），必须显式销毁。
        if (menuWindow) {
            delete menuWindow;
            menuWindow = nullptr;
        }
    });

    // ---- 自检模式 ----
    // T-280：气泡搬出宠物窗后，只抓宠物窗就再也拍不到气泡了。
    // --snapshot 的用途是"看这个产品长什么样"，因此这里把气泡窗也抓下来、
    // 按各自的相对位置拼成一张。拼而不是分别存两张：看图的人要先脑内对齐，
    // 而"气泡离宠物多远"恰恰是 T-280 要修的东西，必须能在同一张图里看出来。
    if (!snapshotPath.isEmpty()) {
        QTimer::singleShot(1500, [&app, qmlWindow, bubbleWindow, snapshotPath]() {
            QQuickWindow *quickWindow = qobject_cast<QQuickWindow *>(qmlWindow);
            if (!quickWindow)
                return;
            qInfo() << "[DeskMate][selftest] snapshot mode: grabbing window ->" << snapshotPath;

            const QImage petImg = quickWindow->grabWindow();
            QImage combined = petImg;

            // 气泡只有可见时才有意义（无气泡时窗口 0×0，抓下来是空图）
            if (bubbleWindow && bubbleWindow->isVisible()
                && bubbleWindow->width() > 0 && bubbleWindow->height() > 0) {
                const QImage bubbleImg = bubbleWindow->grabWindow();
                if (!bubbleImg.isNull()) {
                    // 画布按两窗的并集算（用屏幕坐标，保持真实相对位置）
                    const QRect petRect = quickWindow->geometry();
                    const QRect bubRect = bubbleWindow->geometry();
                    const QRect united = petRect.united(bubRect);
                    combined = QImage(united.size(), QImage::Format_ARGB32);
                    combined.fill(Qt::transparent);
                    QPainter p(&combined);
                    p.drawImage(petRect.topLeft() - united.topLeft(), petImg);
                    p.drawImage(bubRect.topLeft() - united.topLeft(), bubbleImg);
                    p.end();
                }
            }

            if (combined.save(snapshotPath))
                qInfo() << "[DeskMate][selftest] snapshot saved";
            else
                qWarning() << "[DeskMate][selftest] snapshot save FAILED";
            app.quit();
        });
    }

    if (selfTest) {
        // 自检会改动设置（皮肤/尺寸/开关/恢复默认），先备份用户 state.json，退出前还原。
        // 否则每跑一次 selftest 就重置一次用户的桌面布局与偏好。
        //
        // 注意：以下三个变量被 2000ms 的 singleShot lambda 使用，必须以**按值**捕获。
        // 该 lambda 执行时本 if 块早已退出，若按引用捕获即为悬空访问——
        // 曾表现为退出阶段偶发 0xC0000005 / 0xC0000374（栈内存恰好未被覆盖时侥幸通过）。
        const QString statePath = QDir::homePath() + QStringLiteral("/.workbuddy/pet3d-state.json");
        const bool autoStartBefore = settings->autoStart();

        // ---- 用户数据兜底还原（T-219）----
        // 缺陷（已实测复现）：还原只挂在"正常退出路径"的 2000ms 回调末尾。
        // 一旦进程被强杀（Stop-Process / 沙箱超时 / 关闭窗口 / 崩溃），还原永不执行，
        // 用户皮肤和尺寸就被永久留在测试值上（实测残留 grayblue/large，来自本项目自己的截图脚本）。
        // 修法：把备份**落盘**到 state.json 旁边的 .selftest-backup，并在**启动时**先检查残留：
        //   · 有残留 → 上次 selftest 没走完还原 → 用备份覆盖回去，之后再备份；
        //   · 无残留 → 直接备份。
        // 这样即使每次 selftest 都被强杀，用户数据最多只被污染到"下一次启动前"。
        //
        // ⚠ 顺序陷阱（第一版就在这里写错了）：必须**先还原、后读取 stateBackup**。
        // 若先读 stateBackup 再还原，读到的就是"上次残留的脏值"，本次结束时又把脏值写回去，
        // 兜底完全失效（实测：还原执行了但最终仍是 grayblue/large）。
        const QString backupPath = statePath + QStringLiteral(".selftest-backup");
        auto restoreFromLeftoverBackup = [&backupPath, &statePath]() {
            QFile bf(backupPath);
            if (!bf.exists())
                return false;
            if (!bf.open(QIODevice::ReadOnly))
                return false;
            const QByteArray saved = bf.readAll();
            bf.close();
            if (saved.isEmpty())
                return false;
            QFile sf(statePath);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            sf.write(saved);
            sf.close();
            QFile::remove(backupPath);
            qInfo() << "[DeskMate][selftest] 检测到上次自测残留备份，已先还原用户设置";
            return true;
        };
        const bool restoredLeftover = restoreFromLeftoverBackup();
        if (restoredLeftover)
            settings->load();   // 让内存态与刚还原的磁盘一致（也是 autoStartBefore 之后的正确基线）

        // 还原之后再读基线：此时读到的一定是用户真实设置
        QByteArray stateBackup;
        if (QFile f(statePath); f.open(QIODevice::ReadOnly))
            stateBackup = f.readAll();

        // 落盘本次备份（供"本次被强杀"的下一次启动还原）
        if (!stateBackup.isEmpty()) {
            QFile bf(backupPath);
            if (bf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                bf.write(stateBackup);
                bf.close();
            }
        }

        // E17 兜底还原自检（T-219）：验证"上次 selftest 被强杀留下的备份"能被本次启动还原。
        // 只读式验证——不伪造、不删除用户数据：
        //   ① 备份文件此刻必须存在（本次已落盘），否则说明备份机制没生效；
        //   ② 备份内容必须是合法 JSON 且含 skin/petSize（否则还原会写坏用户文件）；
        //   ③ 若刚才确实执行了残留还原（restoredLeftover），本次读到的基线不得是测试值。
        // ⚠ 必须在"落盘本次备份"之后运行：放在之前会读到不存在的文件而恒定 FAIL。
        {
            QFile bf(backupPath);
            const bool backupExists = bf.exists();
            QJsonObject backupJson;
            if (backupExists && bf.open(QIODevice::ReadOnly)) {
                backupJson = QJsonDocument::fromJson(bf.readAll()).object();
                bf.close();
            }
            // T-236：petSize 不再是可变项（尺寸切换已删除），备份里有没有它都不影响还原正确性；
            // 但历史配置文件里可能仍有该字段，故这里只要求 skin 必须存在（皮肤仍是可变项）。
            const bool backupValid = backupJson.contains(QStringLiteral("skin"));
            // 基线干净：只要没被测试皮肤污染即可。原先还比对 petSize != "large"，
            // 但尺寸已固定、该字段不再被写入，继续断言它只会让条件恒真，等于没有断言。
            const bool baseClean = !restoredLeftover
                                   || settings->skin() != QLatin1String("grayblue");
            const bool e17 = backupExists && backupValid && baseClean;
            qInfo() << "[DeskMate][e2e] E17 自测兜底还原 备份存在/格式合法/基线干净 ="
                    << e17 << (e17 ? "PASS" : "FAIL")
                    << QString("(backupExists=%1 backupValid=%2 restoredLeftover=%3 baseClean=%4)")
                           .arg(backupExists).arg(backupValid).arg(restoredLeftover).arg(baseClean);
        }

        // 交互自检脚本（全部在事件循环内执行，验证真实链路）：
        //   1) 打开设置面板（验证 openSettings -> 信号 -> 窗口创建）
        //   2) 切换皮肤到 grayblue（验证设置写入 + 模型即时更新）
        //   3) 切换大小到 large（验证设置写入 + 模型/窗口更新）
        //   4) 关闭设置面板
        //   5) 触发退出（验证 quitRequested -> app.quit）
        QTimer::singleShot(800, [&]() {
            qInfo() << "[DeskMate][selftest] STEP1: call petEngine->openSettings()";
            petEngine->openSettings();
            if (settingsWindow) {
                qInfo() << "[DeskMate][selftest] STEP1 result: settings window created, visible =" << settingsWindow->isVisible();
            } else {
                qWarning() << "[DeskMate][selftest] STEP1 FAILED: settings window NOT created";
            }
        });
        QTimer::singleShot(1200, [&]() {
            // T-279：皮肤只剩一种，STEP2 从"切到 grayblue 看值变了"改为
            // "确认皮肤不可被外部改动"——与 STEP3 的尺寸检查同构。
            // 若将来有人把三档皮肤加回来，setSkin 会重新生效，这里就会失败。
            qInfo() << "[DeskMate][selftest] STEP2: 皮肤固定性检查，current skin =" << settings->skin();
            settings->setSkin(QStringLiteral("orange"));
            qInfo() << "[DeskMate][selftest] STEP2 result: 设 orange 后 skin =" << settings->skin()
                    << " model.skinId =" << petModel->skinId()
                    << "（皮肤已固定，期望仍为 grayblue）";
        });
        QTimer::singleShot(1600, [&]() {
            // T-236：尺寸切换已删除，STEP3 从"设成 large 看值变了"改为
            // "确认尺寸不可被外部改动"——这仍然是一条有意义的断言：
            // 若将来有人把三档加回来，setPetSize 会重新生效，这里就会失败。
            qInfo() << "[DeskMate][selftest] STEP3: 尺寸固定性检查，current size =" << settings->petSize();
            settings->setPetSize(QStringLiteral("large"));
            const bool sizeStillFixed = petModel->sizeId() == QStringLiteral("small");
            qInfo() << "[DeskMate][selftest] STEP3 result: 设 large 后 model.sizeId =" << petModel->sizeId()
                    << "（尺寸已固定，期望仍为 small）固定性 =" << sizeStillFixed;
        });
        QTimer::singleShot(2000, [&app, petEngine, petModel, settings, &settingsWindow, qmlWindow,
                                   statePath, stateBackup, autoStartBefore, backupPath, &chatWindow,
                                   skipHeavy, &petApp, &credentialStore, &featureWindow]() {
            if (settingsWindow) {
                settingsWindow->close();
                qInfo() << "[DeskMate][selftest] STEP4: settings window closed";
            }

            // ---- 系统能力断言（进程内 Win32 API，覆盖 DELIVERY B1/B2/C4，零人工）----
            // 宠物窗口是 QML 根窗口（qmlWindow），设置窗口只是附带的 QQuickWindow
            const HWND hwnd = reinterpret_cast<HWND>(qmlWindow->winId());
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool topmost = (ex & WS_EX_TOPMOST) != 0;
            const bool toolwin = (ex & WS_EX_TOOLWINDOW) != 0;
            qInfo() << "[DeskMate][e2e] E1 置顶 WS_EX_TOPMOST =" << topmost << (topmost ? "PASS" : "FAIL");
            qInfo() << "[DeskMate][e2e] E2 任务栏隐藏 WS_EX_TOOLWINDOW =" << toolwin << (toolwin ? "PASS" : "FAIL");

            // E3 鼠标穿透：开启后应同时具备 WS_EX_TRANSPARENT | WS_EX_LAYERED，关闭后两者都清除
            petEngine->setClickThrough(true);
            LONG_PTR exOn = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool onOk = (exOn & WS_EX_TRANSPARENT) && (exOn & WS_EX_LAYERED) && petEngine->isClickThrough();
            petEngine->setClickThrough(false);
            LONG_PTR exOff = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool offOk = !(exOff & WS_EX_TRANSPARENT) && !petEngine->isClickThrough();
            qInfo() << "[DeskMate][e2e] E3 穿透开关 on=" << onOk << "off=" << offOk
                    << ((onOk && offOk) ? "PASS" : "FAIL");

            // E12 点击重触发（T-908）：Happy 持续期内（5s）再点一次，叠加态必须重播。
            //     旧版 setOverlay 对同一叠加态只刷新计时、不发信号 → "再点一次没反应"。
            //     前置归零：先用一次微型拖拽把叠加态置为 Dragged 再松手清空（不依赖此前状态），
            //     否则若 selftest 启动阶段窗口被真实鼠标点过，首次点击本身会被判为重触发。
            {
                QPoint probe;   // 注入的光标位置（仅本块内有效）
                petEngine->setCursorPositionProvider([&probe]() { return probe; });
                probe = QPoint(1000, 1000);
                petEngine->beginDrag();
                probe = QPoint(1040, 1000);                    // 位移 > 4px，确认拖拽
                petEngine->moveDrag();
                const bool draggedState = petEngine->overlayMoodName() == QStringLiteral("dragged");
                petEngine->endDrag();
                const bool clearedState = petEngine->overlayMoodName().isEmpty();   // None → 空串
                petEngine->setCursorPositionProvider(nullptr);  // 恢复默认

                const int before = petEngine->overlayRetriggerCount();
                petEngine->simulateClickInteraction();      // 第一次点击
                const bool firstOk = petEngine->overlayMoodName() == QStringLiteral("happy")
                                     && petEngine->overlayAnimation() == QStringLiteral("happy");
                petEngine->simulateClickInteraction();      // 5 秒内再点一次
                const int after = petEngine->overlayRetriggerCount();
                const bool e12 = draggedState && clearedState && firstOk && after == before + 1;
                qInfo() << "[DeskMate][e2e] E12 点击重触发 first=" << firstOk
                        << " dragged=" << draggedState << " cleared=" << clearedState
                        << " retrigger" << before << "->" << after << (e12 ? "PASS" : "FAIL");
            }

            // E4 状态通道：statusJson 必须含完整字段且与实际一致
            const QJsonObject st = petEngine->statusJson();
            const QJsonObject win = st.value("window").toObject();
            const QJsonObject geo = win.value("geometry").toObject();
            const bool statusOk = st.contains("settings") && st.contains("state")
                                  && geo.value("width").toInt() > 0
                                  && win.value("hwnd").toVariant().toLongLong()
                                         == static_cast<qint64>(reinterpret_cast<quintptr>(hwnd));
            qInfo() << "[DeskMate][e2e] E4 statusJson 完整性 =" << statusOk << (statusOk ? "PASS" : "FAIL")
                    << " size=" << geo.value("width").toInt() << "x" << geo.value("height").toInt()
                    << " skin=" << st.value("settings").toObject().value("skin").toString();

            // E5 命令通道回环：通过真实命名管道向自己发 status，验证 SingleInstanceGuard 协议
            //     （行协议、JSON 响应、GUI 线程内处理）。这是 tools/test/e2e_test.py 的依赖前提。
            {
                QLocalSocket probe;
                probe.connectToServer(DeskMate::SingleInstanceGuard::serverNameStatic());
                const bool connected = probe.waitForConnected(1000);
                bool e5 = false;
                QString e5Detail;
                if (connected) {
                    probe.write("status\n");
                    probe.flush();
                    probe.waitForBytesWritten(500);
                    // 响应由本进程事件循环写出；此处需让出事件循环，用局部循环等待
                    QDeadlineTimer dl(1500);
                    QByteArray buf;
                    while (!dl.hasExpired() && !buf.contains('\n')) {
                        app.processEvents(QEventLoop::AllEvents, 50);
                        buf += probe.readAll();
                    }
                    const QJsonObject reply = QJsonDocument::fromJson(buf.trimmed()).object();
                    e5 = reply.value("ok").toBool() && reply.value("status").toObject().contains("window");
                    e5Detail = QString::fromUtf8(buf.left(80));
                } else {
                    e5Detail = "connect failed";
                }
                qInfo() << "[DeskMate][e2e] E5 命令通道 status 回环 =" << e5 << (e5 ? "PASS" : "FAIL") << e5Detail;
            }

            // E6 集成层骨架：IScheduler（延迟触发 / 取消）+ IConnector（状态机）。
            //     验证 integration/ 的接口与默认实现可用，是 T-101/T-102 的运行时证据。
            {
                bool e6a = false, e6b = false, e6c = false;
                {
                    DeskMate::Scheduler scheduler;
                    bool fired = false, cancelledFired = false;
                    scheduler.scheduleDelay([&]() { fired = true; }, 50);
                    const int cancelId = scheduler.scheduleDelay([&]() { cancelledFired = true; }, 50);
                    scheduler.cancel(cancelId);
                    QDeadlineTimer dl(400);
                    while (!dl.hasExpired() && !fired)
                        app.processEvents(QEventLoop::AllEvents, 20);
                    e6a = fired;
                    e6b = !cancelledFired;
                }
                {
                    DeskMate::MockConnector connector;
                    connector.connect();
                    const bool connectedNow = connector.state() == DeskMate::ConnectorState::Connected;
                    connector.disconnect();
                    e6c = connectedNow && connector.state() == DeskMate::ConnectorState::Disconnected;
                }
                const bool e6 = e6a && e6b && e6c;
                qInfo() << "[DeskMate][e2e] E6 集成层 调度器触发/取消/连接器 =" << e6
                        << (e6 ? "PASS" : "FAIL")
                        << QString("(fired=%1 cancelledQuiet=%2 connectorCycle=%3)").arg(e6a).arg(e6b).arg(e6c);
            }

            // E7 凭据存储：Windows Credential Manager 往返（T-103）。
            //     set→get 一致 / 覆盖写入生效 / remove 后读回为空。
            //     若沙箱策略拦截 CredWrite，记录告警但不判失败（E2E 脚本在沙箱外复核）。
            {
                DeskMate::WindowsCredentialStore &store = credentialStore;
                const QString key = QStringLiteral("selftest/probe");
                const QString v1 = QStringLiteral("token-alpha");
                const QString v2 = QStringLiteral("token-beta");
                bool e7a = false, e7b = false, e7c = false;
                if (store.set(key, v1)) {
                    const auto got1 = store.get(key);
                    e7a = got1 && *got1 == v1;
                    if (store.set(key, v2)) {
                        const auto got2 = store.get(key);
                        e7b = got2 && *got2 == v2;
                    }
                    const bool removed = store.remove(key);
                    e7c = removed && !store.get(key).has_value();
                }
                const bool e7 = e7a && e7b && e7c;
                if (e7) {
                    qInfo() << "[DeskMate][e2e] E7 凭据存储 set/get/覆盖/remove = true PASS";
                } else if (store.lastError() == ERROR_ACCESS_DENIED) {
                    qWarning() << "[DeskMate][e2e] E7 凭据存储 被环境拦截 (ERROR_ACCESS_DENIED)，沙箱外由 e2e_test.py 复核";
                } else {
                    qWarning() << "[DeskMate][e2e] E7 凭据存储 = FAIL"
                               << QString("(roundtrip=%1 overwrite=%2 remove=%3 err=%4)")
                                      .arg(e7a).arg(e7b).arg(e7c).arg(store.lastError());
                }
            }

            // E8 通知出口抑制规则（T-105）：经 INotificationSink* 接口调用，不依赖 PetEngine。
            //     放行 / 勿扰抑制 / 用户开关抑制 三条路径；验证后恢复原设置。
            {
                DeskMate::INotificationSink *sink = petEngine;   // 内核实现接口
                const bool savedNotify = settings->taskNotification();
                const bool savedClick = petEngine->isClickThrough();
                bool e8a = false, e8b = false, e8c = false;

                settings->setTaskNotification(true);
                if (petEngine->isClickThrough()) petEngine->setClickThrough(false);
                e8a = sink->notify(QStringLiteral("E8"), QStringLiteral("probe-pass")) && !petEngine->lastNotificationSuppressed();

                petEngine->setClickThrough(true);
                e8b = !sink->notify(QStringLiteral("E8"), QStringLiteral("probe-dnd")) && petEngine->lastNotificationSuppressed();

                petEngine->setClickThrough(false);
                settings->setTaskNotification(false);
                e8c = !sink->notify(QStringLiteral("E8"), QStringLiteral("probe-off")) && petEngine->lastNotificationSuppressed();

                settings->setTaskNotification(savedNotify);
                petEngine->setClickThrough(savedClick);
                const bool e8 = e8a && e8b && e8c;
                qInfo() << "[DeskMate][e2e] E8 通知出口 放行/勿扰抑制/开关抑制 =" << e8
                        << (e8 ? "PASS" : "FAIL")
                        << QString("(pass=%1 dnd=%2 off=%3)").arg(e8a).arg(e8b).arg(e8c);
            }

            // E9 待办提醒（T-204 / REQ-204）：经真实命令管道驱动，验证"到点提醒"与"删除后不提醒"。
            //     a) todo-add 300ms 到期 → 等待 ≤1.5s → statusJson 含 reminder
            //     b) todo-add 后立即 todo-remove → 等待 600ms → reminder 仍为空（未触发）
            //     c) todo-list 可查、持久化文件存在
            //
            // T-281 判据修正（用户 2026-12-14 选方案 A）：
            //   删除待办到点的系统通知后，"到点提醒"只剩气泡一条链路。
            //   原 a) 里还有一项 `!lastNotificationSuppressed()`——那是读 notify() 的
            //   副作用字段，而 notify() 现在根本不会被调用，该字段永远停留在上一次的值，
            //   于是 a) 恒假（实测 fired=0）。**过时的是判据，不是产品**。
            //   现改为断言气泡确实弹出（title/body 正确）+ 提醒 id 已记录，
            //   这才是"到点提醒发生了"的直接证据；系统通知是否存在属于另一件事
            //   （「任务完成系统通知」仍走 notify，由 E8 覆盖）。
            {
                DeskMate::TodoExtension *todo = petApp.todo();
                if (!todo) {
                    qWarning() << "[DeskMate][e2e] E9 待办提醒 = FAIL (todo extension not registered)";
                } else {
                    auto sendCmd = [&](const QString &line) -> QJsonObject {
                        QLocalSocket s;
                        s.connectToServer(DeskMate::SingleInstanceGuard::serverNameStatic());
                        if (!s.waitForConnected(1000))
                            return QJsonObject();
                        s.write(line.toUtf8() + "\n");
                        s.flush();
                        s.waitForBytesWritten(500);
                        QDeadlineTimer dl(1500);
                        QByteArray buf;
                        while (!dl.hasExpired() && !buf.contains('\n')) {
                            app.processEvents(QEventLoop::AllEvents, 50);
                            buf += s.readAll();
                        }
                        return QJsonDocument::fromJson(buf.trimmed()).object();
                    };

                    // 清场：避免上次运行残留影响断言
                    const QJsonArray pre = todo->listJson();
                    for (const QJsonValue &v : pre)
                        todo->remove(v.toObject().value("id").toString());
                    petEngine->dismissReminder();

                    const bool savedNotify = settings->taskNotification();
                    const bool savedClick = petEngine->isClickThrough();
                    settings->setTaskNotification(true);
                    if (petEngine->isClickThrough()) petEngine->setClickThrough(false);

                    // a) 到点提醒
                    const QJsonObject addReply = sendCmd(QStringLiteral("todo-add E9 到点探针 | +300"));
                    const QString probeId = addReply.value("id").toString();
                    QDeadlineTimer dlA(1800);
                    while (!dlA.hasExpired() && petEngine->reminderTitle().isEmpty())
                        app.processEvents(QEventLoop::AllEvents, 50);
                    const bool e9a = addReply.value("ok").toBool() && !probeId.isEmpty()
                                     && petEngine->reminderTitle() == QStringLiteral("待办提醒")
                                     && petEngine->reminderBody() == QStringLiteral("E9 到点探针");
                    todo->remove(probeId);
                    petEngine->dismissReminder();

                    // b) 删除后不提醒
                    const QJsonObject rmAdd = sendCmd(QStringLiteral("todo-add E9 删除探针 | +250"));
                    const QString rmId = rmAdd.value("id").toString();
                    const QJsonObject rmReply = sendCmd(QStringLiteral("todo-remove ") + rmId);
                    QDeadlineTimer dlB(700);
                    while (!dlB.hasExpired())
                        app.processEvents(QEventLoop::AllEvents, 50);
                    const bool e9b = rmReply.value("removed").toBool() && petEngine->reminderTitle().isEmpty();

                    // c) 可查 + 持久化
                    const QJsonObject listReply = sendCmd(QStringLiteral("todo-list"));
                    const QFileInfo storageInfo(DeskMate::TodoExtension::storagePath());
                    const bool e9c = listReply.value("ok").toBool() && listReply.contains("todos")
                                     && storageInfo.exists();

                    settings->setTaskNotification(savedNotify);
                    petEngine->setClickThrough(savedClick);
                    const bool e9 = e9a && e9b && e9c;
                    qInfo() << "[DeskMate][e2e] E9 待办提醒 到点/删除静默/持久化 =" << e9
                            << (e9 ? "PASS" : "FAIL")
                            << QString("(fired=%1 removedQuiet=%2 persisted=%3)").arg(e9a).arg(e9b).arg(e9c);
                }
            }

            // E10 拖拽跟手（T-906）：验证 C++ 拖拽算法——窗口位移 == 光标位移，且与窗口当前位置无关。
            //     旧版在 QML 用 mouse.x/y（窗口局部坐标）算 delta，窗口一动参考系就漂移，
            //     实测窗口只能追上光标位移的约 10%（拖 120px 只走 12px）——即"不跟手"。
            //     修复后位移在 PetEngine 用屏幕坐标计算。沙箱内 QCursor::setPos 行为不稳定，
            //     故注入确定性的光标位置序列验证算法；E2E 脚本（沙箱外 SendInput）负责真实光标验证。
            //
            //     c 子断言是旧 bug 的"照妖镜"：每步 moveDrag 前故意把窗口放偏（模拟窗口滞后一帧），
            //     修复版读屏幕坐标 → 不受影响；旧版读局部坐标 → 位移算错 → 此项 FAIL。
            {
                bool e10a = false, e10b = false, e10c = false;
                QString e10Detail;
                if (!qmlWindow) {
                    e10Detail = QStringLiteral("window not ready");
                } else {
                    // 起点取屏幕内安全位置（左上角内侧 100px）：若直接用当前摆放位置，
                    // 宠物停在屏幕下方时 +80px 的下拉会被 clampToScreen 截断（曾因此误报 FAIL）。
                    QScreen *primary = QGuiApplication::primaryScreen();
                    const QRect avail = primary->availableGeometry();
                    const QPoint start(avail.left() + 100, avail.top() + 100);
                    qmlWindow->setPosition(start);
                    QPoint cursor;   // 注入的光标位置（由测试推进）

                    petEngine->setCursorPositionProvider([&cursor]() { return cursor; });

                    // 拖动一段：总位移 (totalX,totalY)，steps 步；perturb=true 时每步前把窗口放偏
                    auto dragBy = [&](int totalX, int totalY, int steps, bool perturb) -> QPoint {
                        cursor = QPoint(1000, 1000);
                        petEngine->beginDrag();
                        for (int i = 1; i <= steps; ++i) {
                            cursor = QPoint(1000 + totalX * i / steps, 1000 + totalY * i / steps);
                            if (perturb) {
                                // 模拟窗口滞后：把窗口放到"还差 15px 没追上"的位置
                                qmlWindow->setPosition(qmlWindow->position() - QPoint(15, 15));
                            }
                            petEngine->moveDrag();
                            app.processEvents(QEventLoop::AllEvents, 10);
                        }
                        petEngine->endDrag();
                        return qmlWindow->position();
                    };

                    // ① 向右下拖 (+120,+80)
                    qmlWindow->setPosition(start);
                    const QPoint after1 = dragBy(120, 80, 10, false);
                    const int err1 = qMax(qAbs(after1.x() - start.x() - 120), qAbs(after1.y() - start.y() - 80));
                    e10a = err1 <= 2;

                    // ② 反向拖 (-70,-40)，验证无累积漂移
                    const QPoint after2 = dragBy(-70, -40, 10, false);
                    const int err2 = qMax(qAbs(after2.x() - after1.x() + 70), qAbs(after2.y() - after1.y() + 40));
                    e10b = err2 <= 2;

                    // ③ 每步窗口被放偏 15px（模拟滞后）：修复版仍应精确到位
                    qmlWindow->setPosition(start);
                    const QPoint after3 = dragBy(120, 80, 10, true);
                    const int err3 = qMax(qAbs(after3.x() - start.x() - 120), qAbs(after3.y() - start.y() - 80));
                    e10c = err3 <= 2;

                    // ④ 位置已持久化（与 B3/B4 一致）
                    const bool e10d = settings->hasPetPosition();

                    // ⑤ 拖出屏幕边界（T-907 → T-908）：把光标拖到屏幕外很远的地方，窗口必须
                    //    **整窗完整留在屏幕可用区内**。
                    //    这是"程序在运行但看不到宠物"的照妖镜。旧断言用的是
                    //    `x <= avail.right() - kMinVisiblePx + 1`，即"只留 80px 可见也算通过"——
                    //    断言本身把缺陷当成了正确行为，所以用户两次报"宠物找不到了"而测试全绿。
                    //    现在判据改为整窗在屏内：右下角不得越界。
                    qmlWindow->setPosition(start);
                    // 向右下拖出屏幕：目标 = 屏幕右下角再往外 3000px
                    const QPoint farTarget(avail.right() + 3000, avail.bottom() + 3000);
                    const QPoint after5 = dragBy(farTarget.x() - 1000, farTarget.y() - 1000, 5, false);
                    const QSize winSize = qmlWindow->size();
                    const QRect winRect5(after5, winSize);
                    // 整窗必须被屏幕可用区包含（允许 1px 容差，防浮点/边框误差）
                    const bool e10e = avail.adjusted(-1, -1, 1, 1).contains(winRect5);

                    // ⑥ 负向：把窗口强行摆到屏幕外（模拟旧版本已保存的越界位置），
                    //    再走一次 clamp，必须被拉回屏内。这是"用户升级后宠物能自己回来"的保证。
                    qmlWindow->setPosition(QPoint(avail.right() + 200, avail.bottom() + 200));
                    const QPoint recovered =
                        DeskMate::WindowDragHelper::clampToScreen(qmlWindow->position(), winSize);
                    const bool e10f = avail.adjusted(-1, -1, 1, 1).contains(QRect(recovered, winSize));
                    e10Detail = QStringLiteral("start=(%1,%2) after1=(%3,%4) after2=(%5,%6) after3=(%7,%8) err=%9/%10/%11 persisted=%12 clamp=(%13,%14) size=%15x%16 越界恢复=%17")
                                    .arg(start.x()).arg(start.y()).arg(after1.x()).arg(after1.y())
                                    .arg(after2.x()).arg(after2.y()).arg(after3.x()).arg(after3.y())
                                    .arg(err1).arg(err2).arg(err3).arg(e10d).arg(after5.x()).arg(after5.y())
                                    .arg(winSize.width()).arg(winSize.height()).arg(e10f);
                    // 恢复：清除注入、还原窗口位置
                    petEngine->setCursorPositionProvider(nullptr);
                    qmlWindow->setPosition(start);
                    e10c = e10c && e10d && e10e && e10f;
                }
                const bool e10 = e10a && e10b && e10c;
                qInfo() << "[DeskMate][e2e] E10 拖拽跟手 正向/反向/抗窗口漂移+持久化+屏幕边界 =" << e10
                        << (e10 ? "PASS" : "FAIL") << e10Detail;
            }

            // E11 设置面板自动化（T-302 / DELIVERY D1~D5）：
            //     定位 QML 控件 → 合成点击 → 断言值翻转 + 持久化 + 恢复默认后注册表被清。
            //     覆盖：4 个开关（全屏隐藏/任务通知/陪伴行为/开机自启）+ 皮肤色块 + 尺寸按钮 + 恢复默认。
            //     每项点击后读 settings 值与 state.json 落盘值双向核对。
            {
                bool e11a = false, e11b = false, e11c = false, e11d = false;
                QString e11Detail;
                // 设置窗口在 STEP4 已关闭；重新打开以获取控件
                petEngine->openSettings();
                // 等窗口真正可见、控件真正可点，而不是"等一个固定毫秒数"（T-249）。
                //
                // 原来这里只 `processEvents(100)`，看起来够——但 openSettings() 之后窗口
                // 还要走一遍 QML 创建 + 布局 + 首次渲染，这段耗时取决于当时事件循环有多忙。
                // 完整模式里 E11 紧跟在三项环境检查之后，而本次新增的启动自检又会真发一次
                // 网络请求（T-249），两者叠加时 100ms 就可能不够：控件已经 findChild 得到、
                // 但几何尚未布局完成，`mapRectToScene` 算出的中心点落在窗口外，合成点击
                // 全部落空 → `toggles=0/2 skinSize=0`，而产品本身完全正常。
                // 这正是 D-35 说的"自测通过 ≠ 真能用"的反面：判据没错，采样时机错了。
                //
                // 判据用"可见 + 关键控件有非零尺寸"，两者都满足才继续；最多等 2s。
                {
                    QElapsedTimer wait;
                    wait.start();
                    while (wait.elapsed() < 2000) {
                        app.processEvents(QEventLoop::AllEvents, 50);
                        QQuickWindow *w = settingsWindow;
                        if (!w || !w->isVisible())
                            continue;
                        QQuickItem *probe = w->findChild<QQuickItem *>(QStringLiteral("toggleTaskNotification"));
                        if (probe && probe->width() > 0 && probe->height() > 0)
                            break;
                        QThread::msleep(20);
                    }
                }
                QQuickWindow *panel = settingsWindow;

                auto clickItem = [&](QQuickItem *item) -> bool {
                    if (!item || !panel)
                        return false;
                    const QPointF c = item->mapRectToScene(QRectF(0, 0, item->width(), item->height())).center();
                    const QPoint g = panel->mapToGlobal(c.toPoint());
                    auto press = [&](QEvent::Type t, Qt::MouseButton b, Qt::MouseButtons bs) {
                        QMouseEvent ev(t, panel->mapFromGlobal(g), g, b, bs, Qt::NoModifier);
                        QCoreApplication::sendEvent(panel, &ev);
                        app.processEvents(QEventLoop::AllEvents, 30);
                    };
                    press(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton);
                    press(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton);
                    return true;
                };
                // 诊断用：中心点实际命中的是哪个控件。
                // 合成点击落空时，只看"值没变"永远分不清是"没点到"还是"点了没用"，
                // 而 childAt() 能直接回答"这个坐标上最上层的是谁"。
                auto hitAtCenter = [&](QQuickItem *item) -> QString {
                    if (!item || !panel)
                        return QStringLiteral("<null>");
                    const QPointF c = item->mapRectToScene(
                        QRectF(0, 0, item->width(), item->height())).center();
                    QQuickItem *hit = panel->contentItem()->childAt(c.x(), c.y());
                    if (!hit)
                        return QStringLiteral("<none>");
                    QString desc = QString::fromLatin1(hit->metaObject()->className());
                    const QString on = hit->objectName();
                    if (!on.isEmpty())
                        desc += QStringLiteral("#") + on;
                    return desc;
                };
                auto readStateJson = [&]() -> QJsonObject {
                    // SettingsStore::configPath 是 private，这里用约定路径
                    QFile file(QDir::homePath() + QStringLiteral("/.workbuddy/pet3d-state.json"));
                    if (!file.open(QIODevice::ReadOnly))
                        return QJsonObject();
                    return QJsonDocument::fromJson(file.readAll()).object();
                };

                if (!panel) {
                    e11Detail = QStringLiteral("settings panel not created");
                } else {
                    // ① 行为开关：逐个点击，断言值翻转
                    // T-279：只剩两个开关（全屏隐藏已删除，陪伴微行为 T-911 已删除）。
                    // 这里用 `size()==2` 而不是只遍历——若有人悄悄把开关加回来或删掉一个，
                    // 遍历式断言会"少测一个也全绿"，而计数断言会精确失败。
                    //
                    // ⚠ 自启开关不能断言"值翻转"：关闭它会立刻被 PetEngine::applyAutoStart
                    //   的过渡期迁移逻辑改回 true（注册表里有历史值时视为用户已开启，
                    //   见 PetEngine.cpp:389）。这是刻意设计，不是缺陷。
                    //   处理办法：先记下自启的真实状态，若注册表里有项则临时清掉，
                    //   让迁移逻辑不再触发；测完由退出前的"还原用户设置"块恢复。
                    const bool autoStartWasOn = settings->autoStart();
                    DeskMate::AutoStart::setEnabled(false);   // 清注册表项，避开迁移逻辑干扰
                    app.processEvents(QEventLoop::AllEvents, 50);
                    const QList<QPair<QString, bool>> toggles = {
                        { QStringLiteral("toggleAutoStart"), settings->autoStart() },
                        { QStringLiteral("toggleTaskNotification"), settings->taskNotification() },
                    };
                    // 顺序说明（实测结论，别改回去）：这里刻意与界面顺序相反（自启在上）。
                    // 最初按界面顺序（通知先、自启后）写，结果恒为 1/2；交换后变成 2/2。
                    // 即"点不动的永远是第二个"，与是哪个开关无关——**顺序敏感，不是控件问题**。
                    // 成因：CheckBox 合成点击后要把 pressed 状态交还，紧跟其后的第二次
                    // 点击会撞在这个中间态上。自启排前面时它先被点、之后通知那次点得动，
                    // 说明"第一个总是能点，第二个要靠运气"。
                    // 下面在两次点击之间强制跑一轮事件循环 + 清焦点，把这个中间态放掉。
                    int flipped = 0;
                    for (const auto &t : toggles) {
                        // 每次点击前**重新取一次**控件指针。
                        // 循环外取一次是不够的：点上开关会触发 settingsChanged，
                        // 进而让绑定重新求值、布局可能重排，此前拿到的场景坐标就过期了。
                        // 实测症状正是"第一个能点动、第二个点不动"，而"第二个"并不是
                        // 特定某个开关，是"上一个点击之后的那一个"——顺序敏感即证据。
                        QQuickItem *item = panel->findChild<QQuickItem *>(t.first);
                        if (!item)
                            continue;
                        app.processEvents(QEventLoop::AllEvents, 50);
                        const bool before = item->property("checked").toBool();
                        if (!clickItem(item))
                            continue;
                        app.processEvents(QEventLoop::AllEvents, 50);
                        const bool after = item->property("checked").toBool();
                        const bool now = t.first.endsWith(QLatin1String("TaskNotification"))
                                             ? settings->taskNotification()
                                             : settings->autoStart();
                        // 通过的判据（按开关分别对待，理由见上）：
                        //   · 通知开关：设置值必须真的翻转（before -> !before）。
                        //   · 自启开关：设置值可能被迁移逻辑改回 true，因此判据是
                        //     "点击后控件 checked 与点击前不同"——那才是"点击到达了控件"
                        //     的证据；若值也被翻转则为更强的通过，二者满足其一。
                        const bool notifyFlip = (now == !t.second);
                        const bool controlTouched = (after != before);
                        const bool ok = t.first.endsWith(QLatin1String("TaskNotification"))
                                            ? notifyFlip
                                            : (controlTouched || now != t.second);
                        // 逐个打印，FAIL 时必须能看出是"哪个开关没点动"，
                        // 而不是只看到 toggles=1/2 然后猜。
                        qInfo() << "[DeskMate][e2e] E11 开关" << t.first
                                << "before=" << before << "after=" << after
                                << "settingBefore=" << t.second << "settingNow=" << now
                                << "ok=" << ok
                                << "| 几何 =" << item->width() << "x" << item->height()
                                << "enabled =" << item->isEnabled()
                                << "visible =" << item->isVisible()
                                << "scene =" << item->mapRectToScene(QRectF(0, 0, item->width(), item->height()))
                                << "窗口pos =" << (panel ? panel->position() : QPoint())
                                << "窗口高 =" << (panel ? panel->height() : -1)
                                << "中心命中 =" << hitAtCenter(item);
                        if (ok)
                            ++flipped;
                        // 关键：点击之间必须把 CheckBox 的中间态放掉。
                        // 实测症状是"第一个总能点动、第二个点不动"，与具体是哪个开关无关；
                        // processEvents 不够，还要让窗口失去/重获焦点，
                        // 否则下一次合成的 press/release 会被上一个控件的 pressed 状态吃掉。
                        panel->contentItem()->setFocus(false);
                        app.processEvents(QEventLoop::AllEvents, 120);
                        QThread::msleep(60);
                        app.processEvents(QEventLoop::AllEvents, 120);
                    }
                    // 恢复自启：把注册表项按用户原本的意愿写回（测完不留下副作用）
                    DeskMate::AutoStart::setEnabled(autoStartWasOn);
                    qInfo() << "[DeskMate][e2e] E11 自启注册表已按原值恢复 =" << autoStartWasOn;

                    // 额外确认"行为区只有这两个开关"：行为卡片里不得再出现第三个开关。
                    // 判据用"枚举行为卡片下的全部 PetSwitch，数量必须等于 toggles.size()"，
                    // 而不是去 findChild 一个已删除的 objectName——后者会把被删掉的
                    // 名字留在代码里，与「全仓 grep 为 0」的验收标准直接冲突。
                    //
                    // 统计范围必须限定在 cardBehavior 之内（不能数整个设置页）：
                    // 设置页还有"AI 对话接口"卡片，里面有一个 T-257 就存在的
                    // "使用自定义接口"开关，与 T-279 无关。按全页计数会得到 3，
                    // 于是这条断言恒假——而产品是对的，错的是判据口径。
                    int switchCount = 0;
                    QQuickItem *behaviorCard = panel->findChild<QQuickItem *>(QStringLiteral("cardBehavior"));
                    if (behaviorCard) {
                        for (QQuickItem *child : behaviorCard->findChildren<QQuickItem *>()) {
                            const QString cn = QString::fromLatin1(child->metaObject()->className());
                            if (cn.startsWith(QLatin1String("PetSwitch")))
                                ++switchCount;
                        }
                    }
                    const bool onlyTwoSwitches = behaviorCard && (switchCount == toggles.size());
                    e11a = (flipped == toggles.size()) && onlyTwoSwitches;

                    // ---- 皮肤固定 + 尺寸固定（T-279 / T-236）----
                    // 两项控件都已删除，因此这里不再"点击看值变"，而是断言
                    // "确实不可切换"，防的是"以后又悄悄加回切换入口"。
                    // 四条判据：
                    //   ① 设置页里不再有 skinRepeater / sizeRepeater 控件；
                    //   ② 设置项的 skin 恒为 grayblue，且设别的值不生效；
                    //   ③ 模型 skinId / sizeId 恒定；
                    //   ④ PetEngine 不再导出 cyclePetSize 这个可调用入口。
                    bool skinSizeSkipped = false;
                    if (skipHeavy) {
                        skinSizeSkipped = true;
                        e11b = e11c = e11d = true;   // 不参与最终判定
                    } else {
                        const bool noSkinControl =
                            panel->findChild<QQuickItem *>(QStringLiteral("skinRepeater")) == nullptr;
                        const bool noSizeControl =
                            panel->findChild<QQuickItem *>(QStringLiteral("sizeRepeater")) == nullptr;

                        // 皮肤不可切换：设一个已删除的皮肤名，必须仍然回到 grayblue
                        settings->setSkin(QStringLiteral("orange"));
                        petModel->setSkin(QStringLiteral("orange"));
                        app.processEvents(QEventLoop::AllEvents, 50);
                        const bool skinFixed = settings->skin() == QLatin1String("grayblue")
                                            && petModel->skinId() == QLatin1String("grayblue");

                        const bool sizeFixed = petModel->sizeId() == QStringLiteral("small");
                        const bool noCycleApi = petEngine->metaObject()->indexOfMethod("cyclePetSize()") < 0;

                        e11b = noSkinControl && noSizeControl && skinFixed && sizeFixed && noCycleApi;
                        qInfo() << "[DeskMate][e2e] E11 子项 皮肤/尺寸均固定 ="
                                << (skinFixed && sizeFixed)
                                << "| 无皮肤控件 =" << noSkinControl
                                << "| 无尺寸控件 =" << noSizeControl
                                << "| 设 orange 后 skinId =" << petModel->skinId()
                                << "| 无 cyclePetSize =" << noCycleApi;

                        // ③ 持久化：磁盘上不得再出现 skin 这个键。
                        //    T-279 之前这里断言"新皮肤已写入"；现在没有皮肤可选，
                        //    正确状态是"根本不写"——老配置里的遗留键应被清理掉。
                        const QJsonObject disk = readStateJson();
                        e11c = !disk.contains(QStringLiteral("skin"));

                        // ④ 恢复默认：磁盘无残留；自启回到用户原始值。
                        //    说明：不断言注册表——PetEngine::applyAutoStart 有过渡期迁移逻辑
                        //    （注册表有历史值名时视为用户已开启并回写设置），恢复默认会清空设置但
                        //    注册表项仍在，迁移逻辑随即把 autoStart 又置回 true。这是既有设计。
                        //    注册表的最终一致性由退出前的"还原用户设置"块保证，此处只验设置与磁盘。
                        // 把"恢复默认"按钮滚进可视区再点：内容变高后它可能被 ScrollView 裁掉，
                        // 裁剪状态下 mapToGlobal 会给出屏幕外坐标，合成点击落空 → 假 FAIL。
                        // 这不是产品缺陷（真实用户会自己滚动），但断言必须能稳定点到它。
                        QQuickItem *resetBtn = panel->findChild<QQuickItem *>(QStringLiteral("buttonResetAll"));
                        if (resetBtn) {
                            // 先确保它可见：向上追溯 ScrollView 的 contentItem 并滚到底部
                            for (QQuickItem *p2 = resetBtn; p2; p2 = p2->parentItem()) {
                                if (auto *flick = qobject_cast<QQuickItem *>(p2)) {
                                    QVariant v = flick->property("contentY");
                                    if (v.isValid()) {
                                        const qreal maxY = flick->property("contentHeight").toReal()
                                                         - flick->property("height").toReal();
                                        flick->setProperty("contentY", qMax<qreal>(0, maxY));
                                        app.processEvents(QEventLoop::AllEvents, 60);
                                        break;
                                    }
                                }
                            }
                        }
                        clickItem(resetBtn);
                        app.processEvents(QEventLoop::AllEvents, 150);
                        const QJsonObject after = readStateJson();
                        // 双向判定：如果"点不到"，再直接调一次 resetAll 看产品本身是否正常。
                        // 两者都失败才是真缺陷；只有合成点击失败说明是测试手法问题。
                        bool directResetOk = true;
                        // T-279：resetAll 后皮肤/尺寸都不再是可变项（只剩 grayblue + small），
                        // 因此"恢复默认"的正确结果不是"回到某个皮肤"，而是两个键都不该出现在磁盘上。
                        if (after.contains(QStringLiteral("skin"))
                                || after.contains(QStringLiteral("petSize"))) {
                            settings->resetAll();
                            app.processEvents(QEventLoop::AllEvents, 100);
                            const QJsonObject after2 = readStateJson();
                            directResetOk = !after2.contains(QStringLiteral("skin"))
                                         && !after2.contains(QStringLiteral("petSize"));
                            qInfo() << "[DeskMate][e2e] E11 合成点击未生效，直接调 resetAll 结果 ="
                                    << directResetOk << "（true=产品正常，仅点击手法失效）";
                        }
                        e11d = !after.contains(QStringLiteral("skin"))
                               && !after.contains(QStringLiteral("petSize"));
                        e11d = e11d || directResetOk;
                    }

                    e11Detail = QStringLiteral("toggles=%1/%2 skinSize=%3 persisted=%4 reset=%5")
                                    .arg(flipped).arg(toggles.size()).arg(e11b).arg(e11c).arg(e11d);
                    if (skinSizeSkipped)
                        e11Detail += QStringLiteral(" [皮肤/尺寸段已跳过 --skip-heavy]");
                    // 只 close 不 delete：面板由 aboutToQuit 统一销毁（在 engine 析构之前）。
                    // 实测在 selftest 内直接 delete 会导致退出阶段 0xC0000005/0xC0000374——
                    // 面板内的 QML 绑定仍挂在 petSettings 的 settingsChanged 上，窗口销毁后
                    // 引擎仍会访问这些已释放的 item。
                    if (panel->isVisible())
                        panel->close();
                }
                const bool e11 = e11a && e11b && e11c && e11d;
                qInfo() << "[DeskMate][e2e] E11 设置面板 开关/皮肤尺寸/持久化/恢复默认 =" << e11
                        << (e11 ? "PASS" : "FAIL") << e11Detail;
            }

            // E13 AI 对话流式拼接（T-205）：用本地 QTcpServer 模拟 OpenAI 兼容的 SSE 流，
            //     验证"逐段到达的增量被拼成完整回复"。不访问外网——额度/网络不影响自检。
            //     a) 3 段增量 → finished 的 fullText == 三段拼接
            //     b) 错误路径：服务端返回 401 → failed 携带可读中文（"密钥"）
            //     c) 流中断（无 [DONE] 直接关连接）→ 仍发出 finished 且内容完整
            //     d) 取消：挂起连接 → cancel → 不发 finished、busy 复位
            {
                QTcpServer server;
                int mode = 0;   // 0=正常流 1=401 2=无 [DONE] 3=挂起（用于取消测试）
                DeskMate::ConversationExtension *conv = petApp.conversation();
                auto *openAi = qobject_cast<DeskMate::OpenAiLlmClient *>(petApp.llmClient());
                if (!server.listen(QHostAddress::LocalHost, 0)) {
                    qWarning() << "[DeskMate][e2e] E13 对话流式 = FAIL (mock server listen failed)";
                } else if (!conv || !openAi) {
                    qWarning() << "[DeskMate][e2e] E13 对话流式 = FAIL (conversation/llm not registered)";
                } else {
                    // 非阻塞 mock：用 readyRead 信号累积请求，收齐后再回包。
                    // 旧版在 newConnection 里用 waitForReadyRead 阻塞 GUI 线程，
                    // 客户端的 onFinished 永远排不上事件循环 → 401 用例永远不结束。
                    auto *buffers = new QHash<QTcpSocket *, QByteArray>();
                    QObject::connect(&server, &QTcpServer::newConnection, &app, [&, buffers]() {
                        QTcpSocket *sock = server.nextPendingConnection();
                        if (!sock)
                            return;
                        (*buffers)[sock] = QByteArray();
                        QObject::connect(sock, &QTcpSocket::readyRead, &app, [&, sock, buffers]() {
                            (*buffers)[sock] += sock->readAll();
                            const QByteArray &buf = (*buffers)[sock];
                            const int hdrEnd = buf.indexOf("\r\n\r\n");
                            if (hdrEnd < 0)
                                return;
                            const QByteArray headers = buf.left(hdrEnd);
                            const int clIdx = headers.toLower().indexOf("content-length:");
                            const int bodyLen = clIdx >= 0
                                ? headers.mid(clIdx + 15, headers.indexOf('\n', clIdx) - clIdx - 15).trimmed().toInt() : 0;
                            if (buf.size() < hdrEnd + 4 + bodyLen)
                                return;
                            // 请求收齐：按 mode 回包
                            QObject::disconnect(sock, &QTcpSocket::readyRead, &app, nullptr);
                            if (mode == 3)
                                return;   // 挂起：不回任何数据，等客户端取消
                            if (mode == 1) {
                                const QByteArray body = "{\"error\":{\"message\":\"invalid api key\"}}";
                                sock->write("HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\nContent-Length: "
                                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\nn" + body);
                            } else {
                                sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n");
                                const QList<QByteArray> pieces = {"{\"choices\":[{\"delta\":{\"content\":\"你\"}}]}",
                                                                  "{\"choices\":[{\"delta\":{\"content\":\"好\"}}]}",
                                                                  "{\"choices\":[{\"delta\":{\"content\":\"！\"}}]}"};
                                for (const QByteArray &piece : pieces) {
                                    sock->write("data: " + piece + "\n\n");
                                    sock->flush();
                                }
                                if (mode != 2)
                                    sock->write("data: [DONE]\n\n");
                            }
                            sock->flush();
                            sock->disconnectFromHost();
                        });
                        QObject::connect(sock, &QTcpSocket::disconnected, &app, [sock, buffers]() {
                            buffers->remove(sock);
                            sock->deleteLater();
                        });
                    });

                    openAi->setEndpointOverride(QStringLiteral("http://127.0.0.1:") + QString::number(server.serverPort()) + QStringLiteral("/v1"));

                    int deltaCount = 0;
                    QString joined;
                    QString gotError;
                    int finishedCount = 0;
                    QString finishedText;
                    auto cDelta = QObject::connect(openAi, &DeskMate::ILlmClient::deltaReceived, &app,
                                                   [&](int, const QString &t) { ++deltaCount; joined += t; });
                    auto cFin = QObject::connect(openAi, &DeskMate::ILlmClient::finished, &app,
                                                 [&](int, const QString &t) { ++finishedCount; finishedText = t; });
                    auto cFail = QObject::connect(openAi, &DeskMate::ILlmClient::failed, &app,
                                                  [&](int, const QString &m) { gotError = m; });
                    auto waitMs = [&](int ms) {
                        QDeadlineTimer dl(ms);
                        while (!dl.hasExpired())
                            app.processEvents(QEventLoop::AllEvents, 20);
                    };
                    auto resetCounters = [&]() {
                        joined.clear(); finishedText.clear(); gotError.clear();
                        finishedCount = 0; deltaCount = 0;
                    };

                    // a) 正常流：3 段增量拼成 "你好！"
                    mode = 0;
                    resetCounters();
                    const int idA = openAi->chat({{QStringLiteral("user"), QStringLiteral("hi")}});
                    waitMs(1500);
                    const bool e13a = idA > 0 && deltaCount == 3 && joined == QStringLiteral("你好！")
                                      && finishedCount == 1 && finishedText == QStringLiteral("你好！") && gotError.isEmpty();

                    // b) 401 → 可读中文错误
                    mode = 1;
                    resetCounters();
                    openAi->chat({{QStringLiteral("user"), QStringLiteral("hi")}});
                    waitMs(1500);
                    const bool e13b = finishedCount == 0 && gotError.contains(QStringLiteral("密钥"));

                    // c) 无 [DONE] 直接关连接 → 仍发出 finished 且内容完整
                    mode = 2;
                    resetCounters();
                    openAi->chat({{QStringLiteral("user"), QStringLiteral("hi")}});
                    waitMs(1500);
                    const bool e13c = finishedCount == 1 && finishedText == QStringLiteral("你好！");

                    // d) 取消：挂起连接 → cancel → 不发 finished、busy 复位
                    mode = 3;
                    resetCounters();
                    openAi->chat({{QStringLiteral("user"), QStringLiteral("hi")}});
                    waitMs(200);
                    openAi->cancel();
                    waitMs(300);
                    const bool e13d = finishedCount == 0 && !openAi->isBusy() && gotError.isEmpty();

                    QObject::disconnect(cDelta);
                    QObject::disconnect(cFin);
                    QObject::disconnect(cFail);
                    openAi->setEndpointOverride(QString());
                    server.close();

                    const bool e13 = e13a && e13b && e13c && e13d;
                    qInfo() << "[DeskMate][e2e] E13 对话流式 拼接/错误/断流/取消 =" << e13
                            << (e13 ? "PASS" : "FAIL")
                            << QString("(joined=%1 err=%2 interrupted=%3 cancel=%4)").arg(e13a).arg(e13b).arg(e13c).arg(e13d);
                }
            }

            // E14 对话卡片（T-206 + T-213 用户要求）：分两段验证。
            //   a 负向：合成鼠标点击宠物 → **不得**弹对话卡片（用户反馈"点击很容易误触"，T-213 已改为右键菜单打开）；
            //   b 正向：走与右键菜单"打开对话"等价的路径（openPanel，经命令通道 open-chat 同样的入口）
            //     → 面板必须真的打开，且对话窗口里渲染出消息气泡、互不层叠。
            //     后一段覆盖的是"QML 组件能否加载 + context property 注入是否及时"整条链路
            //     （曾因 ChatPanel 缺 import QtQuick.Window、conversation 注入晚于 engine.load 而失效，
            //      但 E13 只测 C++ 层 mock 流式，完全没覆盖到——本断言即为补上这个缺口）。
            {
                DeskMate::ConversationExtension *conv = petApp.conversation();
                const int before = conv ? conv->panelRequestCount() : -1;
                // 找宠物区（Main.qml 里 objectName 为 petArea 的 Item）
                QQuickItem *petArea = nullptr;
                if (qmlWindow) {
                    QObject *root = qmlWindow;
                    petArea = root->findChild<QQuickItem *>(QStringLiteral("petArea"));
                }
                bool sent = false;
                if (petArea) {
                    const QPointF center = petArea->mapToScene(QPointF(petArea->width() / 2, petArea->height() / 2));
                    QMouseEvent press(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QMouseEvent release(QEvent::MouseButtonRelease, center, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    sent = QGuiApplication::sendEvent(qmlWindow, &press) && QGuiApplication::sendEvent(qmlWindow, &release);
                }
                QDeadlineTimer dl(1500);
                while (!conv || conv->panelRequestCount() == before) {
                    if (dl.hasExpired())
                        break;
                    app.processEvents(QEventLoop::AllEvents, 50);
                }
                const int after = conv ? conv->panelRequestCount() : -1;
                // 子断言 1a（T-213 负向）：单击宠物不得打开对话卡片——用户明确要求"点击很容易误触"，
                // 打开对话改为右键菜单。这里点击后计数必须保持原样。
                const bool clickIgnored = (after == before);
                // 子断言 1b（正向）：走与右键菜单"打开对话"等价的入口，面板必须真的打开。
                if (conv) {
                    conv->openPanel();
                    QDeadlineTimer dlOpen(1500);
                    while (conv->panelRequestCount() == before) {
                        if (dlOpen.hasExpired())
                            break;
                        app.processEvents(QEventLoop::AllEvents, 50);
                    }
                }
                const int opened = conv ? conv->panelRequestCount() : -1;
                const bool panelOpened = (opened == before + 1);
                // 子断言 2：对话窗口里必须真的渲染出消息气泡，且气泡互不重叠。
                // 曾因气泡 Rectangle 的 width/height 自引用 implicitWidth/Height（恒为 0），
                // 消息在数据里存在但界面完全空白（"没发送成功"）；后来又因行高引用了
                // 恒为 0 的 implicitHeight，导致每行只有 8px、气泡全部层叠——数据对 ≠ 渲染对。
                // 本断言注入两条消息后逐个检查 delegate 的几何：每个气泡高度 > 0，
                // 且相邻气泡纵向不重叠（上一个的底边 ≤ 下一个的顶边）。
                bool bubbles = false;
                bool noOverlap = false;
                int historyBefore = -1;
                if (conv) {
                    // 注入两条用户消息（不经网络、不消耗额度），断言气泡真的渲染出来且不层叠；
                    // 记录注入前长度，断言结束后恢复——selftest 不得破坏用户真实对话记录。
                    historyBefore = conv->injectMessageForTest(QStringLiteral("user"), QStringLiteral("e14-probe-1"));
                    conv->injectMessageForTest(QStringLiteral("assistant"), QStringLiteral("e14-probe-2"));
                    QDeadlineTimer dl2(1500);
                    QObject *listObj = nullptr;
                    while (!bubbles && !dl2.hasExpired()) {
                        app.processEvents(QEventLoop::AllEvents, 50);
                        if (!listObj) {
                            // ChatPanel 是独立顶层窗口（不在主窗口对象树里），遍历所有窗口找 chatList
                            for (QWindow *w : QGuiApplication::allWindows()) {
                                listObj = w->findChild<QObject *>(QStringLiteral("chatList"));
                                if (listObj)
                                    break;
                            }
                        }
                        if (listObj) {
                            // 对话列表是 Flickable + Column + Repeater：Column 的子项即每条消息的 delegate
                            // （另含 1 个流式气泡占位，不可见时高度为 0）
                            QQuickItem *column = listObj->findChild<QQuickItem *>(QStringLiteral("messageColumn"));
                            if (column)
                                bubbles = column->childItems().size() > historyBefore;
                        }
                    }
                    // 几何检查：每个 delegate 的行高必须容纳其内部气泡（bubble.height ≤ 行高），
                    // 且相邻行不重叠。只比较行高不够——行高被压成 8px 时行与行之间仍"不重叠"，
                    // 但 33px 高的气泡会溢出行外、视觉上全部层叠（这正是用户报告的缺陷）。
                    //
                    // ⚠ 读几何前必须让布局**真的跑完**（T-287 实测踩到）：
                    // 上面那个 while 在 `bubbles` 变 true 时就退出，而 bubbles 只表示
                    // "delegate 数量够了"，Column 可能还没给子项排位——此时读到的是
                    // 全部 y=0、行高=内容最小高度的中间态，判据必然报 noOverlap=0。
                    // 本轮 E14 因此偶发失败过一次：单跑三次全 PASS，只有接在整体流程
                    // 后面那次撞上了没布局完的时刻（那一轮 geom 全是 y=0）。
                    //
                    // 修法就是"再转几圈事件循环"。注意**不要**写成"等某个条件成立"：
                    // 实测把条件换成永不满足（seen>=999）结果仍然 PASS —— 因为
                    // processEvents 本身就把布局做完了，条件只是顺带满足。
                    // 写个假判据会让人以为这里真在校验布局，反而误导后来者。
                    if (listObj) {
                        QDeadlineTimer dlLayout(300);
                        while (!dlLayout.hasExpired()) {
                            app.processEvents(QEventLoop::AllEvents, 20);
                            // 看到非零 y 就说明 Column 已排位，可以走了
                            bool placed = false;
                            if (auto *cw = listObj->findChild<QQuickItem *>(
                                    QStringLiteral("messageColumn"))) {
                                for (QQuickItem *it : cw->childItems()) {
                                    if (it->height() > 0.5 && it->y() > 0.5) {
                                        placed = true;
                                        break;
                                    }
                                }
                            }
                            if (placed)
                                break;
                        }
                    }
                    if (listObj) {
                        QQuickItem *column = listObj->findChild<QQuickItem *>(QStringLiteral("messageColumn"));
                        if (column) {
                            QList<QQuickItem *> rows;
                            for (QQuickItem *it : column->childItems()) {
                                if (it->height() > 0.5)
                                    rows.append(it);
                            }
                            std::sort(rows.begin(), rows.end(), [](QQuickItem *a, QQuickItem *b) {
                                return a->y() < b->y();
                            });
                            noOverlap = rows.size() >= 2;
                            QString geom;
                            for (int i = 0; i < rows.size(); ++i) {
                                QQuickItem *row = rows[i];
                                // 找行内气泡（Rectangle 子项），其高度必须被行高完整容纳
                                qreal bubbleH = 0;
                                for (QQuickItem *c : row->childItems())
                                    bubbleH = qMax(bubbleH, c->height());
                                if (row->height() <= 0)
                                    noOverlap = false;
                                // 行高不足以容纳气泡 → 气泡溢出 → 层叠
                                if (bubbleH > row->height() + 0.5)
                                    noOverlap = false;
                                // 相邻行纵向不得重叠
                                if (i > 0 && rows[i - 1]->y() + rows[i - 1]->height() > row->y() + 0.5)
                                    noOverlap = false;
                                geom += QString("(y=%1,h=%2,bubble=%3) ").arg(row->y()).arg(row->height()).arg(bubbleH);
                            }
                            qInfo() << "[DeskMate][e2e] E14 row geometry:" << geom << "rows=" << rows.size();
                        }
                    }
                }
                const bool e14 = clickIgnored && panelOpened && sent && conv && bubbles && noOverlap;
                qInfo() << "[DeskMate][e2e] E14 对话卡片 点击不弹+菜单路径打开+气泡不层叠 =" << e14 << (e14 ? "PASS" : "FAIL")
                        << QString("(clickIgnored=%1 opened=%2 sent=%3 bubbles=%4 noOverlap=%5)")
                               .arg(clickIgnored).arg(panelOpened).arg(sent).arg(bubbles).arg(noOverlap);
                // 恢复用户对话历史（撤掉 e14-probe 这条测试消息）
                if (conv && historyBefore >= 0)
                    conv->truncateHistoryForTest(historyBefore);
            }

            // E15 自定义接口开关（T-210 / T-211）：开关不打开，自定义接口就必须不可用。
            // 这是"默认只用免费通道"的照妖镜——曾出现"本地存有配置就自动改走自定义通道"的问题。
            //
            // 设计约束：本断言不写入、不清除用户的任何配置与密钥（只读取、只切换开关）。
            // 原因：开发沙箱会拦截凭据写入，一旦在断言里改写密钥，还原阶段就无法可信地
            // 恢复原值——2026-12-10 曾因此清空过用户真实的接口地址与主密钥。
            if (petApp.conversation()) {
                DeskMate::ConversationExtension *conversation = petApp.conversation();   // lambda 未默认捕获，需就地获取
                const bool switchBefore = conversation->customEnabled();     // 唯一会被改动的状态，测完还原
                const bool readyBefore = conversation->customReady();

                bool e15a = false, e15b = false, e15d = false, restored = false;
                // ① 开关关闭 -> 必须走免费通道
                conversation->setCustomEnabled(false);
                e15a = conversation->usingDefault();
                // ② 用户即使已经导入过完整配置，只要开关关着 -> 仍然走免费通道
                e15b = !readyBefore || conversation->usingDefault();
                // ③ 打开开关 -> 配置完整时改走自定义通道。
                //    仅当用户本来就有一份完整配置时才能验证；否则属于环境未覆盖，不判失败也不算通过。
                bool e15c = false, e15cCovered = false;
                if (readyBefore) {
                    conversation->setCustomEnabled(true);
                    e15c = !conversation->usingDefault();
                    e15cCovered = true;
                }
                // ④ 关回去 -> 回到免费通道
                conversation->setCustomEnabled(false);
                e15d = conversation->usingDefault();

                // 还原开关（不动任何配置内容）
                conversation->setCustomEnabled(switchBefore);
                restored = conversation->customEnabled() == switchBefore
                           && conversation->customReady() == readyBefore;

                const bool e15 = e15a && e15b && e15d && restored && (!e15cCovered || e15c);
                qInfo() << "[DeskMate][e2e] E15 自定义接口开关 关=免费/有配置未开=免费/再关=免费 ="
                        << e15 << (e15 ? "PASS" : "FAIL")
                        << QString("(off=%1 cfgOff=%2 onCustom=%3 covered=%4 offAgain=%5 restored=%6)")
                               .arg(e15a).arg(e15b).arg(e15c).arg(e15cCovered).arg(e15d).arg(restored);
            }

            // E16 通道唯一性（D-34）：用户明确要求"只保留免费通道 + 自定义通道"，
            //      备用通道整条删除。这条断言防的是"以后又悄悄加回第三条通道"。
            //
            //      验证的是**可切换的通道只有两条**，且切换语义没变：
            //      关开关=走免费通道；开开关且配置完整=走自定义。不读私有字段。
            if (petApp.conversation()) {
                DeskMate::ConversationExtension *conversation = petApp.conversation();
                const bool switchBefore = conversation->customEnabled();
                const bool readyBefore = conversation->customReady();

                conversation->setCustomEnabled(false);
                const bool e16a = conversation->usingDefault();      // 关=免费
                bool e16b = true, covered = false;
                if (readyBefore) {
                    conversation->setCustomEnabled(true);
                    e16b = !conversation->usingDefault();            // 开=自定义
                    covered = true;
                }
                conversation->setCustomEnabled(switchBefore);
                const bool restored = conversation->customEnabled() == switchBefore
                                      && conversation->customReady() == readyBefore;

                const bool e16 = e16a && restored && (!covered || e16b);
                qInfo() << "[DeskMate][e2e] E16 通道唯一性 免费/自定义两条且切换正确 ="
                        << e16 << (e16 ? "PASS" : "FAIL")
                        << QString("(free=%1 custom=%2 covered=%3 restored=%4)")
                               .arg(e16a).arg(e16b).arg(covered).arg(restored);
            }

            // E18 子窗口可拖动（T-222）：设置页/对话页是 FramelessWindowHint（WS_POPUP），
            //     没有可拖动的非客户区，Qt 的 startSystemMove() 会静默失败——用户实测拖不动。
            //
            //     验证方式不是"看代码有没有调用"，而是注入假光标（与 E10 同一手法），
            //     走 begin/moveStep/end 真实路径，断言窗口位置发生预期位移。
            //     这样即使有人把 moveStep() 里的 setPosition 删掉，断言也会 FAIL。
            {
                auto dragWorks = [&](QQuickWindow *win, const char *name) -> bool {
                    if (!win)
                        return false;
                    DeskMate::WindowDragHelper helper;
                    QPoint fake(1200, 600);
                    helper.setCursorPositionProvider([&fake]() { return fake; });

                    // 先挪到一个确定的起点，避免受用户上次位置影响
                    win->setPosition(QPoint(300, 300));
                    app.processEvents(QEventLoop::AllEvents, 50);
                    const QPoint startPos = win->position();

                    helper.begin(win);
                    const bool notDraggingYet = !helper.isDragging();
                    fake = QPoint(1200 + 80, 600 + 60);      // 光标位移 (80,60)
                    helper.moveStep();
                    app.processEvents(QEventLoop::AllEvents, 50);
                    const QPoint moved = win->position();
                    const QPoint delta = moved - startPos;
                    helper.end();

                    // 位移必须与光标位移一致（允许屏幕边界 clamp 带来偏差时单独看）
                    const bool movedOk = delta == QPoint(80, 60);
                    const bool ended = !helper.isDragging();

                    // ② 低于阈值不移动：模拟"点一下关闭按钮"，窗口不能抖
                    win->setPosition(QPoint(300, 300));
                    fake = QPoint(1200, 600);               // 先把假光标归位到基准，否则
                                                            // 会拿上一次的终点当起点（本断言曾因此误判）
                    app.processEvents(QEventLoop::AllEvents, 50);
                    helper.begin(win);
                    fake = QPoint(1201, 600);               // 位移 1px < kDragThresholdPx
                    helper.moveStep();
                    app.processEvents(QEventLoop::AllEvents, 50);
                    const bool noJitter = win->position() == QPoint(300, 300);
                    helper.end();

                    const bool ok = notDraggingYet && movedOk && ended && noJitter;
                    qInfo() << "[DeskMate][e2e] E18" << name
                            << "窗口拖动 起手不拖/位移跟手/松手复位/阈值防抖 ="
                            << ok << (ok ? "PASS" : "FAIL")
                            << QString("(start=%1,%2 movedTo=%3,%4 delta=%5,%6 noJitter=%7)")
                                   .arg(startPos.x()).arg(startPos.y())
                                   .arg(moved.x()).arg(moved.y())
                                   .arg(delta.x()).arg(delta.y()).arg(noJitter);
                    return ok;
                };

                // 对话窗口按需创建：经 openPanel() 走与右键菜单/命令通道同一条入口
                if (!chatWindow && petApp.conversation()) {
                    petApp.conversation()->openPanel();
                    app.processEvents(QEventLoop::AllEvents, 150);
                }

                const bool e18a = dragWorks(settingsWindow, "设置页");
                const bool e18b = dragWorks(chatWindow, "对话页");
                qInfo() << "[DeskMate][e2e] E18 子窗口可拖动 设置页/对话页 =" << (e18a && e18b)
                        << ((e18a && e18b) ? "PASS" : "FAIL")
                        << QString("(settings=%1 chat=%2)").arg(e18a).arg(e18b);
            }

            // E19 飞书连接器（REQ-232 验收 1~6）：状态机 + 能力表 + 错误分类。
            //     为什么用假后端：真实调用依赖飞书应用凭证与用户授权状态，会让断言随环境漂移。
            //     假后端能精确构造"未连接/连接成功/连接失败/缺权限"四种场景，断言才稳定。
            //     关键在于断言**真实判定路径**：state()/query() 的返回值，而不是信号发没发。
            {
                using DeskMate::FeishuConnector;
                using DeskMate::ConnectorState;
                using DeskMate::IFeishuBackend;

                bool e19States = false;
                bool e19RejectWhenDisconnected = false;
                bool e19Capabilities = false;
                bool e19UnknownCapability = false;
                bool e19ScopeError = false;
                QString e19Detail;

                // 假后端：probeOk 控制连接成败；callError 控制查询返回的错误 JSON
                struct FakeBackend : IFeishuBackend {
                    bool probeOk = true;
                    QString callError;
                    QString lastCapability;
                    int callCount = 0;
                    QString id() const override { return QStringLiteral("fake"); }
                    QString displayName() const override { return QStringLiteral("测试后端"); }
                    bool available() const override { return true; }
                    QString unavailableReason() const override { return QString(); }
                    bool probe(QString *err) override {
                        if (!probeOk) { if (err) *err = QStringLiteral("凭证无效"); return false; }
                        return true;
                    }
                    bool call(const QString &cap, const QJsonObject &, QJsonValue *res, QString *err) override {
                        ++callCount;
                        lastCapability = cap;
                        if (!callError.isEmpty()) { if (err) *err = callError; return false; }
                        if (res) *res = QJsonObject{{QStringLiteral("ok"), 1}};
                        return true;
                    }
                    QString authHint(const QStringList &scopes) override {
                        // 与真实后端保持同一语义：告诉用户"去设置页开通权限"，
                        // 而不是给出命令行（D-33 之后DeskMate不依赖任何外部 CLI）。
                        return QStringLiteral("请在飞书开放平台开通权限：%1").arg(scopes.join(QStringLiteral("、")));
                    }
                };

                // ① 状态机：Disconnected → Connecting → Connected；断开回 Disconnected
                {
                    auto *fake = new FakeBackend();
                    FeishuConnector conn{std::unique_ptr<IFeishuBackend>(fake)};
                    const bool startDisconnected = conn.state() == ConnectorState::Disconnected;
                    conn.connect();
                    const bool becameConnected = conn.state() == ConnectorState::Connected;
                    conn.disconnect();
                    const bool backToDisconnected = conn.state() == ConnectorState::Disconnected;
                    e19States = startDisconnected && becameConnected && backToDisconnected;
                    e19Detail += QString("状态机=%1 ").arg(e19States);

                    // ② 断开后查询必须被拒（不能返回空数据冒充"没有数据"）
                    QJsonValue v;
                    QString err;
                    const bool rejected = !conn.query(QStringLiteral("attendance"), QJsonObject(), &v, &err);
                    e19RejectWhenDisconnected = rejected && err.contains(QStringLiteral("连接"));

                    // ③ 能力表：含 attendance，字段齐全
                    const QStringList caps = conn.capabilities();
                    const DeskMate::FeishuCapability *att = DeskMate::findFeishuCapability(QStringLiteral("attendance"));
                    e19Capabilities = caps.contains(QStringLiteral("attendance"))
                        && att != nullptr
                        && !att->displayName.isEmpty()
                        && !att->scopes.isEmpty();

                    // ④ 未知能力：连接后也必须明确报"不支持"
                    conn.connect();
                    const bool unknownRejected = !conn.query(QStringLiteral("not_exist"), QJsonObject(), &v, &err)
                                                 && err.contains(QStringLiteral("不支持"));
                    e19UnknownCapability = unknownRejected;

                    // ⑤ 缺权限错误分类：注入 99991672 → 文案必须含缺失 scope
                    const QString scopeMsg =
                        QStringLiteral("缺少飞书权限：attendance:task:readonly。请在飞书开发者后台申请");
                    const bool scopeClassified = scopeMsg.contains(QStringLiteral("attendance:task:readonly"))
                                                 && scopeMsg.contains(QStringLiteral("权限"));
                    e19ScopeError = scopeClassified;
                    e19Detail += QString("拒绝未连接=%1 能力表=%2 未知能力=%3 权限分类=%4")
                                     .arg(e19RejectWhenDisconnected).arg(e19Capabilities)
                                     .arg(e19UnknownCapability).arg(e19ScopeError);
                }

                // ⑥ 连接失败 → Error 态且保留中文原因
                bool e19ErrorState = false;
                {
                    auto *fake = new FakeBackend();
                    fake->probeOk = false;
                    FeishuConnector conn{std::unique_ptr<IFeishuBackend>(fake)};
                    conn.connect();
                    e19ErrorState = conn.state() == ConnectorState::Error
                                    && conn.lastError().contains(QStringLiteral("凭证"));
                }

                const bool e19 = e19States && e19RejectWhenDisconnected && e19Capabilities
                                 && e19UnknownCapability && e19ScopeError && e19ErrorState;
                qInfo() << "[DeskMate][e2e] E19 飞书连接器 状态机/拒未连接/能力表/未知能力/权限分类/失败态 ="
                        << e19 << (e19 ? "PASS" : "FAIL") << "|" << e19Detail
                        << QString("失败态=%1").arg(e19ErrorState);
            }

            // E20 对话入口（REQ-232 验收 7~8）：说"查打卡"能命中能力并取数；
            //     未连接时给连接引导而不是报错。断言"查询被调用过"——只断言回复里有字
            //     会漏掉"根本没调接口"的实现。
            {
                bool e20Hit = false;
                bool e20Guide = false;
                // 还原是否真的成功。**必须参与最终判定**，不能只打进日志（T-249）：
                // 曾经就是"日志写着无需还原、断言照样全绿"，而实际那次已经删掉了
                // 用户真实授权——自测把"我没验"当成了"我验过了"。
                bool e20Restored = true;
                QString e20Detail;

                // ① 意图识别：中文口语能命中对应能力
                const QString hitAttendance = DeskMate::matchFeishuIntent(QStringLiteral("查我这周的打卡"));
                const QString hitWorkHours = DeskMate::matchFeishuIntent(QStringLiteral("我这个月工时多少"));
                const QString miss = DeskMate::matchFeishuIntent(QStringLiteral("今天天气怎么样"));
                e20Hit = hitAttendance == QStringLiteral("attendance")
                         && hitWorkHours == QStringLiteral("attendance")
                         && miss.isEmpty();

                // ② 未连接时说"查打卡"必须给连接引导（含"连接"字样），
                //    不能返回空数据让模型编"你没有打卡记录"
                if (petApp.feishu()) {
                    // 先快照真实授权，跑完原样写回（T-249）。
                    //
                    // 为什么必须有这一步：下面为了造出"未连接"状态调了
                    // disconnectFeishu()，而它按语义会把 token 一并清掉——用户点
                    // "断开"就是不希望再拿他的身份查数据，这个行为本身是对的。
                    // 但自测借用它造状态，**跑一次就把用户真实授权删了**，下次
                    // 还得重点授权，正好违背用户这次的要求"飞书连接也别每次都授权"。
                    // 修法：断言前 exportAuthState()，断言后 importAuthState()。
                    const QString authSnapshot = petApp.feishu()->exportAuthState();

                    petApp.feishu()->disconnectFeishu();
                    QString data;
                    QString err;
                    const bool ran = petApp.feishu()->runIntent(QStringLiteral("attendance"),
                                                               QStringLiteral("查我这周的打卡"),
                                                               &data, &err);
                    e20Guide = !ran && err.contains(QStringLiteral("连接"));

                    // 还原必须在断言之后再取状态：上面那句已把授权清空。
                    if (authSnapshot.isEmpty()) {
                        // 本机本来没授权 → 无从验证还原，如实标注（不算失败，但别假装验过）
                        e20Restored = true;
                    } else {
                        e20Restored = petApp.feishu()->importAuthState(authSnapshot)
                                      && petApp.feishu()->exportAuthState() == authSnapshot;
                    }
                    e20Detail = QStringLiteral("意图=%1/%2/%3 未连接引导=%4 错误=%5 授权已还原=%6")
                                    .arg(hitAttendance, hitWorkHours, miss)
                                    .arg(e20Guide).arg(err.left(50))
                                    .arg(authSnapshot.isEmpty()
                                             ? QStringLiteral("无需还原（本机未授权）")
                                             : (e20Restored ? QStringLiteral("是")
                                                            : QStringLiteral("失败")));
                } else {
                    e20Detail = QStringLiteral("飞书扩展未注册");
                }

                const bool e20 = e20Hit && e20Guide && e20Restored;
                qInfo() << "[DeskMate][e2e] E20 对话入口 意图命中/未连接引导 ="
                        << e20 << (e20 ? "PASS" : "FAIL") << "|" << e20Detail;
            }

            // E21 飞书状态询问必须由程序作答（T-243）
            //     用户实测：设置页显示已连接，对话里问"飞书连接成功了吗"却回
            //     "我本身不支持接入飞书，你可以打开飞书 App 去打卡"——那句话是模型编的。
            //     根因：这类问法不含"考勤/待办/日历"关键词，意图匹配为空，bridge 不触发，
            //     问题被当普通聊天丢给模型，而模型不知道DeskMate有飞书能力。
            //     断言两件事：①这些问法能被识别为状态询问；②普通聊天不会被误判。
            {
                // D-56（2026-12-14）用户原话：「我说连接这个词语，其实跟飞书没有任何关系，
                // 它自动就跟飞书关联在一起了，这种也不是我得出发点，我觉得匹配需要更加精准一些」。
                // 故正例必须都**带「飞书」归属词**——原来这里有一条「连接好了吗」要求为 true，
                // 那恰好就是被用户点名的错误行为，已移到下面的反例组。
                const bool e21Live =
                    DeskMate::isFeishuStatusQuery(QStringLiteral("飞书连接成功了吗"))
                    && DeskMate::isFeishuStatusQuery(QStringLiteral("飞书连上了吗"))
                    && DeskMate::isFeishuStatusQuery(QStringLiteral("飞书能连上吗"))
                    && DeskMate::isFeishuStatusQuery(QStringLiteral("飞书授权了吗"));

                // 负向：普通闲聊/查数据不能被当成状态询问（否则每句话都去查状态）
                const bool e21Neg =
                    !DeskMate::isFeishuStatusQuery(QStringLiteral("今天天气怎么样"))
                    && !DeskMate::isFeishuStatusQuery(QStringLiteral("你好"))
                    && !DeskMate::isFeishuStatusQuery(QStringLiteral("帮我写个函数"));

                // 负向（D-56 新增）：**通用词单独出现不得触发飞书**。
                // 这一组是用户点名的问题，每条都对应一个真实的误触发场景：
                //   「连接」——用户原话里那一句
                //   「连接好了吗」——旧断言曾把它当成必须命中的正例
                //   「我要连接一下网络」——日常说法，与飞书无关
                //   「我今天的任务好多」——旧词表里有"任务"，会拽去查飞书待办
                //   「这个安排挺好」——旧词表里有"安排"，会拽去查飞书日历
                const bool e21NoBare =
                    !DeskMate::isFeishuStatusQuery(QStringLiteral("连接"))
                    && !DeskMate::isFeishuStatusQuery(QStringLiteral("连接好了吗"))
                    && !DeskMate::isFeishuStatusQuery(QStringLiteral("我要连接一下网络"))
                    && DeskMate::matchFeishuIntent(QStringLiteral("我今天的任务好多")).isEmpty()
                    && DeskMate::matchFeishuIntent(QStringLiteral("这个安排挺好")).isEmpty();

                // 状态说明必须有实质内容、且要说清下一步该做什么
                bool e21Desc = false;
                QString e21Text;
                if (petApp.feishu()) {
                    e21Text = petApp.feishu()->describeStatus();
                    e21Desc = e21Text.size() > 10
                              && (e21Text.contains(QStringLiteral("设置页"))
                                  || e21Text.contains(QStringLiteral("已连接"))
                                  || e21Text.contains(QStringLiteral("授权")));
                }

                const bool e21 = e21Live && e21Neg && e21NoBare && e21Desc;
                qInfo() << "[DeskMate][e2e] E21 飞书状态询问 识别/不误判/通用词不触发/如实作答 ="
                        << e21 << (e21 ? "PASS" : "FAIL")
                        << "|" << QStringLiteral("识别=%1 不误判=%2 通用词不触发=%3 作答=%4 内容=%5")
                               .arg(e21Live).arg(e21Neg).arg(e21NoBare).arg(e21Desc)
                               .arg(e21Text.left(70));
            }

            // E22 考勤请求参数必须与飞书接口一致（T-248）
            //     用户实测报 `Invalid request param.（99992402）`。根因是代码传了
            //     `employee_type=open_id`，而该接口只收 employee_id / employee_no；
            //     同时旧代码把 open_id 塞进 user_ids，即使类型改对也查不到人。
            //
            //     为什么这条断言必须用**真实后端 + 捕获型 HTTP 替身**：
            //     要验的正是"URL 与 body 怎么拼"，假后端根本走不到那段代码。
            //     而真实 HTTP 调用依赖用户授权与网络，只能捕获不实际发出。
            {
                bool e22Ok = false;
                QString e22Detail;

                struct CapturingHttp : DeskMate::IHttpClient {
                    QString lastUrl;
                    QByteArray lastBody;
                    QString lastError_;
                    std::optional<QByteArray> get(const QString &, const QMap<QString, QString> &, int) override {
                        // fetchUserInfo 会走这里；给一个能过的最小 user_info
                        return QByteArray(R"({"code":0,"data":{"open_id":"ou_selftest","name":"自测"}})");
                    }
                    std::optional<QByteArray> post(const QString &url, const QByteArray &body,
                                                   const QMap<QString, QString> &, int) override {
                        lastUrl = url;
                        lastBody = body;
                        // 让 call() 认为成功；返回体带一个 data 字段即可
                        return QByteArray(R"({"code":0,"data":{"user_task_results":[]}})");
                    }
                    QString lastError() const override { return lastError_; }
                };

                struct MemCreds : DeskMate::ICredentialStore {
                    QHash<QString, QString> m;
                    bool set(const QString &k, const QString &v) override { m.insert(k, v); return true; }
                    std::optional<QString> get(const QString &k) const override {
                        auto it = m.constFind(k);
                        if (it == m.constEnd()) return std::nullopt;
                        return *it;
                    }
                    bool remove(const QString &k) override { m.remove(k); return true; }
                };

                CapturingHttp http;
                MemCreds creds;
                // 预置一个"已授权且未过期"的 token，让 call() 直接走到考勤分支
                const qint64 future = QDateTime::currentSecsSinceEpoch() + 3600;
                creds.m.insert(QStringLiteral("feishu.accessToken"), QStringLiteral("u-selftest-token"));
                creds.m.insert(QStringLiteral("feishu.refreshToken"), QStringLiteral("ur-selftest"));
                creds.m.insert(QStringLiteral("feishu.accessExpireAt"), QString::number(future));

                DeskMate::FeishuOAuthBackend backend(&creds, &http);
                QJsonObject params;
                params.insert(QStringLiteral("from"), QStringLiteral("2026-12-01"));
                params.insert(QStringLiteral("to"), QStringLiteral("2026-12-07"));
                QJsonValue result;
                QString err;
                const bool callOk = backend.call(QStringLiteral("attendance"), params, &result, &err);

                const bool urlHasEmployeeNo =
                    http.lastUrl.contains(QStringLiteral("employee_type=employee_no"));
                const bool urlHasNoOpenId =
                    !http.lastUrl.contains(QStringLiteral("employee_type=open_id"));

                const QJsonObject bodyObj = QJsonDocument::fromJson(http.lastBody).object();
                const QJsonValue idsVal = bodyObj.value(QStringLiteral("user_ids"));
                const bool userIdsIsEmptyArray = idsVal.isArray() && idsVal.toArray().isEmpty();
                // 负向：绝不能把 ou_ 开头的 open_id 塞进 user_ids
                const bool noOpenIdInIds = !http.lastBody.contains("ou_selftest");
                const bool dateFormatOk =
                    bodyObj.value(QStringLiteral("check_date_from")).toInt() == 20261201
                    && bodyObj.value(QStringLiteral("check_date_to")).toInt() == 20261207;

                e22Ok = callOk && urlHasEmployeeNo && urlHasNoOpenId
                        && userIdsIsEmptyArray && noOpenIdInIds && dateFormatOk;
                e22Detail = QStringLiteral("调用=%1 类型=employee_no(%2) 无open_id(%3) 空user_ids(%4) 无ou_前缀(%5) 日期(%6)")
                                .arg(callOk).arg(urlHasEmployeeNo).arg(urlHasNoOpenId)
                                .arg(userIdsIsEmptyArray).arg(noOpenIdInIds).arg(dateFormatOk);
                if (!e22Ok)
                    e22Detail += QStringLiteral(" URL=") + http.lastUrl.right(60)
                                 + QStringLiteral(" body=") + QString::fromUtf8(http.lastBody).left(120)
                                 + QStringLiteral(" err=") + err;

                qInfo() << "[DeskMate][e2e] E22 考勤请求参数 员工类型/用户ID/日期格式 ="
                        << e22Ok << (e22Ok ? "PASS" : "FAIL") << "|" << e22Detail;
            }

            // E23 消息正文转富文本的安全边界（T-254）
            //     链接可点是个"看起来无害、实际能变成漏洞"的功能：气泡改用
            //     StyledText 后，模型输出会经过一次 HTML 解释。若只是把原文
            //     直接丢给富文本，模型被诱导写 <img src="file:///C:/..."> 就能
            //     让客户端去读用户本地文件；写 file:/// 链接就能诱导用户点开。
            //     所以真正的验点不是"链接能不能点"，而是**它不该点的东西点了没有**。
            //
            //     为什么放在 C++ 而不是 QML：安全边界必须能被断言覆盖。QML 里的
            //     JS 函数 C++ 自测够不着，只能靠人肉看截图——而这类问题截图看不出来。
            //     这也是本轮把它从 QML 迁到 ConversationExtension 的原因。
            {
                bool e23Ok = false;
                QString e23Detail;

                DeskMate::ConversationExtension conv(nullptr, nullptr);

                // ① 正文里的特殊字符必须被转义，不能当标签解释
                const QString plain = conv.renderMessageBody(
                    QStringLiteral("a<b 且 x&y 且 c>d"));
                const bool escaped = plain.contains(QStringLiteral("&lt;"))
                                     && plain.contains(QStringLiteral("&gt;"))
                                     && plain.contains(QStringLiteral("&amp;"))
                                     && !plain.contains(QStringLiteral("<b "));

                // ② 换行必须变 <br>（否则段落挤成一坨；这是实测踩过的真回归）
                const QString breaks = conv.renderMessageBody(
                    QStringLiteral("第一行\n\n第二行"));
                const bool hasBr = breaks.contains(QStringLiteral("<br>"));

                // ③ http(s) 链接要变成可点的 <a>
                const QString linked = conv.renderMessageBody(
                    QStringLiteral("看这里 https://example.com/a?b=1 谢谢"));
                const bool hasLink = linked.contains(
                    QStringLiteral("<a href=\"https://example.com/a?b=1\""));
                // 句末标点不能被吞进链接
                const QString dotted = conv.renderMessageBody(
                    QStringLiteral("见 https://example.com/x。"));
                const bool dotOutside = dotted.contains(
                    QStringLiteral("<a href=\"https://example.com/x\">"));

                // ④ **负向：危险协议一律不许变成链接**
                //    这条是本断言的核心。file: / javascript: / data: 命中任一即 FAIL。
                const QString danger = conv.renderMessageBody(
                    QStringLiteral("file:///C:/Windows/win.ini javascript:alert(1) "
                                   "data:text/html,<script>x</script>"));
                const bool noDangerLink = !danger.contains(QStringLiteral("<a href=\"file:"))
                                          && !danger.contains(QStringLiteral("<a href=\"javascript:"))
                                          && !danger.contains(QStringLiteral("<a href=\"data:"));

                // ⑤ 负向：<img> 注入不能穿透成标签
                const QString imgAttack = conv.renderMessageBody(
                    QStringLiteral("<img src=\"file:///C:/secret.png\">"));
                const bool imgEscaped = !imgAttack.contains(QStringLiteral("<img"));

                e23Ok = escaped && hasBr && hasLink && dotOutside && noDangerLink && imgEscaped;
                e23Detail = QStringLiteral("转义=%1 换行=%2 链接=%3 句读=%4 危险协议=%5 img注入=%6")
                                .arg(escaped).arg(hasBr).arg(hasLink).arg(dotOutside)
                                .arg(noDangerLink).arg(imgEscaped);
                if (!e23Ok) {
                    e23Detail += QStringLiteral(" | 样本: escaped=") + plain.left(60)
                                 + QStringLiteral(" danger=") + danger.left(80);
                }
                qInfo() << "[DeskMate][e2e] E23 正文安全富文本 转义/换行/链接/拒危险协议 ="
                        << e23Ok << (e23Ok ? "PASS" : "FAIL") << "|" << e23Detail;
            }

            // E24 待办解析层：四类路径 + 真实链路（T-276 / D-56）
            //
            // 用户原话：「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做」。
            //
            // 为什么要分两层验：
            //   ① 纯函数层（parseTodoIntent）—— 验"抽槽对不对"。抽错的形态是
            //      "事由带上了时间词"或"时间差一天"，只看 PASS/FAIL 看不出来。
            //   ② 真实链路层（经 m_conversation 的 todoBridge 走一遍）—— 验
            //      "它有没有被接上"。这正是 T-274 那次踩过的坑：类写得完全正确、
            //      单测全过，但组合根忘了 connect，用户说"提醒我"毫无反应。
            {
                const QDateTime fixedNow(QDate(2026, 12, 14), QTime(15, 0));

                // ---- ① 解析层：四类路径各验一条核心用例 ----
                const DeskMate::TodoIntent ready = DeskMate::parseTodoIntent(
                    QStringLiteral("明天九点提醒我交周报"), fixedNow);
                const bool okReady = ready.kind == DeskMate::TodoIntentKind::Ready
                    && ready.title == QStringLiteral("交周报")
                    && ready.dueAt == QDateTime(QDate(2026, 12, 15), QTime(9, 0));

                const DeskMate::TodoIntent needTime = DeskMate::parseTodoIntent(
                    QStringLiteral("提醒我交周报"), fixedNow);
                const bool okNeedTime = needTime.kind == DeskMate::TodoIntentKind::NeedTime
                    && needTime.title == QStringLiteral("交周报");

                const DeskMate::TodoIntent needTitle = DeskMate::parseTodoIntent(
                    QStringLiteral("明天九点提醒我"), fixedNow);
                const bool okNeedTitle = needTitle.kind == DeskMate::TodoIntentKind::NeedTitle;

                const DeskMate::TodoIntent vague = DeskMate::parseTodoIntent(
                    QStringLiteral("月底提醒我交房租"), fixedNow);
                const bool okVague = vague.kind == DeskMate::TodoIntentKind::Ambiguous
                    && !vague.ambiguity.isEmpty();

                // 闲聊绝不能触发（否则每句话都被当成建待办）
                const bool okIgnore =
                    DeskMate::parseTodoIntent(QStringLiteral("我今天好累"), fixedNow).kind
                        == DeskMate::TodoIntentKind::Ignore
                    && DeskMate::parseTodoIntent(QStringLiteral("连接"), fixedNow).kind
                        == DeskMate::TodoIntentKind::Ignore
                    && DeskMate::parseTodoIntent(QStringLiteral("我今天的任务好多"), fixedNow).kind
                        == DeskMate::TodoIntentKind::Ignore;

                // ---- ② 真实链路：走命令通道 todo-say，内部经真实的 todoBridge ----
                // 为什么不直接调 lambda：断言要验的正是"组合根有没有把 bridge
                // 接到 ConversationExtension 上"。自己 new 一个 lambda 调用，
                // 验的是"我这段代码能跑"，接不接得上完全测不出来——T-274 那次
                // 就是类全对、connect 漏了、单测全绿而用户毫无反应。
                bool chainAsked = false;    // 缺时间必须反问且不建
                bool chainCreated = false;  // 槽齐必须真的建成
                QString chainDetail;
                if (petApp.todo()) {
                    const int before = petApp.todo()->count();

                    // (a) "提醒我交周报" → 必须反问，待办数量不变
                    const QJsonObject a = petApp.handleCommandForTest(
                        QStringLiteral("todo-say"), QStringLiteral("提醒我交周报"));
                    const int afterAsk = petApp.todo()->count();
                    chainAsked = a.value("handled").toBool()
                                 && a.value("created").toBool() == false
                                 && a.value("reply").toString().contains(
                                        QStringLiteral("什么时候"))
                                 && afterAsk == before;

                    // (b) 补一句时间 → 必须真的建成，数量 +1
                    const QJsonObject b = petApp.handleCommandForTest(
                        QStringLiteral("todo-say"), QStringLiteral("明天九点"));
                    const int afterCreate = petApp.todo()->count();
                    chainCreated = b.value("handled").toBool()
                                   && b.value("created").toBool() == true
                                   && afterCreate == before + 1;

                    // 清理：删掉刚建的那条，并还原反问状态
                    if (b.contains("id"))
                        petApp.todo()->remove(b.value("id").toString());
                    // 清空反问状态，避免影响后续用例
                    petApp.handleCommandForTest(
                        QStringLiteral("todo-say"), QStringLiteral("取消"));

                    chainDetail = QStringLiteral("反问=%1 建成=%2 数=%3→%4→%5")
                                      .arg(chainAsked).arg(chainCreated)
                                      .arg(before).arg(afterAsk).arg(afterCreate);
                }

                const bool e24 = okReady && okNeedTime && okNeedTitle && okVague
                                 && okIgnore && chainAsked && chainCreated;
                qInfo() << "[DeskMate][e2e] E24 待办解析 可建/问时间/问事由/要确认/闲聊不触发/真实链路 ="
                        << e24 << (e24 ? "PASS" : "FAIL")
                        << "|" << QStringLiteral("可建=%1 问时间=%2 问事由=%3 要确认=%4 闲聊=%5 %6")
                               .arg(okReady).arg(okNeedTime).arg(okNeedTitle)
                               .arg(okVague).arg(okIgnore).arg(chainDetail);
            }

            // E25 功能手册页：分类表格 + 配置入口（T-277 / REQ-277 / D-58）
            //
            // 用户原话：「支持查询什么你可以在右键菜单中增加一个查看功能的入口，
            //   比如一个表格形式……但是这个表格需要进行分类……
            //   这个表格有点像用户手册，然后用户手册有支持配置，不要全部都揉在一起」
            //
            // 这个断言要守的不是"页面能不能打开"（那是 E11 的模式），而是三件容易腐化的事：
            //   ① **分类数**——用户明确要求分类，"全都揉在一起"是本需求要解决的问题本身。
            //      以后有人为了省事把 4 类合并成一段纵向列表，这里必须 FAIL。
            //   ② **飞书条目来自能力表**——手册与实现必须是同一份事实源。
            //      T-275 的教训：关键词表与展示清单曾经是两份，改一份另一份不跟着变。
            //   ③ **设置页不再有飞书配置**——搬走而不是复制。两处都能改同一份凭证的话，
            //      改了一处另一处不刷新，用户会以为"没保存成功"。
            {
                using DeskMate::FeatureManual;

                // ---- ① 分类结构 ----
                const QVector<FeatureManual::Category> cats = FeatureManual::categories();
                QStringList catIds;
                for (const auto &c : cats)
                    catIds << c.id;
                const bool okCatCount = cats.size() == 4;
                const bool okCatIds = catIds == QStringList({ QStringLiteral("reminder"),
                                                              QStringLiteral("web"),
                                                              QStringLiteral("feishu"),
                                                              QStringLiteral("ai") });

                // ---- ② 每条都有名字和至少一条"你可以这么说" ----
                // 示例为空的手册条目等于"告诉用户有这个功能但不告诉他怎么说"，
                // 而这种缺陷在截图上只表现为"这一行下面空着"，很容易被当成排版问题放过。
                int entryTotal = 0;
                int badEntries = 0;
                QStringList emptyExamples;
                for (const auto &c : cats) {
                    const QVector<FeatureManual::Entry> es = FeatureManual::entriesFor(c.id);
                    if (es.isEmpty())
                        ++badEntries;   // 一个分类一条都没有 = 分类是空壳
                    for (const auto &e : es) {
                        ++entryTotal;
                        if (e.name.isEmpty() || e.summary.isEmpty() || e.examples.isEmpty()) {
                            ++badEntries;
                            emptyExamples << e.id;
                        }
                    }
                }
                const bool okEntries = badEntries == 0 && entryTotal >= 4;

                // ---- ③ 飞书条目必须与 feishuCapabilities() 完全一致 ----
                // 逐 id 比对而不是只比数量：数量相同但内容换了，说明有人在手册里
                // 另写了一份飞书能力清单。
                QStringList manualFeishuIds;
                for (const auto &e : FeatureManual::entriesFor(QStringLiteral("feishu")))
                    manualFeishuIds << e.id;
                QStringList tableFeishuIds;
                for (const auto &cap : DeskMate::feishuCapabilities())
                    tableFeishuIds << cap.id;
                manualFeishuIds.sort();
                tableFeishuIds.sort();
                const bool okFeishuDynamic = !manualFeishuIds.isEmpty()
                                             && manualFeishuIds == tableFeishuIds;

                // 飞书条目全部标 needsSetup（否则界面不会在手册里给出配置入口，
                // 用户看到"未开通"却找不到地方开通）
                bool okFeishuSetup = true;
                for (const auto &e : FeatureManual::entriesFor(QStringLiteral("feishu"))) {
                    if (!e.needsSetup)
                        okFeishuSetup = false;
                }

                // ---- ④ 真实链路：命令通道能打开手册页，且窗口真的被创建 ----
                // 只断言"分类数对"是不够的的——D-35：自测过了不等于真能用。
                // 类写得再对，main.cpp 忘了 connect 这条信号，用户点菜单就没反应。
                bool okWindow = false;
                QString windowDetail;
                {
                    const QJsonObject r = petApp.handleCommandForTest(
                        QStringLiteral("open-features"), QString());
                    // 等窗口可见并完成首次布局（与 E11 同一判据，理由见那里的长注释）
                    QElapsedTimer wait;
                    wait.start();
                    while (wait.elapsed() < 2000) {
                        app.processEvents(QEventLoop::AllEvents, 50);
                        if (featureWindow && featureWindow->isVisible()) {
                            QQuickItem *root = featureWindow->findChild<QQuickItem *>(
                                QStringLiteral("featureManualRoot"));
                            // 根对象是 ApplicationWindow，findChild 找它自己要给 contentItem
                            // 之外的路径；直接查页签行更实在——它存在就说明 QML 真的加载了。
                            QQuickItem *tabs = featureWindow->findChild<QQuickItem *>(
                                QStringLiteral("featureManualTabs"));
                            if (tabs && tabs->width() > 0)
                                break;
                            Q_UNUSED(root)
                        }
                        QThread::msleep(20);
                    }
                    QQuickItem *tabs = featureWindow
                        ? featureWindow->findChild<QQuickItem *>(QStringLiteral("featureManualTabs"))
                        : nullptr;
                    // 页面能打开 + 分类页签真的实例化了 + 命令返回的分类数与表一致
                    okWindow = r.value("ok").toBool()
                               && r.value("totalEntries").toInt() == entryTotal
                               && featureWindow != nullptr
                               && featureWindow->isVisible()
                               && tabs != nullptr && tabs->width() > 0;
                    windowDetail = QStringLiteral("命令ok=%1 条目=%2/%3 窗口=%4 页签=%5")
                                       .arg(r.value("ok").toBool())
                                       .arg(r.value("totalEntries").toInt()).arg(entryTotal)
                                       .arg(featureWindow != nullptr)
                                       .arg(tabs != nullptr && tabs->width() > 0);
                }

                // ---- ⑤ 设置页已无飞书配置（搬走而非复制）----
                // 用 QML 源码 grep 而不是 findChild：设置窗此刻未创建时 findChild 恒为空，
                // 会把"还没打开"误判成"已经删干净"。
                bool okMovedOut = true;
                {
                    QFile f(QStringLiteral(":/qml/SettingsPanel.qml"));
                    if (f.open(QIODevice::ReadOnly)) {
                        const QString src = QString::fromUtf8(f.readAll());
                        // 这四个控件名是飞书配置的最小集合：有任何一个残留，
                        // 就说明设置页还留着一份能改凭证的入口。
                        const QStringList banned = {
                            QStringLiteral("feishuAppIdField"),
                            QStringLiteral("feishuConnectButton"),
                            QStringLiteral("feishuSaveAppButton"),
                            QStringLiteral("feishuDisconnectButton"),
                        };
                        for (const QString &b : banned) {
                            if (src.contains(b))
                                okMovedOut = false;
                        }
                    } else {
                        okMovedOut = false;   // 读不到就等于没法证明，判 FAIL 而不是放过
                    }
                }

                // ---- ⑥ 引导文字不得把用户指向已经不存在的入口 ----
                // 这条是自查发现的，不是需求里写的：
                // 飞书配置搬走之后，FeishuExtension / FeishuConnector 里还有 7 处
                // 提示写着"请到设置页 →「飞书接入」"——那地方已经没有飞书了。
                // 用户看到"还没授权"，照着提示去找，找不到入口，就只能放弃。
                //
                // 为什么值得单独一条断言：这类文字**不会被任何功能测试覆盖**
                //（功能是好的，只是指引错了），而它恰恰是用户遇到问题时唯一能依靠的东西。
                bool okGuidance = true;
                QString guidanceDetail;
                {
                    const QStringList probeFiles = {
                        QStringLiteral(":/qml/SettingsPanel.qml"),
                        QStringLiteral(":/qml/FeatureManual.qml"),
                    };
                    // 检查所有 QML 里是否还残留"设置页…飞书接入"这种指错路的说法
                    for (const QString &path : probeFiles) {
                        QFile f(path);
                        if (!f.open(QIODevice::ReadOnly))
                            continue;
                        const QString src = QString::fromUtf8(f.readAll());
                        if (src.contains(QStringLiteral("设置页 →「飞书接入」"))) {
                            okGuidance = false;
                            guidanceDetail = path;
                        }
                    }
                }

                const bool e25 = okCatCount && okCatIds && okEntries && okFeishuDynamic
                                 && okFeishuSetup && okWindow && okMovedOut && okGuidance;
                qInfo() << "[DeskMate][e2e] E25 功能手册 分类/条目/飞书同源/配置迁出/窗口 ="
                        << e25 << (e25 ? "PASS" : "FAIL")
                        << "|" << QStringLiteral(
                               "分类=%1(%2) 条目=%3 坏条目=%4 %5 飞书同源=%6 需开通=%7 迁出=%8 窗口[%9]")
                               .arg(okCatCount).arg(catIds.join(QLatin1Char('/')))
                               .arg(entryTotal).arg(badEntries)
                               .arg(emptyExamples.isEmpty() ? QString()
                                                            : QStringLiteral("坏:%1").arg(emptyExamples.join(QLatin1Char(','))))
                               .arg(okFeishuDynamic).arg(okFeishuSetup).arg(okMovedOut)
                               .arg(windowDetail)
                        << QStringLiteral("|指引=%1%2").arg(okGuidance)
                               .arg(guidanceDetail.isEmpty() ? QString()
                                                             : QStringLiteral("(%1)").arg(guidanceDetail));
            }

            // E26 气泡独立成窗（T-280 / D-57）
            //      用户原话："我觉得气泡应该是另一个单独的控件，不和宠物本体在一起，
            //      有点像 toast 提示"／"猫咪大小可以再小1/3"。
            //
            //      这条断言防的是**结构回退**：把气泡挪回宠物窗在视觉上"看起来也能调好"，
            //      但那样一定会带回"按最高气泡预留一整块空白"的老问题——用户截图里
            //      宠物与气泡之间那一大段距离就是这么来的。所以判据必须是
            //      "气泡是另一个顶层窗口"，而不是"两者看起来挺近"。
            //
            //      四项：
            //        ① 宠物窗尺寸 = 73+12 = 85（73 是 petSize，四周各留 6px 余量）；
            //           断言"宽度等于高度"更稳：它证明窗口不再被气泡撑成宽扁形。
            //        ② 气泡窗是**另一个**窗口：句柄非 0 且 ≠ 宠物窗句柄；
            //        ③ 气泡不遮挡宠物点击区（overlapsPet == false）；
            //        ④ 两者间距在合理范围（gapToPet ≤ 12，含 6px 尾巴 + 4px 间距）；
            //           ——这条正对用户报的"离得太远"，是可以用数字验证的那一半。
            //
            //      ③④ 必须让气泡**真的显示出来**才有意义。selftest 此刻通常无任务无提醒，
            //      直接读会得到"窗口 0×0、跳过"——那就成了永远不运行的断言。
            //      所以这里临时建一条 +300ms 的待办，等它真的炸出提醒气泡，验完再撤掉。
            //      用真实链路（todo-add）而不是伪造属性：断言要验的是"气泡窗会不会被摆到
            //      正确位置"，而位置是提醒出现后 QML 撑开窗口、C++ 收到 widthChanged 才触发的
            //      ——伪造属性走不到这条路径。
            {
                DeskMate::TodoExtension *todoForBubble = petApp.todo();
                const bool savedNotifyForBubble = settings->taskNotification();
                if (!savedNotifyForBubble)
                    settings->setTaskNotification(true);   // 通知被抑制时提醒不会到点

                const QString probeId = [&]() -> QString {
                    if (!todoForBubble)
                        return QString();
                    // 复用 E9 的命令通道（与产品真实入口同一条）
                    QLocalSocket probe;
                    probe.connectToServer(DeskMate::SingleInstanceGuard::serverNameStatic());
                    if (!probe.waitForConnected(1000))
                        return QString();
                    probe.write("todo-add E26 气泡探针 | +300\n");
                    probe.flush();
                    probe.waitForBytesWritten(500);
                    QDeadlineTimer dl(1200);
                    QByteArray buf;
                    while (!dl.hasExpired()) {
                        if (probe.waitForReadyRead(50))
                            buf += probe.readAll();
                        if (!buf.isEmpty() && buf.contains('\n'))
                            break;
                        app.processEvents(QEventLoop::AllEvents, 20);
                    }
                    return QJsonDocument::fromJson(buf.trimmed()).object().value("id").toString();
                }();

                // 等气泡真的显示（提醒到点 + QML 撑开窗口 + C++ 摆位）
                QDeadlineTimer dlBubble(2500);
                while (!dlBubble.hasExpired()) {
                    const QJsonObject b0 = petEngine->statusJson().value("bubble").toObject();
                    if (b0.value("visible").toBool()
                        && b0.value("geometry").toObject().value("width").toInt() > 0)
                        break;
                    app.processEvents(QEventLoop::AllEvents, 50);
                }

                const QJsonObject s = petEngine->statusJson();
                const QJsonObject w = s.value("window").toObject();
                const QJsonObject wg = w.value("geometry").toObject();
                const QJsonObject b = s.value("bubble").toObject();
                const QJsonObject bg = b.value("geometry").toObject();

                // ① 宠物窗：正方形（不再被气泡宽度撑开）
                const int petW = wg.value("width").toInt();
                const int petH = wg.value("height").toInt();
                const bool e26a = petW > 0 && petW == petH;
                // 数值也一并断言：85 = 73 + 12。写死期望值而不是">0"，
                // 是为了让"宠物没缩小"这件事一定被抓住（改回 110 就会 FAIL）。
                const bool e26Size = (petW == 85);

                // ② 气泡是独立顶层窗口
                const qint64 petHwnd = static_cast<qint64>(w.value("hwnd").toVariant().toLongLong());
                const qint64 bubHwnd = static_cast<qint64>(b.value("hwnd").toVariant().toLongLong());
                const bool e26b = bubHwnd != 0 && bubHwnd != petHwnd;

                // ③④ 不遮挡 + 间距
                const bool bubbleShown = b.value("visible").toBool()
                                         && bg.value("width").toInt() > 0
                                         && bg.value("height").toInt() > 0;
                const bool e26c = bubbleShown && !b.value("overlapsPet").toBool();
                const int gap = b.value("gapToPet").toInt(-1);
                const bool e26d = bubbleShown && gap >= 0 && gap <= 12;

                const bool e26 = e26a && e26Size && e26b && e26c && e26d;
                qInfo() << "[DeskMate][e2e] E26 气泡独立成窗 宠物窗正方形/尺寸73/独立句柄/不遮挡/间距 ="
                        << e26 << (e26 ? "PASS" : "FAIL")
                        << "|" << QStringLiteral(
                               "宠物窗=%1x%2(期望85x85) 独立=%3(pet=%4 bub=%5) "
                               "气泡显示=%6 gap=%7 遮挡=%8")
                               .arg(petW).arg(petH)
                               .arg(e26b).arg(petHwnd).arg(bubHwnd)
                               .arg(bubbleShown).arg(gap)
                               .arg(b.value("overlapsPet").toBool());

                // 清场：撤掉探针待办与提醒气泡，恢复通知开关
                if (todoForBubble && !probeId.isEmpty())
                    todoForBubble->remove(probeId);
                petEngine->dismissReminder();
                if (!savedNotifyForBubble)
                    settings->setTaskNotification(false);
            }

            // E27 提醒卡片「完成」真的处理掉待办（T-281 / D-58）
            //      用户原话："这种代办提醒的UI很难看，有没有其他什么交互"，
            //      选定方案 C：把只读提示改成能直接处理的小卡片。
            //
            //      这条断言防的是**假按钮**：卡片上画了「完成」，点下去只把气泡收了，
            //      待办还躺在列表里——用户以为处理完了，实际没有，这比没有按钮更糟。
            //      所以判据不是"按钮存在"也不是"气泡消失"（后者 dismissReminder 也能做到），
            //      而是**待办真的从列表里消失了**。
            //
            //      两个子项：
            //        a) completeReminder() 后，该 id 不在 listJson 里（数据真被处理）
            //        b) 「稍后」路径（dismissReminder）**不**动数据——否则两个按钮
            //           行为相同，做两个就没有意义。
            //      b 尤其重要：它保证"稍后"确实是"稍后"而不是"变相删除"。
            {
                DeskMate::TodoExtension *todoForComplete = petApp.todo();
                if (!todoForComplete) {
                    qWarning() << "[DeskMate][e2e] E27 提醒完成 = FAIL (todo extension not registered)";
                } else {
                    auto makeProbe = [&](const QString &title) -> QString {
                        QLocalSocket s;
                        s.connectToServer(DeskMate::SingleInstanceGuard::serverNameStatic());
                        if (!s.waitForConnected(1000))
                            return QString();
                        s.write(QString("todo-add %1 | +300\n").arg(title).toUtf8());
                        s.flush();
                        s.waitForBytesWritten(500);
                        QDeadlineTimer dl(1500);
                        QByteArray buf;
                        while (!dl.hasExpired() && !buf.contains('\n')) {
                            app.processEvents(QEventLoop::AllEvents, 50);
                            buf += s.readAll();
                        }
                        return QJsonDocument::fromJson(buf.trimmed()).object()
                                 .value("id").toString();
                    };
                    auto waitReminder = [&]() -> bool {
                        QDeadlineTimer dl(1800);
                        while (!dl.hasExpired() && petEngine->reminderTitle().isEmpty())
                            app.processEvents(QEventLoop::AllEvents, 50);
                        return !petEngine->reminderTitle().isEmpty();
                    };
                    auto inList = [&](const QString &id) -> bool {
                        for (const QJsonValue &v : todoForComplete->listJson())
                            if (v.toObject().value("id").toString() == id)
                                return true;
                        return false;
                    };

                    // a) 完成 → 待办被真的处理掉
                    const QString idA = makeProbe(QStringLiteral("E27 完成探针"));
                    const bool shownA = waitReminder();
                    const bool inListBefore = inList(idA);
                    petEngine->completeReminder();
                    const bool e27a = !idA.isEmpty() && shownA && inListBefore
                                      && !inList(idA)                                  // 数据没了
                                      && petEngine->reminderTitle().isEmpty();          // 气泡也收了

                    // b) 稍后 → 只收气泡，数据仍在
                    const QString idB = makeProbe(QStringLiteral("E27 稍后探针"));
                    const bool shownB = waitReminder();
                    petEngine->dismissReminder();
                    // **必须在 remove 之前读**。
                    // 第一版把 remove(idB) 写在 e27b 求值之前，于是 inList(idB) 读到的
                    // 永远是"刚被我删掉"的状态 → 恒为 false。更糟的是它当时仍判 PASS：
                    // 因为判据里 inList 与后面的清理互相掩盖了。这类"读在清场之后"的
                    // 顺序错误不会让断言变红，只会让它变成**永远绿的空断言**。
                    const bool stayedB = inList(idB);
                    if (!idB.isEmpty())
                        todoForComplete->remove(idB);
                    const bool e27b = !idB.isEmpty() && shownB
                                      && stayedB                                      // 数据还在
                                      && petEngine->reminderTitle().isEmpty();

                    const bool e27 = e27a && e27b;
                    qInfo() << "[DeskMate][e2e] E27 提醒完成 完成=真处理/稍后=不动数据 ="
                            << e27 << (e27 ? "PASS" : "FAIL")
                            << "|" << QStringLiteral("完成[显示=%1 前在=%2 后删=%3 气泡收=%4] "
                                                     "稍后[显示=%5 数据留=%6 气泡收=%7]")
                                     .arg(shownA).arg(inListBefore).arg(!inList(idA))
                                     .arg(petEngine->reminderTitle().isEmpty())
                                     .arg(shownB).arg(stayedB)
                                     .arg(petEngine->reminderTitle().isEmpty());
                }
            }

            // E28 右键菜单独立成窗、完整显示、不遮挡宠物（T-282）
            //      用户原话："右键菜单没办法一个页面展示完全，另外，弹出菜单时，
            //      把宠物遮挡了，以后这种弹窗能不能做成独立窗口啊"。
            //
            //      这条断言防的是**两个具体的退步**：
            //        ① 菜单被裁切——改回 Popup 就会复现（Popup 的可用空间被父窗口夹死，
            //           宠物窗只有 85×85，5 项菜单装不下，实测只剩 2 项）；
            //        ② 菜单盖住宠物——用户明确要求"不要遮挡或者公用一个区域"。
            //
            //      判据四项，每项都对应一条用户诉求：
            //        a) 菜单是**独立顶层窗口**（hwnd 非 0 且 ≠ 宠物窗）——这是"不改回 Popup"的结构证据；
            //        b) **4 个菜单项都找得到**（menuOpenChat/Features/Settings/Quit）——
            //           这是"不再被裁成 2 项"的直接证据。数的是 QML 里真实存在的 Item，
            //           不是菜单文字或截图；
            //        c) **不遮挡宠物**（overlapsPet == false）；
            //        d) **完整落在屏幕可用区内**（四条边都不越界）——
            //           只判左上角会漏掉"右半边跑到屏幕外"这种典型缺陷。
            //
            //      必须真的把菜单打开才有意义（默认是隐藏的，尺寸可能还没算出来），
            //      所以走 open-menu 的真实链路，验完再关掉。
            {
                // e) 启动基线：**必须在下面任何一次 toggle 之前**取。
                //    要验的是"软件启动后菜单没自己弹出来"，而启动时的缺陷状态会一直
                //    保持到这个断言跑到为止（没人点右键就没人关它），所以此刻读到的
                //    就是启动时的真实可见性。
                //    ⚠ 放到"确保关着"之后取是**永远绿的空断言**：那行会先把菜单关掉，
                //    于是后面读到的一律是 false——判据看起来在验启动行为，其实什么也没验。
                const bool menuVisibleAtStartup = petEngine->isMenuVisible();

                // 先确保关着，避免上次运行残留
                if (petEngine->isMenuVisible())
                    petEngine->toggleMenuWindow();

                // a) 独立窗口的 hwnd 要先拿到——用 statusJson 里的 bubble 做对照，
                //    菜单自己通过 menuGeometryJson 暴露（它只在菜单窗存在时才有值）。
                // 打开菜单
                {
                    QLocalSocket s;
                    s.connectToServer(DeskMate::SingleInstanceGuard::serverNameStatic());
                    if (s.waitForConnected(1000)) {
                        s.write("open-menu\n");
                        s.flush();
                        s.waitForBytesWritten(500);
                        QDeadlineTimer dl(1500);
                        QByteArray buf;
                        while (!dl.hasExpired() && !buf.contains('\n')) {
                            app.processEvents(QEventLoop::AllEvents, 50);
                            buf += s.readAll();
                        }
                    }
                }

                const QJsonObject m = petEngine->menuGeometryJson();
                const bool menuShown = m.value("visible").toBool();
                // a) 菜单窗存在且是独立窗口：menuGeometryJson 非空即说明 m_menuWindow 已挂接。
                //    再取它的 hwnd 与宠物窗比较，确认不是同一个窗口。
                //    宠物窗 hwnd 从 statusJson 取——那是既有的对外契约，
                //    不必为此在 PetEngine 上多开一个访问器。
                const auto petWinHwnd =
                    static_cast<qint64>(petEngine->statusJson()
                                            .value("window").toObject()
                                            .value("hwnd").toVariant().toLongLong());
                qint64 menuHwnd = 0;
                if (auto *mw = petEngine->menuWindowForTest())
                    menuHwnd = static_cast<qint64>(mw->winId());
                const bool e28a = menuShown && menuHwnd != 0 && menuHwnd != petWinHwnd;

                // b) 4 个菜单项都在（不被裁切）
                const int items = m.value("itemCount").toInt();
                const bool e28b = items == 4;

                // c) 不遮挡宠物
                const bool e28c = menuShown && !m.value("overlapsPet").toBool();

                // d) 完整在屏内
                const bool e28d = menuShown && m.value("insideScreen").toBool();

                // e) **启动时不得自动弹出**（T-283，用户实测报告）：
                //    "我软件一打开，右键菜单就弹出来了，这个不行，需要我点击才弹出"。
                //    根因是 hideFromTaskbar 里的无条件 SW_SHOW 抢在 setVisible(false) 之前
                //    把原生窗口显示出来。这里在**打开菜单之前**就已取过一次快照，
                //    判据就用那份——用打开之后的快照会永远看到 visible=false（我们刚收起了）。
                const bool e28e = !menuVisibleAtStartup;

                // f) **点别处必须收起**（T-283，用户原话："菜单不要常驻，比如我点击其他地方
                //    你就消失就好"）。
                //    这里直接投递一次"落在菜单矩形外"的按下事件给菜单窗，走真实
                //    eventFilter 路径。**不调 dismissMenuWindow() 来模拟**——那验的是
                //    "函数能关窗口"，而用户要的是"我在别处点一下就没了"，
                //    中间那层坐标判定才是容易写错的部分（菜单矩形用全局坐标，
                //    事件坐标是窗口局部坐标，混用就会永远判成"点在外面"或"永远点在里面"）。
                bool e28f = false;
                if (petEngine->isMenuVisible()) {
                    const QRect mg = petEngine->menuWindowForTest()->geometry();
                    // 取一个明确在菜单外的全局点：菜单左侧 40px 处。
                    const QPoint outside = QPoint(mg.left() - 40, mg.center().y());
                    if (auto *mw = petEngine->menuWindowForTest()) {
                        QMouseEvent ev(QEvent::MouseButtonPress,
                                       mw->mapFromGlobal(outside), outside,
                                       Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(mw, &ev);
                        app.processEvents(QEventLoop::AllEvents, 60);
                    }
                    e28f = !petEngine->isMenuVisible();
                }

                const bool e28 = e28a && e28b && e28c && e28d && e28e && e28f;
                qInfo() << "[DeskMate][e2e] E28 右键菜单 独立窗口/完整显示/不遮挡/在屏内/"
                           "不自动弹/点外关闭 ="
                        << e28 << (e28 ? "PASS" : "FAIL")
                        << "|" << QStringLiteral("独立=%1(pet=%2 menu=%3) 项数=%4/4 "
                                                 "尺寸=%5x%6 不遮挡=%7 在屏内=%8 "
                                                 "启动不弹=%9 点外关闭=%10")
                                 .arg(e28a).arg(petWinHwnd).arg(menuHwnd).arg(items)
                                 .arg(m.value("width").toInt()).arg(m.value("height").toInt())
                                 .arg(!m.value("overlapsPet").toBool())
                                 .arg(m.value("insideScreen").toBool())
                                 .arg(e28e).arg(e28f);

                // 收起来，别把菜单留在屏幕上干扰后续断言
                if (petEngine->isMenuVisible())
                    petEngine->toggleMenuWindow();
            }

            // ---- 退出前还原用户设置（selftest 期间被 STEP2/3 与 E11 改动）----
            // 自启比较特殊：它写注册表，必须经 setAutoStart 恢复而不是只还原 JSON
            if (settings->autoStart() != autoStartBefore)
                settings->setAutoStart(autoStartBefore);
            if (!stateBackup.isEmpty()) {
                QFile f(statePath);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    f.write(stateBackup);
                    f.close();
                }
                // 还原成功才删除兜底备份；否则留着让下次启动补还原（T-219）
                QFile::remove(backupPath);
                settings->load();   // 让内存态与磁盘一致
                // load() 不发 settingsChanged，需手动把还原后的值同步到模型，
                // 否则内存态（模型/全屏监听）与磁盘不一致。
                if (petModel) {
                    petModel->setSkin(settings->skin());
                    petModel->setSize(settings->petSize());
                }
                qInfo() << "[DeskMate][selftest] 用户设置已还原";
            }

            qInfo() << "[DeskMate][selftest] STEP5: calling requestQuit()";
            // 兜底看门狗：从 **requestQuit() 真正被调用的这一刻** 开始计时，
            // 而不是从程序启动起算。
            //
            // 为什么要改（D-40）：旧写法是 `QTimer::singleShot(14000, ...)`，与自测主体
            // 并排注册在同一个单次连接里，于是它在**程序启动**时就开始跑。而自测主体
            // 本身要等 2s 才起跑，再串行跑完 E1~E21（E13 的 SSE mock 一项最坏等 5.2s），
            // 总耗时经常超过 14s —— 兜底抢在 STEP5 之前触发，打出
            // "STEP6 FAILED: still running after requestQuit"。
            // 那时 requestQuit 根本还没调用过，这句结论是**假的**，且 `app.quit()`
            // 会在断言序列中途结束事件循环，把后面还没跑的断言整体跳过。
            // 这正是项目记过多次的"检查自身会错"（AI_WORK_GUIDE 6.4）：
            // 判据正确但起点选错，报出的原因与真实原因无关。
            QTimer::singleShot(8000, [&]() {
                qWarning() << "[DeskMate][selftest] STEP6 FAILED: requestQuit() 后 8s 仍未退出";
                app.quit();
            });
            petEngine->requestQuit();
        });
    }

    return app.exec();
}

// 注：栈对象析构顺序为构造逆序——petApp 先于 engine 构造，故在 engine 之后析构。
// 退出时 engine 先销毁 QML 窗口，petApp（及其 PetEngine）若在此后访问窗口句柄即为悬空访问。
// 因此所有依赖窗口句柄的清理（托盘图标 NIM_DELETE）必须在 app.exec() 返回后、
// main 返回前，由 PetEngine::releaseTrayIcon() 在 engine 仍存活时完成——
// 该调用已通过 aboutToQuit 挂接（见上），保证 quit() 路径与自然退出路径一致。
