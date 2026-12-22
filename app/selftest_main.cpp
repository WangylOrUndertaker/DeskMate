// deskmate-selftest.exe 入口（D-120 / T-1003：selftest 移出产品 exe）。
//
// 职责：复用产品装配链路（诊断初始化 → AppBootstrap 装配 → setupUi 建真实外壳 →
// runSelfTest 跑 E1~E71 进程内断言），但**始终走自测路径**。产品 DeskMate.exe
// 不再含 selftest.cpp 与 --selftest 分支——测试代码物理隔离到本 exe。
//
// 断言能力与 CLI 契约不变（selftest.ps1 / check-doc-sync 依赖）：
//   · --log <file> 日志落盘（GUI 子系统无 stdout）；--only E28,E29 真定向（core 恒跑）
//   · 日志行带 E<n> + PASS；退出码 0=全 PASS，非 0=缺陷，2=被单实例拦下
//   · 装配顺序与产品 main.cpp 一致（铁律 12 析构契约不变）
//
// 链接同套静态库（dm_features/dm_integration/dm_core/dm_platform/dm_interfaces），
// 与产品 exe 共享 Bootstrap/Diagnostics/selftest 实现，断言对象是真实组合根。

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QSurfaceFormat>
#include <QQuickWindow>
#include <QSet>
#include <QRegularExpression>
#include <QDir>

#include "Bootstrap.h"
#include "Diagnostics.h"
#include "selftest.h"
#include "core/AppShell.h"
#include "core/AppCore.h"
#include "core/CommandChannel.h"
#include "platform/DataPaths.h"

int main(int argc, char *argv[])
{
    QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DeskMate"));
    app.setOrganizationName(QStringLiteral("DeskMate"));
    app.setApplicationVersion(QStringLiteral(DESKMATE_VERSION));

    QDir().mkpath(DeskMate::DataPaths::cacheDir());
    qputenv("QML_DISK_CACHE_PATH", DeskMate::DataPaths::cacheDir().toUtf8());

    const QStringList args = app.arguments();

    // 自测隔离：bootstrap 改指临时目录，E60/E61 不碰用户真实引导文件（D-111）。
    DeskMate::DataPaths::enableSelfTestIsolation();

    QString logArg;
    const int logIdx = args.indexOf(QStringLiteral("--log"));
    if (logIdx >= 0 && logIdx + 1 < args.size())
        logArg = args.at(logIdx + 1);
    DeskMate::initLogging(logArg);
    DeskMate::installCrashHandler();

    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);

    DeskMate::AppBootstrap bootstrap;
    if (!bootstrap.initialize()) {
        qWarning() << "[DeskMate][selftest] ABORTED: 已有 DeskMate 实例在运行，"
                      "自测无法执行。请先退出已运行的实例（或 Stop-Process DeskMate）后重试。";
        return 2;
    }

    // T-1011：selftest 启动信任——写命令免握手（生产默认需 auth token）。
    bootstrap.core().setCommandChannelTrusted(true);

    QQmlApplicationEngine engine;
    QWindow *shellWindow = bootstrap.setupUi(engine, true);
    if (!shellWindow && engine.rootObjects().isEmpty())
        return -1;

    // --only E28,E29：真定向（core 恒跑 + 指定断言）；不传 = 全量。
    QSet<int> only;
    const int onlyIdx = args.indexOf(QStringLiteral("--only"));
    if (onlyIdx >= 0 && onlyIdx + 1 < args.size()) {
        const QStringList parts = args.at(onlyIdx + 1)
                                      .split(QRegularExpression(QStringLiteral("[,\\s]+")),
                                             Qt::SkipEmptyParts);
        for (const QString &p : parts) {
            QString t = p;
            if (t.startsWith(QLatin1Char('E')) || t.startsWith(QLatin1Char('e')))
                t = t.mid(1);
            bool ok = false;
            const int n = t.toInt(&ok);
            if (ok && n >= 1 && n <= 999) only.insert(n);
        }
    }
    DeskMate::runSelfTest(app, bootstrap.shell(), bootstrap.core(), only);

    const int rc = app.exec();
    delete bootstrap.shell();
    return rc;
}
