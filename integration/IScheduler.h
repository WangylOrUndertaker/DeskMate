#ifndef ISCHEDULER_H
#define ISCHEDULER_H

#include <functional>

namespace SpiritPet {

// 集成层接口：定时与延迟任务（待办提醒、轮询等）。
// 实现基于 QTimer；回调在主线程执行。所有任务在宿主析构时自动取消。
class IScheduler
{
public:
    virtual ~IScheduler() = default;

    // 延迟 delayMs 后执行一次；返回 taskId（<=0 表示失败）
    virtual int scheduleDelay(std::function<void()> fn, int delayMs) = 0;

    // 每隔 intervalMs 执行一次（首次在 intervalMs 后）；返回 taskId
    virtual int scheduleInterval(std::function<void()> fn, int intervalMs) = 0;

    // 取消任务；taskId 无效时静默忽略
    virtual void cancel(int taskId) = 0;
};

} // namespace SpiritPet

#endif // ISCHEDULER_H
