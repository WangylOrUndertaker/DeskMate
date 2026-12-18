#ifndef WORKBUDDYLINKEXTENSION_H
#define WORKBUDDYLINKEXTENSION_H

#include <QObject>
#include <QJsonArray>
#include <QMutex>

#include "interfaces/IFeature.h"
#include "interfaces/ITaskSource.h"

namespace DeskMate {

class CapabilityBus;
class ProgressFileReader;
class DatabaseSnapshotReader;
class IpcClient;

// WorkBuddy 联动扩展（需求单 8.1/8.2；测试指南“扩展架构与独立性”H1~H3）。
//
// 定位：它只是宠物的众多扩展之一，通过 IFeature 接口注册进 ExtensionManager，
// 通过 CapabilityBus 的 task-source 扩展点发布任务数据。内核不引用本类，
// 删除本文件后其余功能照常运行（H2 验收项）。
//
// 数据源优先级：进度文件（手动上报，当前主通道）> 数据库快照（只读兜底）。
// IPC 通道为预留骨架，主程序侧就绪后启用（见待跟进事项文档）。
class WorkBuddyLinkExtension : public QObject, public IFeature, public ITaskSource
{
    Q_OBJECT
public:
    explicit WorkBuddyLinkExtension(CapabilityBus *bus, QObject *parent = nullptr);
    ~WorkBuddyLinkExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;

    // ---- ITaskSource ----
    QString sourceName() const override { return QStringLiteral("workbuddy"); }
    QList<TaskInfo> tasks() const override;

signals:
    void extensionEnabledChanged(bool enabled);

private slots:
    void onProgressFileTasks(const QJsonArray &tasks);
    void onSnapshotTasks(const QJsonArray &tasks);

private:
    void publish();
    // T-934：检测「新完成」的任务（上一轮非 Completed → 本轮 Completed），
    // 经总线发系统通知。只在边沿触发，轮询重复读到 completed 不会重复弹。
    void notifyNewlyCompleted(const QList<TaskInfo> &parsed);

    CapabilityBus *m_bus = nullptr;
    ProgressFileReader *m_progressReader = nullptr;
    DatabaseSnapshotReader *m_snapshotReader = nullptr;
    IpcClient *m_ipc = nullptr;
    QList<TaskInfo> m_tasks;
    bool m_enabled = false;
    bool m_initialized = false;
    // D-110：保护 m_tasks。list_tasks 工具在 worker 线程读（经 bus->allTasks→tasks()）
    // 与 GUI 线程进度文件轮询写（onProgressFileTasks）并发。
    mutable QMutex m_tasksMutex;
};

} // namespace DeskMate

#endif // WORKBUDDYLINKEXTENSION_H
