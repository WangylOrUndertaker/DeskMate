#ifndef AUTOSTART_H
#define AUTOSTART_H

#include <QString>

namespace DeskMate {

// 开机自启管理（Windows）。
// 写入 HKCU\Software\Microsoft\Windows\CurrentVersion\Run，
// 仅影响当前用户，无需管理员权限。
namespace AutoStart {

// 返回当前是否已注册自启（检查值名 DeskMate）
bool isEnabled();

// 注册/取消自启。exePath 为空时使用当前进程路径。返回操作是否成功。
bool setEnabled(bool enabled, const QString &exePath = QString());

} // namespace AutoStart
} // namespace DeskMate

#endif // AUTOSTART_H
