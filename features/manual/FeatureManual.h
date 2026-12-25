#ifndef FEATUREMANUAL_H
#define FEATUREMANUAL_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace DeskMate {

class CapabilityBus;

// 功能手册的能力表（REQ-277 / D-58；D-100 分类规则重构）。
//
// ---- 统一分类规则（D-100 + D-101 扩展 + D-108 飞书通用化）----
// 分类只按**用户要做什么**（用途 / 使用场景）划分，固定五类，顺序即界面顺序：
//   todo   待办提醒 —— 设提醒、查待办、完成、删除
//   files  本地文件 —— 读文件、列目录、写文件、匹配规则
//   feishu 飞书办公 —— 查飞书已授权能力（考勤/待办/日历/云文档搜索等表内能力）
//   task   任务进度 —— 查当前跟踪的任务
//   web    网页读取 —— 给链接读正文、按关键词搜已配令牌站点
// 不再有「对话 AI」分类（对话不是清单里的一项功能，用户要求不展示）。
//
// ---- 条目从哪来：单一事实源，不手写 ----
//   · todo / files / task：条目 = 工具注册表里 category 等于本分类 id 的
//     localCallable 工具（title/description/examples 原样转述，与 /菜单、
//     意图匹配同源）。工具注册时声明一行 category 即自动归入对应分类。
//   · feishu：条目 = feishuCapabilities() 能力表逐行生成。能力表粒度比工具细
//     （一个 query_feishu 工具覆盖 3 类能力），故工具本身不重复成条，
//     避免「查飞书」与三条能力重复。
//   因此：加一个工具（声明 category）或加一条飞书能力，功能页自动多一条并
//   归到正确分类，本文件零改动；B9 门禁强制每个工具必须声明合法 category。
//
// ---- 为什么分类固定、条目动态 ----
// 稳定的分类结构本身就是手册的价值（用户知道去哪找）；条目则必须跟着
// 唯一事实源（工具注册表 / 飞书能力表）走，手写第二份必然漂移。
class FeatureManual : public QObject
{
    Q_OBJECT

public:
    // 一个分类下的一个能力条目。
    // 字段刻意保持最少：手册是给用户看的说明书，不是内部能力描述。
    struct Entry
    {
        QString id;         // 稳定标识（自测与去重用），如 "attendance" / "create_todo"
        QString name;       // 显示名，如 "考勤打卡"
        QString summary;    // 一句话说明这个能力做什么
        QStringList examples;  // 用户可以直接照着说的话（至少 1 条）
        bool needsSetup = false; // 是否需要先开通（如飞书授权），决定是否显示"需配置"
        bool available = true;   // 当前是否可用（未实现的能力不得展示为可用）
    };

    struct Category
    {
        QString id;         // "todo" / "files" / "feishu" / "task" / "web"
        QString title;      // "待办提醒"
        QString subtitle;   // 一句话说明这一类用来做什么
    };

    // 注入能力总线——工具类分类的条目从工具注册表自动派生。
    explicit FeatureManual(CapabilityBus *bus = nullptr, QObject *parent = nullptr);
    ~FeatureManual() override;

    // 固定四个分类（顺序即界面顺序）。
    static const QVector<Category> &categories();

    // 取某个分类下的条目（QML 侧调用）。
    Q_INVOKABLE QVariantList entriesOf(const QString &categoryId) const;

    // 全部分类（供 QML Repeater 渲染页签）
    Q_INVOKABLE QVariantList categoriesForUi() const;

    // 全部条目的总数（自测用：断言"一条都没漏"）
    Q_INVOKABLE int totalEntryCount() const;

    // 按 id 找一条（自测与未来"点击条目"用）
    Q_INVOKABLE QVariantMap entryById(const QString &id) const;

signals:
    // 工具注册表变化（插件启停）或飞书状态变化时触发，手册据此刷新
    void entriesChanged();

private:
    // 把 Entry 转成 QML 好用的 map。集中在一处转换，
    // 避免每个 Q_INVOKABLE 各写一遍导致字段漏传（只表现为"界面上少一行字"）。
    static QVariantMap toMap(const Entry &e);

    // 工具类分类：按 category 过滤工具注册表（顺序 = 注册顺序）。
    QVector<Entry> toolEntries(const QString &categoryId) const;
    // 飞书分类：遍历 feishuCapabilities() 动态生成。
    QVector<Entry> feishuEntries() const;
    // 分类 → 条目单一入口（所有 Q_INVOKABLE 都走这里，避免多处口径不一）。
    QVector<Entry> entriesForCategory(const QString &categoryId) const;

    CapabilityBus *m_bus = nullptr;
};

} // namespace DeskMate

#endif // FEATUREMANUAL_H
