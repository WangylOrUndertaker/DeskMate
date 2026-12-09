#ifndef ITASKSOURCE_H
#define ITASKSOURCE_H

#include <QString>
#include <QVariantMap>
#include <QDateTime>

namespace LingChong {

// 任务状态枚举（需求单 8.2）：与气泡/卡片图标一一对应
enum class TaskStatus {
    Running,    // 进行中
    Completed,  // 已完成
    Error,      // 出错
    Waiting     // 等待/禁用
};

// 单条任务的数据结构（需求单 8.1 schema）
struct TaskInfo {
    QString id;         // 任务唯一标识
    QString name;       // 任务名称
    TaskStatus status = TaskStatus::Running;
    int percent = 0;    // 0~100
    QString detail;     // 详细描述（可选）
    QString eta;        // 预计剩余时间（可选）
};

// task-source 扩展点接口：任何任务源扩展实现此接口即可驱动
// 内核通用的进度气泡/卡片组件（需求单 11.4），不依赖 WorkBuddy。
class ITaskSource
{
public:
    virtual ~ITaskSource() = default;

    // 任务源名称（气泡分组展示用）
    virtual QString sourceName() const = 0;

    // 拉取当前任务列表
    virtual QList<TaskInfo> tasks() const = 0;
};

} // namespace LingChong

#endif // ITASKSOURCE_H
