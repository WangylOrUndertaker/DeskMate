#include "CapabilityBus.h"
#include "interfaces/TextCatalog.h"

namespace DeskMate {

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

// ---- tools 扩展点（D-92 / T-975）----

void CapabilityBus::registerTool(const ToolSpec &spec)
{
    for (int i = 0; i < m_tools.size(); ++i) {
        if (m_tools[i].name == spec.name) {
            m_tools[i] = spec;   // 重复 name 覆盖（与 task-source 同语义）
            emit toolsChanged();
            return;
        }
    }
    m_tools.append(spec);
    emit toolsChanged();
}

void CapabilityBus::unregisterTool(const QString &name)
{
    for (int i = 0; i < m_tools.size(); ++i) {
        if (m_tools[i].name == name) {
            m_tools.removeAt(i);
            emit toolsChanged();
            return;
        }
    }
}

QList<CapabilityBus::ToolSpec> CapabilityBus::tools() const
{
    return m_tools;
}

const CapabilityBus::ToolSpec *CapabilityBus::findTool(const QString &name) const
{
    for (const ToolSpec &t : m_tools) {
        if (t.name == name)
            return &t;
    }
    return nullptr;
}

QJsonObject CapabilityBus::invokeTool(const QString &name, const QJsonObject &args) const
{
    const ToolSpec *t = findTool(name);
    if (!t || !t->handler) {
        QJsonObject err;
        err.insert(QStringLiteral("ok"), false);
        err.insert(QStringLiteral("error"), Text::Cmd::kUnknownTool.arg(name));
        return err;
    }
    return t->handler(args);
}

QVariantList CapabilityBus::localToolList() const
{
    QVariantList list;
    for (const ToolSpec &t : m_tools) {
        if (!t.localCallable)
            continue;
        QVariantMap item;
        item.insert(QStringLiteral("name"), t.name);
        item.insert(QStringLiteral("title"), t.title);
        item.insert(QStringLiteral("description"), t.description);
        item.insert(QStringLiteral("usage"), t.slashUsage);
        list.append(item);
    }
    return list;
}

} // namespace DeskMate
