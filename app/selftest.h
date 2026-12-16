#ifndef SELFTEST_H
#define SELFTEST_H

class QGuiApplication;

namespace DeskMate {
class AppShell;
class AppCore;

// 进程内行为自检（--selftest）：E1~E25 断言，跑完 app.exit(0/1)。
// T-937 从 main.cpp 拆出。由 main.cpp 在 selfTest 为真时调用。
void runSelfTest(QGuiApplication &app, AppShell *shell, AppCore &petApp);

} // namespace DeskMate

#endif // SELFTEST_H
