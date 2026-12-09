#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>
#include <QImage>
#include <QDebug>

#include "core/PetApplication.h"
#include "core/PetEngine.h"
#include "core/SettingsStore.h"
#include "features/pet/PetModel.h"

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

    SpiritPet::PetApplication petApp;
    if (!petApp.initialize()) {
        return 0;    // 已有实例在运行：已通知旧实例激活，本实例静默退出
    }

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
            qInfo() << "[SpiritPet][selftest] STEP5: calling requestQuit()";
            petEngine->requestQuit();
        });
        QTimer::singleShot(2400, [&]() {
            // STEP6 若还在事件循环内（quit 未生效）说明退出逻辑有问题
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
