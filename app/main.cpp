#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>
#include <QImage>
#include <QDebug>
#include <QJsonObject>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFileInfo>

#include "platform/SingleInstanceGuard.h"
#include "integration/Scheduler.h"
#include "integration/MockConnector.h"
#include "integration/WindowsCredentialStore.h"

#include <windows.h>

#include "core/PetApplication.h"
#include "core/PetEngine.h"
#include "core/SettingsStore.h"
#include "features/pet/PetModel.h"
#include "features/todo/TodoExtension.h"

int main(int argc, char *argv[])
{
    // 高 DPI 支持
    QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("SpiritPet"));
    app.setOrganizationName(QStringLiteral("SpiritPet"));

    // --snapshot <file>：自检模式，启动 1.5 秒后截图保存并退出（供开发期验证形象）
    // --selftest：交互自检模式，启动后依次自动触发"打开设置→改皮肤→改大小→关闭设置"
    //             并输出结果日志后退出（供交付前验证基本功能，不依赖人工点击）
    QString snapshotPath;
    bool selfTest = false;
    const QStringList args = app.arguments();
    const int snapIdx = args.indexOf(QStringLiteral("--snapshot"));
    if (snapIdx >= 0 && snapIdx + 1 < args.size())
        snapshotPath = args.at(snapIdx + 1);
    selfTest = args.contains(QStringLiteral("--selftest"));

    // 透明窗口需要 OpenGL 支持 alpha 通道
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);

    // 组合根注入 ①：调度器实例由 app 层创建，内核与扩展只持有 IScheduler*（ARCHITECTURE R8）。
    // 必须在 PetApplication::initialize() 之前存在——待办扩展（T-204）在注册时即取得该指针。
    // 栈对象析构顺序为构造逆序：scheduler 先于 petApp 构造 → 晚于 petApp 析构，
    // 保证扩展 shutdown() 解除引用后调度器才被销毁，不会留下悬挂定时器回调。
    SpiritPet::Scheduler scheduler;

    SpiritPet::PetApplication petApp;
    // 调度器必须在 initialize() 之前注入：setupExtensions() 在 initialize() 内部注册待办扩展，
    // 届时扩展就要取得 IScheduler*（见 PetApplication::setupExtensions）
    petApp.setScheduler(&scheduler);
    if (!petApp.initialize()) {
        return 0;    // 已有实例在运行：已通知旧实例激活，本实例静默退出
    }

    // 组合根注入 ②：凭据存储由 app 层创建并注入内核（内核只持 std::function，不依赖 integration/）。
    // 该实例随 main 存活到退出，确保命令通道 cred-probe 在进程生命周期内可用。
    SpiritPet::WindowsCredentialStore credentialStore;
    petApp.setCredentialProbe([&credentialStore](const QString &key) { return credentialStore.get(key); });

    QQmlApplicationEngine engine;

    // 暴露 C++ 对象给 QML（QML 仅做视图层，业务逻辑全部在 C++）
    // PetApplication 负责所有对象的创建与连线，这里只做注入
    SpiritPet::PetEngine *petEngine = petApp.engine();
    SpiritPet::PetModel *petModel = petApp.model();
    SpiritPet::SettingsStore *settings = petApp.settings();
    if (petEngine)
        engine.rootContext()->setContextProperty(QStringLiteral("petEngine"), petEngine);
    if (petModel)
        engine.rootContext()->setContextProperty(QStringLiteral("petModel"), petModel);
    if (settings)
        engine.rootContext()->setContextProperty(QStringLiteral("petSettings"), settings);

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "[SpiritPet] Main.qml load failed";
        return -1;    // QML 加载失败
    }

    // 把 QML 根 Window 交给 C++ 做系统集成（置顶、任务栏隐藏）
    QWindow *qmlWindow = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    if (qmlWindow)
        petApp.attachWindow(qmlWindow);

    // ---- 设置面板：响应引擎的 openSettingsRequested 信号 ----
    // 单例窗口：首次打开时创建，之后重复打开只 raise + activate
    QQuickWindow *settingsWindow = nullptr;
    auto showSettings = [&]() {
        if (!settingsWindow) {
            QQmlComponent settingsComp(&engine, QUrl(QStringLiteral("qrc:/qml/SettingsPanel.qml")));
            if (settingsComp.isError()) {
                qCritical() << "[SpiritPet] SettingsPanel load failed:" << settingsComp.errors();
                return;
            }
            QObject *obj = settingsComp.create();
            if (!obj) {
                qCritical() << "[SpiritPet] SettingsPanel create failed:" << settingsComp.errors();
                return;
            }
            settingsWindow = qobject_cast<QQuickWindow *>(obj);
            if (!settingsWindow) {
                qCritical() << "[SpiritPet] SettingsPanel root is not a window";
                delete obj;
                return;
            }
            settingsWindow->setTitle(QStringLiteral("灵宠设置"));
        }
        settingsWindow->show();
        settingsWindow->raise();
        settingsWindow->requestActivate();
    };
    if (petEngine) {
        QObject::connect(petEngine, &SpiritPet::PetEngine::openSettingsRequested, &app, showSettings);
        // 退出：保存设置后结束事件循环
        QObject::connect(petEngine, &SpiritPet::PetEngine::quitRequested, &app, [&]() {
            if (settings)
                settings->save();
            app.quit();
        });
    }
    // 命令通道 quit：与菜单退出走同一路径
    QObject::connect(&petApp, &SpiritPet::PetApplication::quitRequested, &app, [&]() {
        if (settings)
            settings->save();
        app.quit();
    });

    // 退出前清理：托盘图标持有 QML 窗口的 hWnd，必须在 engine 销毁窗口前移除，
    // 否则 Explorer 侧留下悬空回调注册，且析构阶段访问已销毁窗口会导致堆损坏（0xC0000374）。
    // aboutToQuit 在事件循环结束、栈对象析构之前触发，是唯一安全的清理时机。
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &app, [petEngine, &settingsWindow]() {
        if (petEngine)
            petEngine->releaseTrayIcon();
        // 设置窗口由 QQmlComponent::create() 创建（无 parent），必须在此显式销毁；
        // 否则 engine 析构后再访问其 QML 对象树即为悬空访问。
        if (settingsWindow) {
            delete settingsWindow;
            settingsWindow = nullptr;
        }
    });

    // ---- 自检模式 ----
    if (!snapshotPath.isEmpty()) {
        QTimer::singleShot(1500, [&app, qmlWindow, snapshotPath]() {
            QQuickWindow *quickWindow = qobject_cast<QQuickWindow *>(qmlWindow);
            if (!quickWindow)
                return;
            qInfo() << "[SpiritPet][selftest] snapshot mode: grabbing window ->" << snapshotPath;
            const QImage img = quickWindow->grabWindow();
            if (img.save(snapshotPath))
                qInfo() << "[SpiritPet][selftest] snapshot saved";
            else
                qWarning() << "[SpiritPet][selftest] snapshot save FAILED";
            app.quit();
        });
    }

    if (selfTest) {
        // 交互自检脚本（全部在事件循环内执行，验证真实链路）：
        //   1) 打开设置面板（验证 openSettings -> 信号 -> 窗口创建）
        //   2) 切换皮肤到 grayblue（验证设置写入 + 模型即时更新）
        //   3) 切换大小到 large（验证设置写入 + 模型/窗口更新）
        //   4) 关闭设置面板
        //   5) 触发退出（验证 quitRequested -> app.quit）
        QTimer::singleShot(800, [&]() {
            qInfo() << "[SpiritPet][selftest] STEP1: call petEngine->openSettings()";
            petEngine->openSettings();
            if (settingsWindow) {
                qInfo() << "[SpiritPet][selftest] STEP1 result: settings window created, visible =" << settingsWindow->isVisible();
            } else {
                qWarning() << "[SpiritPet][selftest] STEP1 FAILED: settings window NOT created";
            }
        });
        QTimer::singleShot(1200, [&]() {
            qInfo() << "[SpiritPet][selftest] STEP2: setSkin(grayblue), current skin =" << settings->skin();
            settings->setSkin(QStringLiteral("grayblue"));
            qInfo() << "[SpiritPet][selftest] STEP2 result: skin =" << settings->skin()
                    << " model.skinId =" << petModel->skinId();
        });
        QTimer::singleShot(1600, [&]() {
            qInfo() << "[SpiritPet][selftest] STEP3: setPetSize(large), current size =" << settings->petSize();
            settings->setPetSize(QStringLiteral("large"));
            qInfo() << "[SpiritPet][selftest] STEP3 result: size =" << settings->petSize()
                    << " model.sizeId =" << petModel->sizeId();
        });
        QTimer::singleShot(2000, [&]() {
            if (settingsWindow) {
                settingsWindow->close();
                qInfo() << "[SpiritPet][selftest] STEP4: settings window closed";
            }

            // ---- 系统能力断言（进程内 Win32 API，覆盖 DELIVERY B1/B2/C4，零人工）----
            // 宠物窗口是 QML 根窗口（qmlWindow），设置窗口只是附带的 QQuickWindow
            const HWND hwnd = reinterpret_cast<HWND>(qmlWindow->winId());
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool topmost = (ex & WS_EX_TOPMOST) != 0;
            const bool toolwin = (ex & WS_EX_TOOLWINDOW) != 0;
            qInfo() << "[SpiritPet][e2e] E1 置顶 WS_EX_TOPMOST =" << topmost << (topmost ? "PASS" : "FAIL");
            qInfo() << "[SpiritPet][e2e] E2 任务栏隐藏 WS_EX_TOOLWINDOW =" << toolwin << (toolwin ? "PASS" : "FAIL");

            // E3 鼠标穿透：开启后应同时具备 WS_EX_TRANSPARENT | WS_EX_LAYERED，关闭后两者都清除
            petEngine->setClickThrough(true);
            LONG_PTR exOn = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool onOk = (exOn & WS_EX_TRANSPARENT) && (exOn & WS_EX_LAYERED) && petEngine->isClickThrough();
            petEngine->setClickThrough(false);
            LONG_PTR exOff = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool offOk = !(exOff & WS_EX_TRANSPARENT) && !petEngine->isClickThrough();
            qInfo() << "[SpiritPet][e2e] E3 穿透开关 on=" << onOk << "off=" << offOk
                    << ((onOk && offOk) ? "PASS" : "FAIL");

            // E4 状态通道：statusJson 必须含完整字段且与实际一致
            const QJsonObject st = petEngine->statusJson();
            const QJsonObject win = st.value("window").toObject();
            const QJsonObject geo = win.value("geometry").toObject();
            const bool statusOk = st.contains("settings") && st.contains("state")
                                  && geo.value("width").toInt() > 0
                                  && win.value("hwnd").toVariant().toLongLong()
                                         == static_cast<qint64>(reinterpret_cast<quintptr>(hwnd));
            qInfo() << "[SpiritPet][e2e] E4 statusJson 完整性 =" << statusOk << (statusOk ? "PASS" : "FAIL")
                    << " size=" << geo.value("width").toInt() << "x" << geo.value("height").toInt()
                    << " skin=" << st.value("settings").toObject().value("skin").toString();

            // E5 命令通道回环：通过真实命名管道向自己发 status，验证 SingleInstanceGuard 协议
            //     （行协议、JSON 响应、GUI 线程内处理）。这是 tools/test/e2e_test.py 的依赖前提。
            {
                QLocalSocket probe;
                probe.connectToServer(SpiritPet::SingleInstanceGuard::serverNameStatic());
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
                qInfo() << "[SpiritPet][e2e] E5 命令通道 status 回环 =" << e5 << (e5 ? "PASS" : "FAIL") << e5Detail;
            }

            // E6 集成层骨架：IScheduler（延迟触发 / 取消）+ IConnector（状态机）。
            //     验证 integration/ 的接口与默认实现可用，是 T-101/T-102 的运行时证据。
            {
                bool e6a = false, e6b = false, e6c = false;
                {
                    SpiritPet::Scheduler scheduler;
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
                    SpiritPet::MockConnector connector;
                    connector.connect();
                    const bool connectedNow = connector.state() == SpiritPet::ConnectorState::Connected;
                    connector.disconnect();
                    e6c = connectedNow && connector.state() == SpiritPet::ConnectorState::Disconnected;
                }
                const bool e6 = e6a && e6b && e6c;
                qInfo() << "[SpiritPet][e2e] E6 集成层 调度器触发/取消/连接器 =" << e6
                        << (e6 ? "PASS" : "FAIL")
                        << QString("(fired=%1 cancelledQuiet=%2 connectorCycle=%3)").arg(e6a).arg(e6b).arg(e6c);
            }

            // E7 凭据存储：Windows Credential Manager 往返（T-103）。
            //     set→get 一致 / 覆盖写入生效 / remove 后读回为空。
            //     若沙箱策略拦截 CredWrite，记录告警但不判失败（E2E 脚本在沙箱外复核）。
            {
                SpiritPet::WindowsCredentialStore &store = credentialStore;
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
                    qInfo() << "[SpiritPet][e2e] E7 凭据存储 set/get/覆盖/remove = true PASS";
                } else if (store.lastError() == ERROR_ACCESS_DENIED) {
                    qWarning() << "[SpiritPet][e2e] E7 凭据存储 被环境拦截 (ERROR_ACCESS_DENIED)，沙箱外由 e2e_test.py 复核";
                } else {
                    qWarning() << "[SpiritPet][e2e] E7 凭据存储 = FAIL"
                               << QString("(roundtrip=%1 overwrite=%2 remove=%3 err=%4)")
                                      .arg(e7a).arg(e7b).arg(e7c).arg(store.lastError());
                }
            }

            // E8 通知出口抑制规则（T-105）：经 INotificationSink* 接口调用，不依赖 PetEngine。
            //     放行 / 勿扰抑制 / 用户开关抑制 三条路径；验证后恢复原设置。
            {
                SpiritPet::INotificationSink *sink = petEngine;   // 内核实现接口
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
                qInfo() << "[SpiritPet][e2e] E8 通知出口 放行/勿扰抑制/开关抑制 =" << e8
                        << (e8 ? "PASS" : "FAIL")
                        << QString("(pass=%1 dnd=%2 off=%3)").arg(e8a).arg(e8b).arg(e8c);
            }

            // E9 待办提醒（T-204 / REQ-204）：经真实命令管道驱动，验证"到点提醒"与"删除后不提醒"。
            //     a) todo-add 300ms 到期 → 等待 ≤1.5s → statusJson 含 reminder，且通知未被抑制
            //     b) todo-add 后立即 todo-remove → 等待 600ms → reminder 仍为空（未触发）
            //     c) todo-list 可查、持久化文件存在
            {
                SpiritPet::TodoExtension *todo = petApp.todo();
                if (!todo) {
                    qWarning() << "[SpiritPet][e2e] E9 待办提醒 = FAIL (todo extension not registered)";
                } else {
                    auto sendCmd = [&](const QString &line) -> QJsonObject {
                        QLocalSocket s;
                        s.connectToServer(SpiritPet::SingleInstanceGuard::serverNameStatic());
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
                                     && petEngine->reminderBody() == QStringLiteral("E9 到点探针")
                                     && !petEngine->lastNotificationSuppressed();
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
                    const QFileInfo storageInfo(SpiritPet::TodoExtension::storagePath());
                    const bool e9c = listReply.value("ok").toBool() && listReply.contains("todos")
                                     && storageInfo.exists();

                    settings->setTaskNotification(savedNotify);
                    petEngine->setClickThrough(savedClick);
                    const bool e9 = e9a && e9b && e9c;
                    qInfo() << "[SpiritPet][e2e] E9 待办提醒 到点/删除静默/持久化 =" << e9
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
                    const QPoint start(qmlWindow->position());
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

                    e10Detail = QStringLiteral("start=(%1,%2) after1=(%3,%4) after2=(%5,%6) after3=(%7,%8) err=%9/%10/%11 persisted=%12")
                                     .arg(start.x()).arg(start.y()).arg(after1.x()).arg(after1.y())
                                     .arg(after2.x()).arg(after2.y()).arg(after3.x()).arg(after3.y())
                                     .arg(err1).arg(err2).arg(err3).arg(e10d);
                    // 恢复：清除注入、还原窗口位置
                    petEngine->setCursorPositionProvider(nullptr);
                    qmlWindow->setPosition(start);
                    e10c = e10c && e10d;
                }
                const bool e10 = e10a && e10b && e10c;
                qInfo() << "[SpiritPet][e2e] E10 拖拽跟手 正向/反向/抗窗口漂移+持久化 =" << e10
                        << (e10 ? "PASS" : "FAIL") << e10Detail;
            }

            qInfo() << "[SpiritPet][selftest] STEP5: calling requestQuit()";
            petEngine->requestQuit();
        });
        QTimer::singleShot(8000, [&]() {
            // STEP6 若还在事件循环内（quit 未生效）说明退出逻辑有问题。
            // 各断言的最坏等待之和：E5 1.5s + E6 0.4s + E9 a 1.8s + E9 b 0.7s ≈ 4.4s，
            // 加上管道连接与 E8 等，兜底必须留足余量，否则会在正常退出前误报。
            qWarning() << "[SpiritPet][selftest] STEP6 FAILED: still running after requestQuit";
            app.quit();
        });
    }

    return app.exec();
}

// 注：栈对象析构顺序为构造逆序——petApp 先于 engine 构造，故在 engine 之后析构。
// 退出时 engine 先销毁 QML 窗口，petApp（及其 PetEngine）若在此后访问窗口句柄即为悬空访问。
// 因此所有依赖窗口句柄的清理（托盘图标 NIM_DELETE）必须在 app.exec() 返回后、
// main 返回前，由 PetEngine::releaseTrayIcon() 在 engine 仍存活时完成——
// 该调用已通过 aboutToQuit 挂接（见上），保证 quit() 路径与自然退出路径一致。
