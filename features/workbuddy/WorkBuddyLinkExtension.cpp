#include "WorkBuddyLinkExtension.h"
#include "interfaces/TextCatalog.h"

#include "ProgressFileReader.h"
#include "DatabaseSnapshotReader.h"
#include "IpcClient.h"
#include "core/CapabilityBus.h"

#include <QDir>
#include <QJsonObject>
#include <QMutexLocker>

namespace DeskMate {

// 进度文件与数据库快照的标准路径（与 WorkBuddy 主程序约定的固定位置）。
// D-111 豁免：这是**读 WorkBuddy 自己写的输出**（跨产品联动约定），不是 DeskMate
// 的运行时存储——DeskMate 自身文件一律进保存根（DataPaths），此处只读外部产品数据。
static QString progressFilePath()
{
    // storage-allow B14: 读WorkBuddy主程序写的进度文件，跨产品联动约定非本程序存储
    return QDir::homePath() + QStringLiteral("/.workbuddy/desk-pet-progress.json");
}

static QString snapshotDbPath()
{
    // storage-allow B14: 读WorkBuddy主程序写的任务快照库，跨产品联动约定非本程序存储
    return QDir::homePath() + QStringLiteral("/.workbuddy/pet-task-snapshot.db");
}

// 把 JSON 任务对象转换为内核使用的 TaskInfo
static TaskInfo parseTask(const QJsonObject &obj)
{
    TaskInfo info;
    info.id = obj.value(QStringLiteral("id")).toString();
    info.name = obj.value(QStringLiteral("name")).toString();
    info.detail = obj.value(QStringLiteral("detail")).toString();
    info.eta = obj.value(QStringLiteral("eta")).toString();
    info.percent = obj.value(QStringLiteral("percent")).toInt();

    const QString status = obj.value(QStringLiteral("status")).toString();
    if (status == QLatin1String("completed"))
        info.status = TaskStatus::Completed;
    else if (status == QLatin1String("error"))
        info.status = TaskStatus::Error;
    else if (status == QLatin1String("waiting"))
        info.status = TaskStatus::Waiting;
    else
        info.status = TaskStatus::Running;

    return info;
}

WorkBuddyLinkExtension::WorkBuddyLinkExtension(CapabilityBus *bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
{
}

WorkBuddyLinkExtension::~WorkBuddyLinkExtension()
{
    // shutdown() 已由 ExtensionManager 在 bus 销毁前调用；此处 m_bus 已为空，
    // setEnabled(false) 仅做本地状态收尾，不会触碰任何内核对象。
    setEnabled(false);
}

void WorkBuddyLinkExtension::shutdown()
{
    setEnabled(false);
    // 解除对内核对象的引用：此后本对象不再持有任何悬空指针
    m_bus = nullptr;
}

FeatureManifest WorkBuddyLinkExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("workbuddy.link");
    m.name = QStringLiteral("WorkBuddy 任务联动");
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void WorkBuddyLinkExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;

    m_progressReader = new ProgressFileReader(this);
    m_progressReader->setFilePath(progressFilePath());
    connect(m_progressReader, &ProgressFileReader::tasksUpdated,
            this, &WorkBuddyLinkExtension::onProgressFileTasks);

    m_snapshotReader = new DatabaseSnapshotReader(this);
    m_snapshotReader->setDatabasePath(snapshotDbPath());

    m_ipc = new IpcClient(this);
    m_ipc->setServerName(QStringLiteral("workbuddy-pet"));
    connect(m_ipc, &IpcClient::tasksReceived,
            this, &WorkBuddyLinkExtension::onSnapshotTasks);

    // 数据库快照只在初始化时读一次作为兜底（若进度文件尚未产生）
    QJsonArray snapshot;
    if (m_snapshotReader->readOnce(&snapshot))
        onSnapshotTasks(snapshot);
}

void WorkBuddyLinkExtension::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;

    if (enabled) {
        initialize();
        m_bus->registerTaskSource(sourceName(), [this]() { return tasks(); });
        m_progressReader->start();
    } else {
        if (m_progressReader)
            m_progressReader->stop();
        if (m_bus)
            m_bus->unregisterTaskSource(sourceName());

        // 清空任务并通知内核收起任务 UI
        {
            QMutexLocker lk(&m_tasksMutex);   // D-110
            m_tasks.clear();
        }
        if (m_bus)
            m_bus->emitTasksChanged();
    }

    emit extensionEnabledChanged(m_enabled);
}

QList<TaskInfo> WorkBuddyLinkExtension::tasks() const
{
    QMutexLocker lk(&m_tasksMutex);   // D-110：worker list_tasks 读 vs GUI 轮询写
    return m_tasks;
}

void WorkBuddyLinkExtension::onProgressFileTasks(const QJsonArray &tasks)
{
    QList<TaskInfo> parsed;
    for (const QJsonValue &v : tasks)
        parsed.append(parseTask(v.toObject()));

    notifyNewlyCompleted(parsed);
    {
        QMutexLocker lk(&m_tasksMutex);   // D-110
        m_tasks = parsed;
    }
    publish();
}

void WorkBuddyLinkExtension::onSnapshotTasks(const QJsonArray &tasks)
{
    // 快照仅在进度文件没有数据时作为兜底
    {
        QMutexLocker lk(&m_tasksMutex);   // D-110
        if (!m_tasks.isEmpty())
            return;
    }

    QList<TaskInfo> parsed;
    for (const QJsonValue &v : tasks)
        parsed.append(parseTask(v.toObject()));

    notifyNewlyCompleted(parsed);
    {
        QMutexLocker lk(&m_tasksMutex);   // D-110
        m_tasks = parsed;
    }
    publish();
}

void WorkBuddyLinkExtension::notifyNewlyCompleted(const QList<TaskInfo> &parsed)
{
    // T-934：任务完成通知。只通知「这一轮新变成 Completed」的任务：
    // 上一轮已 Completed 的不再弹（进度文件 2s 轮询一次，不做边沿检测
    // 会每 2 秒重复弹同一条）。抑制规则在外壳侧，这里只管触发。
    if (!m_bus)
        return;
    QMutexLocker lk(&m_tasksMutex);   // D-110：读旧 m_tasks 做边沿检测
    for (const TaskInfo &t : parsed) {
        if (t.status != TaskStatus::Completed)
            continue;
        bool wasCompleted = false;
        for (const TaskInfo &old : m_tasks) {
            if (old.id == t.id && old.status == TaskStatus::Completed) {
                wasCompleted = true;
                break;
            }
        }
        if (!wasCompleted)
            m_bus->notify(QStringLiteral("workbuddy"), Text::Todo::kDoneTitle, t.name);
    }
}

void WorkBuddyLinkExtension::publish()
{
    if (m_bus)
        m_bus->emitTasksChanged();
}

} // namespace DeskMate
