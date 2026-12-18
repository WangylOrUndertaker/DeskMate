#include "integration/Scheduler.h"

#include <QTimer>
#include <QThread>
#include <QMetaObject>

namespace DeskMate {

Scheduler::Scheduler(QObject *parent)
    : QObject(parent)
{
}

// D-110：QTimer 必须在它归属的线程（GUI）创建/启动/停止。create_todo 现在在工具
// worker 线程执行 → scheduleDelay 被跨线程调用。若调用线程不是本对象线程，把整个
// 操作 marshal 回 GUI 线程（BlockingQueuedConnection：调用方要拿返回的 taskId）。
// GUI 线程直接调时走原路径（不 marshal，避免对自己 BlockingQueued 死锁）。
int Scheduler::scheduleDelay(std::function<void()> fn, int delayMs)
{
    if (QThread::currentThread() != thread()) {
        int id = 0;
        QMetaObject::invokeMethod(this, [this, fn, delayMs, &id]() {
            id = scheduleDelay(fn, delayMs);
        }, Qt::BlockingQueuedConnection);
        return id;
    }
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
    if (QThread::currentThread() != thread()) {
        int id = 0;
        QMetaObject::invokeMethod(this, [this, fn, intervalMs, &id]() {
            id = scheduleInterval(fn, intervalMs);
        }, Qt::BlockingQueuedConnection);
        return id;
    }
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
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, taskId]() {
            cancel(taskId);
        }, Qt::BlockingQueuedConnection);
        return;
    }
    if (auto it = m_timers.find(taskId); it != m_timers.end()) {
        it.value()->stop();
        it.value()->deleteLater();
        m_timers.erase(it);
    }
}

} // namespace DeskMate
