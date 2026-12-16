#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H

#include <QString>

namespace DeskMate {

// 诊断基建（T-947 从 main.cpp 拆出；T-948 扩展为默认滚动日志+崩溃取证）。
//
// initLogging：
//   · 传了 --log <file>：写指定文件（自动化通道，每次覆盖）——selftest/e2e 依赖。
//   · 未传（用户双击）：默认滚动日志 ~/.workbuddy/logs/DeskMate-<date>.log，
//     带大小上限与版本头。GUI 子系统无控制台，不落盘则 qInfo 全丢、故障不可追溯。
// installCrashHandler：注册 Win32 未处理异常过滤器，崩溃落 minidump + 日志尾部。
void initLogging(const QString &logFileArg);
void installCrashHandler();

// 当前会话日志文件路径（崩溃处理器写尾部用）。
QString currentLogPath();

// 崩溃处理器是否已安装（E26 断言用）。
bool crashHandlerInstalled();

// 默认日志目录是否就绪（E26 断言用：双击形态的落盘通道）。
bool defaultLogDirReady();

} // namespace DeskMate

#endif // DIAGNOSTICS_H
