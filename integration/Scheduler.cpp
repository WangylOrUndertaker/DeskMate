#include "integration/Scheduler.h"

#include <QTimer>

namespace SpiritPet {

Scheduler::Scheduler(QObject *parent)
    : QObject(parent)
{
}

int Scheduler::scheduleDelay(std::function<void()> fn, int delayMs)
{
    const int id = m_nextId++;
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(qMax(0, delayMs));
    connect(timer, &QTimer::timeout, this, [this, id, fn, timer]() {
        fn();
        m_timers.remove(id);
        timer->deleteLater();
    });
    m_timers.insert(id, timer);
    timer->start();
    return id;
}

int Scheduler::scheduleInterval(std::function<void()> fn, int intervalMs)
{
    const int id = m_nextId++;
    auto *timer = new QTimer(this);
    timer->setInterval(qMax(1, intervalMs));
    connect(timer, &QTimer::timeout, this, [fn]() { fn(); });
    m_timers.insert(id, timer);
    timer->start();
    return id;
}

void Scheduler::cancel(int taskId)
{
    if (auto it = m_timers.find(taskId); it != m_timers.end()) {
        it.value()->stop();
        it.value()->deleteLater();
        m_timers.erase(it);
    }
}

} // namespace SpiritPet
