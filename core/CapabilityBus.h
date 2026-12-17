#ifndef CAPABILITYBUS_H
#define CAPABILITYBUS_H

#include <QObject>
#include <QVariantMap>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include "interfaces/ITaskSource.h"

namespace DeskMate {

// 能力总线（需求单 11.4）：内核与扩展之间的通信中枢。
// 扩展通过总线注册扩展点（task-source / actions / notifications / tools 等），
// 内核 UI 组件从总线获取数据，不直接引用任何扩展。
class CapabilityBus : public QObject
{
    Q_OBJECT
public:
    // task-source 注册句柄
    struct TaskSourceHandle {
        QString sourceId;
    };

    // ---- tools 扩展点（D-92 / T-975）----
    // 工具 = 能力的唯一事实源。同一份声明供两条路径消费：
    //   ① AI 路径：ConversationExtension 把声明转成 OpenAI function calling 的 tools，
    //      模型决定调用 → invokeTool 执行 → 结果回传模型续答；
    //   ② 本地路径：对话框 /技能菜单列出 localCallable 的工具，无 AI 也能执行。
    // 插件在 initialize() 注册、setEnabled(false)/shutdown() 注销——
    // 扩展开关即工具可见性开关（权限口径：自研默认放行 + 设置可关）。
    struct ToolSpec {
        QString name;          // 模型用稳定英文名，如 "read_file"（全局唯一）
        QString title;         // 中文显示名，如 "读取文件"（/菜单与功能页用）
        QString description;   // 给模型看的能力说明（何时该调、参数语义），精炼一句话
        QJsonObject paramsJson; // JSON-Schema 参数声明（OpenAI tools 格式，模型侧）
        // ---- D-100：功能页分类（G-CAT）----
        // 必须取自 FeatureManual::categories() 的 id 之一（todo/files/task/feishu）。
        // 功能页条目不再手写：工具声明 category 即自动归入对应分类（B9 门禁强制，
        // 空值或非法 id 直接拒提交；新增工具 = 声明 category 一行，页面自动多一条）。
        QString category;
        // ---- D-93：本地智能匹配声明（人侧，与 paramsJson 同源一次写清）----
        QStringList aliases;   // 命令别名，如 read_file:[读文件,打开文件]；/命令识别用
        // ---- D-95：意图匹配语料（IntentResolver 消费，新插件声明即获匹配）----
        QStringList synonyms;  // 同义/近义表述（读/打开/查看/瞧/看…），离线匹配用
        QStringList examples;  // 真实可执行示例话术（菜单/功能页/兜底候选同源派生）
        // params：每项 {name, kind, description}。kind=path（正则提取路径 token）
        // 或 nl（取剩余自然语言）。本地参数提取按 kind 抓取，**不整串吞**。
        QJsonArray params;
        bool localCallable = true;  // 是否允许无 AI 时经 /菜单本地执行
        QString slashUsage;    // /菜单选中后填入输入框的命令（D-93 起纯命令如 "/读取文件"，不填占位符）
        // directResult=true：执行结果**直呈用户**，不经模型转述（防编造，D-80 原则）。
        // create_todo/list_tasks 用；read_file 等取数工具为 false（模型据实组织答案）。
        bool directResult = false;
        std::function<QJsonObject(const QJsonObject &args)> handler;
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

    // ---- tools 扩展点方法（D-92）----
    // 注册工具；重复 name 覆盖旧注册（与 task-source 同语义）。
    void registerTool(const ToolSpec &spec);
    void unregisterTool(const QString &name);
    QList<ToolSpec> tools() const;
    const ToolSpec *findTool(const QString &name) const;
    // 执行工具：name 不存在 → {ok:false,error:"未知工具"}；handler 抛异常由调用方兜。
    QJsonObject invokeTool(const QString &name, const QJsonObject &args) const;
    // 供 /菜单与功能页：localCallable 工具的展示列表（QML 可直接用的 QVariantList）。
    QVariantList localToolList() const;

    // ---- D-93：通用智能匹配（命令识别 + 参数提取，各层单一职责）----
    // 命令识别：word 先 title 精确、再 aliases 包含、再 name 精确；只匹配 localCallable。
    // 返回匹配的工具 name；无匹配返回空串。
    QString resolveCommand(const QString &word) const;
    // 参数提取：按 spec.params 的 kind 从混合文本 argStr 抓取，**不整串吞**。
    //   kind=path：正则提取首个路径 token（盘符/UNC/引号包裹，支持含空格）；
    //   kind=nl ：取去掉已提取路径后的剩余自然语言。
    // 返回 {args: {name:value}, leftover: 剩余问句文本}。
    QJsonObject extractArgs(const ToolSpec &spec, const QString &argStr) const;

signals:
    // 任务数据变化（扩展调用 emitTasksChanged 触发）
    void tasksChanged();
    void notificationPosted(const QString &extensionId, const QString &title, const QString &body);
    // 到点提醒（表现层显示气泡）；reminderCleared 后表现层应收起气泡
    void reminderPosted(const QString &id, const QString &title, const QString &body);
    void reminderCleared(const QString &id);
    // 工具注册表变化（/菜单与功能页据此刷新）
    void toolsChanged();

public slots:
    // 供扩展在其数据变化时调用
    void emitTasksChanged();

private:
    struct TaskSourceEntry {
        QString sourceId;
        std::function<QList<TaskInfo>()> provider;
    };
    QList<TaskSourceEntry> m_taskSources;
    QList<ToolSpec> m_tools;   // 注册顺序即展示顺序（插件注册顺序由组合根登记表决定）
};

} // namespace DeskMate

#endif // CAPABILITYBUS_H
