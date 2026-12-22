#ifndef SELFTEST_H
#define SELFTEST_H

#include <QSet>

class QGuiApplication;

namespace DeskMate {
class AppShell;
class AppCore;

// 进程内行为自检（--selftest）：E1~E73 断言，跑完 app.exit(0/1)。
// T-937 从 main.cpp 拆出。由 main.cpp 在 selfTest 为真时调用。
//
// D-89 / T-971：only 非空时**真跳过执行**——只跑 only 里的断言，
// 但 A 档核心契约（CORE）恒跑（静默失效兜底，一条不丢）。
// only 为空 = 全量。档位事实源在 tools/dev/assertion_registry.py，
// 这里的 kCore 是它的 C++ 执行副本（check-doc-sync [1] 对账）。
void runSelfTest(QGuiApplication &app, AppShell *shell, AppCore &core,
                 const QSet<int> &only = QSet<int>());

} // namespace DeskMate

#endif // SELFTEST_H
