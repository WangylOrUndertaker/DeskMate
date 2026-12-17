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

// 功能手册的能力表（REQ-277 / D-58）。
//
// 设计意图（用户原话）：
//   "支持查询什么你可以在右键菜单中增加一个查看功能的入口，比如一个表格形式……
//    但是这个表格需要进行分类……这个表格有点像用户手册，然后用户手册有支持配置，
//    不要全部都揉在一起"
//
// 所以这里只有**一张数据表**，界面按分类渲染。加能力 = 表里加一行，
// 不改 QML 任何一行——这是"后期也可以扩展"（用户原话）的落地方式。
//
// ---- 为什么是 C++ 而不是写在 QML 里 ----
// ① 飞书那三条能力已经在 FeishuCapabilities.cpp 里存在了。写第二份必然漂移，
//    而手册与实现对不上比没有手册更糟：用户照着说，程序没反应。
// ② 手册要能被自测断言。写在 QML 的 JS 数组里，C++ 自测够不着，
//    只能人肉看截图——而"条目少了一条"这种问题截图根本看不出来。
// ③ T-278 的网络查询、以后任何新能力，都往同一张表里加，
//    这样"能力"在本项目里只有一个事实源。
//
// ---- 关键取舍：分类是固定的，条目不是 ----
// 分类（时间提醒/网络查询/飞书办公/对话 AI）是用户明确要求的结构，写死为枚举。
// 条目则由各分类自己决定从哪来：飞书读 feishuCapabilities()，
// 其余读本文件的静态表。这样"加一个飞书能力"连本文件都不用改。
class FeatureManual : public QObject
{
    Q_OBJECT

public:
    // 一个分类下的一个能力条目。
    // 字段刻意保持最少：手册是给用户看的说明书，不是内部能力描述。
    struct Entry
    {
        QString id;         // 稳定标识（自测与去重用），如 "attendance"
        QString name;       // 显示名，如 "考勤打卡"
        QString summary;    // 一句话说明这个能力做什么
        QStringList examples;  // 用户可以直接照着说的话（至少 1 条）
        bool needsSetup = false; // 是否需要先开通（如飞书授权），决定是否显示"未开通"
        bool available = true;   // 当前是否可用（由调用方按真实状态填写）
    };

    struct Category
    {
        QString id;         // "reminder" / "web" / "feishu" / "ai" / "local"
        QString title;      // "时间提醒"
        QString subtitle;   // 一句话说明这一类用来做什么
    };

    // D-92：注入能力总线——"本地技能"分类的条目从工具注册表自动派生，
    // 新增插件注册工具后功能页自动多一行，无需改本文件（与飞书能力表同一模式）。
    explicit FeatureManual(CapabilityBus *bus = nullptr, QObject *parent = nullptr);
    ~FeatureManual() override;

    // 固定五个分类（顺序即界面顺序）。
    // 为什么用枚举式静态表而不是允许动态增删分类：
    // 用户要的是"分类"，稳定的分类结构本身就是手册的价值（用户知道去哪找）。
    // 允许动态增删会让每次加能力都重新组织界面，反而更难找。
    static const QVector<Category> &categories();

    // 取某个分类下的条目。
    // 飞书分类的条目从 feishuCapabilities() 动态生成（见 .cpp 里那段说明）。
    // 其余分类读本文件的静态表。
    // availableOverrides：id -> 是否可用，供 QML 按真实连接状态覆盖
    //   飞书未连接时，条目仍要显示（否则用户不知道有这个能力），
    //   但标记为"需先开通"——这是手册与设置页最重要的差别：
    //   设置页只显示已开通的，手册要显示全部，否则用户不会去开通。
    Q_INVOKABLE QVariantList entriesOf(const QString &categoryId) const;

    // 全部分类（供 QML Repeater 渲染页签）
    Q_INVOKABLE QVariantList categoriesForUi() const;

    // 全部条目的总数（自测用：断言"一条都没漏"）
    Q_INVOKABLE int totalEntryCount() const;

    // 按 id 找一条（自测与未来"点击条目"用）
    Q_INVOKABLE QVariantMap entryById(const QString &id) const;

signals:
    // 飞书连接状态变化时由外部调用，触发手册内"未开通/可用"文案刷新
    void entriesChanged();

public:
    // ---- 供 C++ 自测直接调用的静态入口 ----
    // 为什么还要一份静态版本：Q_INVOKABLE 版本要经 QML 或 metaobject 调用，
    // 断言失败时错误信息不直观。静态版本可以逐条打印，误差立即可见。
    static QVector<Entry> entriesFor(const QString &categoryId);
    static int totalCount();

private:
    // 把 Entry 转成 QML 好用的 map。集中在一处转换，
    // 避免每个 Q_INVOKABLE 各写一遍导致字段漏传（那种 bug 只在界面上表现为"少一行字"）
    static QVariantMap toMap(const Entry &e);

    // D-92："本地技能"分类条目从工具注册表派生（实例方法，需要 m_bus）。
    QVector<Entry> localEntries() const;
    // 实例版取条目：local 走注册表，其余走静态 entriesFor。
    QVector<Entry> entriesForInstance(const QString &categoryId) const;

    CapabilityBus *m_bus = nullptr;
};

} // namespace DeskMate

#endif // FEATUREMANUAL_H