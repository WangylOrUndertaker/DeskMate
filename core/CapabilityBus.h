#ifndef CAPABILITYBUS_H
#define CAPABILITYBUS_H

#include <QObject>
#include <QVariantMap>
#include <functional>
#include "interfaces/ITaskSource.h"

namespace SpiritPet {

// 能力总线（需求单 11.4）：内核与扩展之间的通信中枢。
// 扩展通过总线注册扩展点（task-source / actions / notifications 等），
// 内核 UI 组件从总线获取数据，不直接引用任何扩展。
class CapabilityBus : public QObject
{
    Q_OBJECT
public:
    // task-source 注册句柄
    struct TaskSourceHandle {
        QString sourceId;
    };

    explicit CapabilityBus(QObject *parent = nullptr);

    // ---- task-source 扩展点 ----
    // 注册任务源；返回句柄用于注销。重复 sourceId 将覆盖旧注册。
    TaskSourceHandle registerTaskSource(const QString &sourceId,
                                        std::function<QList<TaskInfo>()> provider);
    void unregisterTaskSource(const QString &sourceId);

    // 汇总所有已注册任务源的任务（供气泡/卡片使用）
    QList<TaskInfo> allTasks() const;
    bool hasTaskSources() const;

    // ---- notifications 扩展点 ----
    // 发送轻提示（走统一通知管线，尊重用户通知开关设置）
    void notify(const QString &extensionId, const QString &title, const QString &body);

    // ---- reminders 扩展点 ----
    // 发布一条"到点提醒"（由能力层扩展调用，如 features/todo）。
    // 内核只负责转发信号，不感知提醒来源；表现层据此显示气泡。
    void postReminder(const QString &id, const QString &title, const QString &body);

    // 清除当前显示的提醒（提醒被确认或撤销时由扩展调用）
    void clearReminder(const QString &id);

signals:
    // 任务数据变化（扩展调用 emitTasksChanged 触发）
    void tasksChanged();
    void notificationPosted(const QString &extensionId, const QString &title, const QString &body);
    // 到点提醒（表现层显示气泡）；reminderCleared 后表现层应收起气泡
    void reminderPosted(const QString &id, const QString &title, const QString &body);
    void reminderCleared(const QString &id);

public slots:
    // 供扩展在其数据变化时调用
    void emitTasksChanged();

private:
    struct TaskSourceEntry {
        QString sourceId;
        std::function<QList<TaskInfo>()> provider;
    };
    QList<TaskSourceEntry> m_taskSources;
};

} // namespace SpiritPet

#endif // CAPABILITYBUS_H
