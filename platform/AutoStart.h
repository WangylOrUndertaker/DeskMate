#ifndef AUTOSTART_H
#define AUTOSTART_H

#include <QString>

namespace SpiritPet {

// 开机自启管理（Windows）。
// 写入 HKCU\Software\Microsoft\Windows\CurrentVersion\Run，
// 仅影响当前用户，无需管理员权限。
namespace AutoStart {

// 返回当前是否已注册自启（仅检查当前版本的值名 SpiritPet）
bool isEnabled();

// 过渡期兼容检查：新值名不存在但历史遗留值名（SpiritPetSpiritPet）存在时也返回 true。
// 供启动时判断“用户以前开过自启”，从而迁移到新值名。
bool isEnabledOrLegacy();

// 注册/取消自启。exePath 为空时使用当前进程路径。
// 调用时会顺带删除历史遗留值名（幂等）。返回操作是否成功。
bool setEnabled(bool enabled, const QString &exePath = QString());

} // namespace AutoStart
} // namespace SpiritPet

#endif // AUTOSTART_H
