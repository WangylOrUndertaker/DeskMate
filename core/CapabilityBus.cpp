#include "CapabilityBus.h"
#include "interfaces/TextCatalog.h"

#include <QRegularExpression>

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
        // D-100：功能页分类 id（与功能页归位同一事实源）
        item.insert(QStringLiteral("category"), t.category);
        // D-95 Ph3：参数占位提示（从 params 派生，菜单/chip 同源）。
        QString hint;
        for (const QJsonValue &pv : t.params) {
            const QJsonObject p = pv.toObject();
            const QString kind = p.value(QStringLiteral("kind")).toString();
            if (kind == QLatin1String("path"))
                hint = QStringLiteral("粘贴或输入文件/目录路径");
            else if (kind == QLatin1String("nl"))
                hint = QStringLiteral("输入内容，如「明天九点 交周报」");
            if (!hint.isEmpty())
                break;
        }
        item.insert(QStringLiteral("paramHint"), hint);
        // D-95：示例话术（examples 派生，菜单卡片用，G-SRC 同源）。
        item.insert(QStringLiteral("example"), t.examples.isEmpty() ? QString() : t.examples.first());
        list.append(item);
    }
    return list;
}

// ---- D-93：通用智能匹配 ----

QString CapabilityBus::resolveCommand(const QString &word) const
{
    const QString w = word.trimmed();
    if (w.isEmpty())
        return QString();
    // ① title 精确 → ② name 精确 → ③ aliases 精确。只匹配 localCallable。
    for (const ToolSpec &t : m_tools)
        if (t.localCallable && t.title == w)
            return t.name;
    for (const ToolSpec &t : m_tools)
        if (t.localCallable && t.name == w)
            return t.name;
    for (const ToolSpec &t : m_tools)
        if (t.localCallable && t.aliases.contains(w))
            return t.name;
    return QString();
}

QJsonObject CapabilityBus::extractArgs(const ToolSpec &spec, const QString &argStr) const
{
    // 路径 token 正则：盘符路径 / UNC / 引号包裹（支持含空格）。
    // 仅对 kind=path 的参数生效；nl 文本里的盘符串不会被误当参数（kind 区分）。
    static const QRegularExpression pathRe(
        QStringLiteral("\"[^\"]+\"|'[^\']+'|(?:[A-Za-z]:[\\\\/]|\\\\\\\\)[^\\s\"<>|]+"));

    QJsonObject args;
    QString remaining = argStr.trimmed();

    for (const QJsonValue &pv : spec.params) {
        const QJsonObject p = pv.toObject();
        const QString name = p.value(QStringLiteral("name")).toString();
        const QString kind = p.value(QStringLiteral("kind")).toString();
        if (name.isEmpty())
            continue;
        if (kind == QLatin1String("path")) {
            const QRegularExpressionMatch m = pathRe.match(remaining);
            if (m.hasMatch()) {
                QString path = m.captured(0);
                // 去引号包裹
                if ((path.startsWith('"') && path.endsWith('"'))
                    || (path.startsWith('\'') && path.endsWith('\'')))
                    path = path.mid(1, path.length() - 2);
                args.insert(name, path);
                // 从剩余文本里移除已提取的路径，剩下的是问句
                remaining.remove(m.capturedStart(0), m.capturedLength(0));
                remaining = remaining.trimmed();
            } else {
                args.insert(name, QString());   // 没提取到→空，handler 如实报错
            }
        } else {
            // nl：取剩余自然语言（整段，不剥离）
            args.insert(name, remaining);
            remaining.clear();
        }
    }

    QJsonObject out;
    out.insert(QStringLiteral("args"), args);
    out.insert(QStringLiteral("leftover"), remaining.trimmed());
    return out;
}

} // namespace DeskMate
