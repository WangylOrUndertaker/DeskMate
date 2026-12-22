// DeskMate 程序入口（T-947 收敛为纯装配，架构 P1-1 判据 ≤150 行）。
//
// 职责只有四件：
//   ① 诊断初始化（默认滚动日志 + 崩溃取证，app/Diagnostics）
//   ② 装配引导（组合根注入 + QML 上下文 + 窗口接线，app/Bootstrap）
//   ③ 待办展示适配（app/TodoAdapter，由 Bootstrap 调用）
//   ④ 自检分流（app/selftest）与事件循环
//
// 历史：本文件曾 556 行（装配+适配+175 行自检混在一起），是多 AI 并行的
// 头号冲突热点。T-937 拆自检、T-947 拆装配/适配/诊断后，改任何一块都不再
// 震动本文件。分工见 docs/dev/ARCHITECTURE.md。

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QSurfaceFormat>
#include <QQuickWindow>
#include <QDebug>
#include <QSet>
#include <QRegularExpression>
#include <QDir>

#include "Bootstrap.h"
#include "Diagnostics.h"
#include "selftest.h"
#include "core/AppShell.h"
#include "platform/DataPaths.h"

int main(int argc, char *argv[])
{
    QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DeskMate"));
    app.setOrganizationName(QStringLiteral("DeskMate"));
    app.setApplicationVersion(QStringLiteral("0.4.0"));

    // D-111：运行时缓存（QML 编译缓存等）一律进保存根 cache/，不用 Qt 默认
    // 系统缓存目录（用户铁律：运行时生成的缓存永远在配置的保存路径下）。
    // 须在 QML 引擎加载前设置；路径经 DataPaths（B14 收口）。
    QDir().mkpath(DeskMate::DataPaths::cacheDir());
    qputenv("QML_DISK_CACHE_PATH", DeskMate::DataPaths::cacheDir().toUtf8());

    const QStringList args = app.arguments();
    const bool selfTest = args.contains(QStringLiteral("--selftest"));

    // D-111：自测隔离——bootstrap 改指临时目录，E60/E61 的 setSaveRoot/relocate
    // 不碰用户真实引导文件（修「自测中途被杀→真实引导留空→下次启动回落C盘」）。
    // 须在 initialize 之前；临时目录的拼法收在 DataPaths（B14：运行时落盘须经
    // DataPaths，app 层不直接摸系统 temp，D-112 随 T-995 收口）。
    if (selfTest)
        DeskMate::DataPaths::enableSelfTestIsolation();

    // --log <file>：自动化日志通道（T-217）；不传则默认滚动日志（T-948）。
    QString logArg;
    const int logIdx = args.indexOf(QStringLiteral("--log"));
    if (logIdx >= 0 && logIdx + 1 < args.size())
        logArg = args.at(logIdx + 1);
    DeskMate::initLogging(logArg);
    DeskMate::installCrashHandler();

    // --crash-probe：崩溃取证测试钩子（显式传参才触发，正常双击/自测不受影响）。
    // 制造一次未处理异常，验证 minidump 落盘。供 tools/test/crash_probe.py 用。
    if (args.contains(QStringLiteral("--crash-probe"))) {
        qInfo() << "[DeskMate] crash-probe: 即将触发测试崩溃";
        volatile int *p = nullptr;
        *p = 42;   // 触发访问违例 → crashFilter 落 dump
        return 0;
    }

    // 透明窗口需要 OpenGL alpha 通道
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);

    // 装配引导：栈对象，析构顺序保证扩展先解除引用（铁律 12，见 Bootstrap.h）。
    DeskMate::AppBootstrap bootstrap;
    if (!bootstrap.initialize()) {
        // 已有实例在运行：已通知旧实例激活，本实例静默退出。
        // --selftest 时不能静默——秒退+无日志会被自动化误认为"跑完了"。
        if (selfTest) {
            qWarning() << "[DeskMate][selftest] ABORTED: 已有 DeskMate 实例在运行，"
                          "自测无法执行。请先退出已运行的实例（或 Stop-Process DeskMate）后重试。";
            return 2;
        }
        return 0;
    }

    QQmlApplicationEngine engine;
    QWindow *shellWindow = bootstrap.setupUi(engine, selfTest);
    if (!shellWindow && engine.rootObjects().isEmpty())
        return -1;   // QML 加载失败（错误已打日志）

    // --page <name>：指定初始页（截图核对/冒烟检查用）。
    const int pageIdx = args.indexOf(QStringLiteral("--page"));
    if (pageIdx >= 0 && pageIdx + 1 < args.size() && bootstrap.shell())
        bootstrap.shell()->setCurrentPage(args.at(pageIdx + 1));

    // 自检模式：断言在 app/selftest.cpp（T-937 拆出）。
    // D-89 / T-971：--only E28,E29 → 真定向（core 恒跑 + 指定断言）；不传 = 全量。
    if (selfTest) {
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
                // T-916：上界跟着活跃断言走（原写死 31 会静默丢弃 E32+ 的定向请求，
                // 表现为 selftest.ps1 -Only E68 只跑完 core 就"成功"）。
                if (ok && n >= 1 && n <= 999) only.insert(n);
            }
        }
        DeskMate::runSelfTest(app, bootstrap.shell(), bootstrap.core(), only);
    }

    const int rc = app.exec();
    delete bootstrap.shell();
    return rc;
}
