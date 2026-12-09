#ifndef INOTIFICATIONSINK_H
#define INOTIFICATIONSINK_H

#include <QString>

namespace SpiritPet {

// 契约接口：通知出口（归 interfaces/，因内核 PetEngine 需要实现它；内核不得依赖 integration/）。
// 现有 Shell_NotifyIcon 系统通知是其中一个实现；可替换为应用内气泡、Toast 等。
// 实现必须尊重勿扰模式与用户通知开关：被抑制时返回 false，不产生任何视觉/声音。
class INotificationSink
{
public:
    virtual ~INotificationSink() = default;

    // 发送通知；返回 false 表示被勿扰/开关抑制
    virtual bool notify(const QString &title, const QString &body) = 0;
};

} // namespace SpiritPet

#endif // INOTIFICATIONSINK_H
