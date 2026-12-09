#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <QHash>
#include <QObject>
#include <QTimer>
#include "integration/IScheduler.h"

namespace SpiritPet {

// IScheduler 的默认实现：基于 QTimer，回调在主线程执行。
// 所有定时器以本对象为父，宿主析构时自动停止，不留悬挂回调。
class Scheduler : public QObject, public IScheduler
{
    Q_OBJECT
public:
    explicit Scheduler(QObject *parent = nullptr);
    ~Scheduler() override = default;

    int scheduleDelay(std::function<void()> fn, int delayMs) override;
    int scheduleInterval(std::function<void()> fn, int intervalMs) override;
    void cancel(int taskId) override;

    int activeCount() const { return m_timers.size(); }

private:
    QHash<int, QTimer *> m_timers;
    int m_nextId = 1;
};

} // namespace SpiritPet

#endif // SCHEDULER_H
