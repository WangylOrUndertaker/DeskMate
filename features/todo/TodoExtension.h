#ifndef TODOEXTENSION_H
#define TODOEXTENSION_H

#include <QObject>
#include <QHash>
#include <QMutex>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>

#include "interfaces/IFeature.h"
#include "integration/IScheduler.h"

namespace DeskMate {

class CapabilityBus;

// 待办提醒扩展（REQ-204 / T-204）。
//
// 定位：办公助手"从提醒走向待办"（ROADMAP M3）的第一个能力模块。
// 它只是宠物的众多扩展之一，通过 IFeature 注册进 ExtensionManager，
// 内核不引用本类——删除本目录后其余功能照常运行（架构 R5）。
//
// 数据模型：一条待办 = {id, title, dueAt(ISO 时间), reminded}
//   - 持久化到 ~/.workbuddy/pet-todos.json（QSaveFile 原子写，铁律 6）
//   - 未到期待办跨进程保留；已提醒的到期后自动清理
//
// 触发机制：到期 → CapabilityBus::postReminder（表现层显示气泡，T-281 起唯一出口）
//           完成 → CapabilityBus::notify（任务完成系统通知，T-934 接通，走开关抑制）
// 定时策略：按绝对到期时刻计算剩余毫秒数排程，而非累加 delay——
//   系统休眠期间 QTimer 不计时，唤醒后仍能按真实时间触发（评审风险②对策）。
class TodoExtension : public QObject, public IFeature
{
    Q_OBJECT
public:
    // 构造注入：不自行 new 任何内核/集成层对象（架构 R3）
    // T-934：sink 形参已删——INotificationSink 自 T-281 起无实现者、恒传 nullptr，
    // 通知统一走 CapabilityBus::notify()，不再需要第二条注入路径。
    TodoExtension(CapabilityBus *bus,
                  IScheduler *scheduler,
                  QObject *parent = nullptr);
    ~TodoExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 必须实现：持有 bus/scheduler/sink 指针（铁律 12）

    // ---- 待办操作（经命令通道 AppCore::handleCommand 调用）----
    // 添加待办；dueAt 为 ISO 时间。返回空表示失败（时间无效或已禁用）。
    QString add(const QString &title, const QDateTime &dueAt);
    // 删除待办；返回是否删除了存在的条目
    bool remove(const QString &id);
    // 标记待办**已完成**（T-281）：与 remove 的区别是语义，不是实现。
    // 用户点气泡上的"完成"表达的是"这件事我做完了"，而不是"我要删掉这条记录"。
    // 到点后的待办本来就会被清理，所以完成 = 直接删除并回报成功；
    // 单独留出这个方法是为了让表现层的意图能传达到能力层，而不是让 QML
    // 去调用一个叫 remove 的方法——那会让"完成"和"删除"在日志里无法区分。
    bool complete(const QString &id);
    // 列出全部待办（JSON 数组，供命令通道 todo-list 返回）
    QJsonArray listJson() const;
    // 当前待办数量
    int count() const;
    // 持久化文件路径（供 selftest 断言文件已落盘）
    static QString storagePath();

private slots:
    void onDue(const QString &id);

private:
    void load();
    void save();
    void scheduleAll();
    void cancelAll();

    CapabilityBus *m_bus = nullptr;
    IScheduler *m_scheduler = nullptr;

    struct Todo {
        QString id;
        QString title;
        QDateTime dueAt;
        bool reminded = false;
    };
    QHash<QString, Todo> m_todos;
    QHash<QString, int> m_timerIds;    // todoId -> scheduler taskId
    bool m_enabled = false;
    bool m_initialized = false;
    int m_nextId = 1;
    // D-110：保护 m_todos/m_timerIds/m_nextId。工具 worker 线程跑 create_todo/list_todos/
    // complete/remove 与 GUI 线程（待办页输入、定时器 onDue）并发。递归锁：
    // complete→remove、add→onDue→save 嵌套安全。
    mutable QMutex m_mutex{QMutex::Recursive};
};

} // namespace DeskMate

#endif // TODOEXTENSION_H
