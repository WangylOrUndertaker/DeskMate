#include "features/manual/FeatureManual.h"

#include "integration/FeishuCapabilities.h"
#include "core/CapabilityBus.h"
#include "interfaces/TextBridge.h"

namespace DeskMate {

namespace {

// ===================== 分类（固定 5 类，顺序即界面顺序）=====================
// D-100 统一分类规则 + D-101 扩展：五类 = 用户要做的五件事（待办提醒 / 本地文件 /
// 飞书办公 / 任务进度 / 网页读取）。分类 id 是工具 ToolSpec.category 的合法取值集合，
// 新增工具声明的 category 必须落在这五个里（check-capability-sync B9 强制）。

const QVector<FeatureManual::Category> &buildCategories()
{
    static const QVector<FeatureManual::Category> kCats = {
        // subtitle 的写法有讲究：用户看手册时最想知道的是"我该说什么"，
        // 不是"这功能怎么实现的"，所以每条都写成用户口吻。
        {QStringLiteral("todo"), QStringLiteral("待办提醒"),
         QStringLiteral("设提醒、查待办、标完成、删待办，输入 / 或直接说即可")},
        {QStringLiteral("files"), QStringLiteral("本地文件"),
         QStringLiteral("读文件、列目录，本地完成，无需配置 AI")},
        {QStringLiteral("feishu"), TextBridge::t("#000422"),
         QStringLiteral("查飞书已授权的能力（考勤/待办/日历/云文档搜索等），需要先在设置页开通")},
        {QStringLiteral("task"), TextBridge::t("#000423"),
         QStringLiteral("看当前正在跟踪的任务与进度")},
        // D-101：联网直读（用户给 URL 抓正文）。分类随能力落地而启用，
        // 不再是 D-100 时的"未实现不占位"。
        {QStringLiteral("web"), QStringLiteral("网页读取"),
         QStringLiteral("给链接读网页正文；配了令牌+检索模板的站点可按关键词搜")},
    };
    return kCats;
}

} // namespace

// ===================== 对外接口 =====================

const QVector<FeatureManual::Category> &FeatureManual::categories()
{
    return buildCategories();
}

FeatureManual::FeatureManual(CapabilityBus *bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
{
    // D-92：工具注册表变化（插件启停）时刷新手册，功能页条目随之增减。
    if (m_bus)
        connect(m_bus, &CapabilityBus::toolsChanged, this, &FeatureManual::entriesChanged);
}

FeatureManual::~FeatureManual() = default;

// 工具类分类（todo / files / task）：条目从工具注册表派生。
// 单一事实源：手册不重写能力，只转述 ToolSpec 的 title/description/examples。
QVector<FeatureManual::Entry> FeatureManual::toolEntries(const QString &categoryId) const
{
    QVector<Entry> out;
    if (!m_bus)
        return out;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable)
            continue;
        // D-100：按工具自己声明的 category 归位（未声明的工具不展示——B9 门禁
        // 在静态阶段就拦住"新增工具忘了声明分类"，这里只做按值过滤）。
        if (t.category != categoryId)
            continue;
        Entry e;
        e.id = t.name;
        e.name = t.title;
        e.summary = t.description;
        // D-93 / G-SRC：示例从 examples 派生同源（与 /菜单、兜底候选同一批），
        // 教的就能用；没有 examples 时退回纯命令 slashUsage。
        e.examples = t.examples;
        if (e.examples.isEmpty() && !t.slashUsage.isEmpty())
            e.examples.append(t.slashUsage);
        e.needsSetup = false;
        e.available = true;
        out.append(e);
    }
    return out;
}

// 飞书分类：条目从能力表 feishuCapabilities() 逐行生成，不在这里重写一遍。
//
// 为什么必须读能力表（T-275 的教训）：飞书关键词表与设置页能力清单曾经是
// 两份数据，改一份另一份不跟着变，手册教用户说「任务」而词表已删掉——
// 用户照说没反应，还以为功能坏了。现在唯一事实源是 FeishuCapabilities.cpp，
// 加一条能力手册自动多一行。
//
// 为什么 query_feishu 工具不单独成条：它是飞书已授权能力的统一入口，粒度比
// 能力表粗；能力表已经逐条列出表内能力（考勤/待办/日历/云文档搜索等），再列一条「查飞书」
// 就是同义重复（D-100 去重规则）。
QVector<FeatureManual::Entry> FeatureManual::feishuEntries() const
{
    QVector<Entry> out;
    for (const FeishuCapability &c : feishuCapabilities()) {
        Entry e;
        e.id = c.id;
        e.name = c.displayName;
        e.summary = c.description;
        // 示例话术由该能力的关键词拼出来，而不是另写一份——
        // "手册教你说的话"与"程序真正认的词"必然是同一批。
        for (const QString &kw : c.keywords) {
            if (kw.isEmpty())
                continue;
            e.examples.append(TextBridge::t("#000424").arg(kw));
        }
        if (e.examples.isEmpty())
            e.examples.append(TextBridge::t("#000424").arg(c.displayName));
        e.needsSetup = true;   // 飞书能力全部要先授权
        e.available = true;    // 能力已实现；是否已连接由设置页/对话侧按真实状态处理
        out.append(e);
    }
    return out;
}

QVector<FeatureManual::Entry> FeatureManual::entriesForCategory(const QString &categoryId) const
{
    if (categoryId == QLatin1String("feishu"))
        return feishuEntries();
    return toolEntries(categoryId);
}

QVariantMap FeatureManual::toMap(const Entry &e)
{
    // 逐字段显式赋值而不是循环 metaobject：字段少，显式写更不容易漏，
    // 且漏了会在下面的注释里一眼看出来（漏字段的 bug 只表现为"界面上少一行字"）。
    QVariantMap m;
    m.insert(QStringLiteral("id"), e.id);
    m.insert(QStringLiteral("name"), e.name);
    m.insert(QStringLiteral("summary"), e.summary);
    m.insert(QStringLiteral("examples"), e.examples);
    m.insert(QStringLiteral("needsSetup"), e.needsSetup);
    m.insert(QStringLiteral("available"), e.available);
    return m;
}

QVariantList FeatureManual::entriesOf(const QString &categoryId) const
{
    QVariantList out;
    const QVector<Entry> es = entriesForCategory(categoryId);
    out.reserve(es.size());
    for (const Entry &e : es)
        out.append(toMap(e));
    return out;
}

QVariantList FeatureManual::categoriesForUi() const
{
    QVariantList out;
    for (const Category &c : categories()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), c.id);
        m.insert(QStringLiteral("title"), c.title);
        m.insert(QStringLiteral("subtitle"), c.subtitle);
        // 带上条目数，页签上直接显示"待办提醒 (4)"——
        // 用户不用点进去就知道每类有多少东西，这是手册类界面的基本要求。
        m.insert(QStringLiteral("count"), entriesForCategory(c.id).size());
        out.append(m);
    }
    return out;
}

int FeatureManual::totalEntryCount() const
{
    int n = 0;
    for (const Category &c : categories())
        n += entriesForCategory(c.id).size();
    return n;
}

QVariantMap FeatureManual::entryById(const QString &id) const
{
    for (const Category &c : categories()) {
        for (const Entry &e : entriesForCategory(c.id)) {
            if (e.id == id)
                return toMap(e);
        }
    }
    return {};
}

} // namespace DeskMate
