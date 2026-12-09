#include "CapabilityBus.h"

namespace SpiritPet {

CapabilityBus::CapabilityBus(QObject *parent)
    : QObject(parent)
{
}

CapabilityBus::TaskSourceHandle CapabilityBus::registerTaskSource(
    const QString &sourceId, std::function<QList<TaskInfo>()> provider)
{
    // 重复注册则覆盖
    for (auto &entry : m_taskSources) {
        if (entry.sourceId == sourceId) {
            entry.provider = std::move(provider);
            return TaskSourceHandle{sourceId};
        }
    }
    m_taskSources.append(TaskSourceEntry{sourceId, std::move(provider)});
    emit tasksChanged();
    return TaskSourceHandle{sourceId};
}

void CapabilityBus::unregisterTaskSource(const QString &sourceId)
{
    for (int i = 0; i < m_taskSources.size(); ++i) {
        if (m_taskSources[i].sourceId == sourceId) {
            m_taskSources.removeAt(i);
            emit tasksChanged();
            return;
        }
    }
}

QList<TaskInfo> CapabilityBus::allTasks() const
{
    QList<TaskInfo> result;
    for (const auto &entry : m_taskSources) {
        if (entry.provider) {
            result.append(entry.provider());
        }
    }
    return result;
}

bool CapabilityBus::hasTaskSources() const
{
    return !m_taskSources.isEmpty();
}

void CapabilityBus::notify(const QString &extensionId,
                           const QString &title, const QString &body)
{
    emit notificationPosted(extensionId, title, body);
}

void CapabilityBus::postReminder(const QString &id, const QString &title, const QString &body)
{
    emit reminderPosted(id, title, body);
}

void CapabilityBus::clearReminder(const QString &id)
{
    emit reminderCleared(id);
}

void CapabilityBus::emitTasksChanged()
{
    emit tasksChanged();
}

} // namespace SpiritPet
