#include "features/manual/FeatureManual.h"

#include "integration/FeishuCapabilities.h"
#include "core/CapabilityBus.h"

namespace DeskMate {

namespace {

// ===================== 分类（固定 5 类，顺序即界面顺序）=====================

const QVector<FeatureManual::Category> &buildCategories()
{
    static const QVector<FeatureManual::Category> kCats = {
        // subtitle 的写法有讲究：用户看手册时最想知道的是"我该说什么"，
        // 不是"这功能怎么实现的"。所以每一条都写成"你可以说……"的口吻。
        {QStringLiteral("reminder"), QStringLiteral("时间提醒"),
         QStringLiteral("说到点该做的事，到点会弹气泡提醒你")},
        {QStringLiteral("local"), QStringLiteral("本地技能"),
         QStringLiteral("读文件、列目录、设提醒、查任务，输入 / 即可使用，无需配置 AI")},
        {QStringLiteral("web"), QStringLiteral("网络查询"),
         QStringLiteral("查实时信息，结果来自固定站点，查不到就直说查不到")},
        {QStringLiteral("feishu"), QStringLiteral("飞书办公"),
         QStringLiteral("查你自己的考勤、待办、日历，需要先在下面开通")},
        {QStringLiteral("ai"), QStringLiteral("对话 AI"),
         QStringLiteral("其他任何问题，直接问就行")},
    };
    return kCats;
}

// ===================== 各分类的静态条目 =====================
//
// 只有"时间提醒 / 网络查询 / 对话 AI"在这里写条目；飞书那条特殊，见 entriesFor()。
//
// 示例话术的写法要求（这是本文件最重要的一条自律）：
//   **示例必须是程序真的能听懂的话**，不是"我们希望用户这么说的话"。
//   写一条程序不认识的示例，用户照着说没反应，比不写示例更糟——
//   手册存在的意义就是让人不用试错。

QVector<FeatureManual::Entry> reminderEntries()
{
    // 与 TodoIntent 的动作词表对齐。刻意不在这里重列动作词，
    // 而是写"能落地的完整句子"——词表是内部概念，用户不关心。
    //
    // 但有一处必须与实现保持一致：**必须同时有时间 + 事由**才直接建，
    // 缺一个会反问。所以示例全部写成"时间 + 事由"的完整句，
    // 并在 summary 里把"缺什么会问你"这件事说清楚。
    return {
        {
            QStringLiteral("todo-create"),
            QStringLiteral("定时提醒"),
            QStringLiteral("一句话说清「什么时候、做什么」就会建好；只说了时间没说做什么，会先问你"),
            {QStringLiteral("明天九点提醒我交周报"),
             QStringLiteral("下午三点半提醒我给客户打电话"),
             QStringLiteral("20分钟后提醒我看一下炉子")},
            false,
            true,
        },
        {
            QStringLiteral("todo-converse"),
            QStringLiteral("说一半也能接"),
            QStringLiteral("说「提醒我交周报」会反问什么时候；你回一句时间它就补上，不用从头再说"),
            {QStringLiteral("提醒我交周报"),
             QStringLiteral("明天九点")},
            false,
            true,
        },
    };
    // 这里原来还有第三条「看还剩哪些待办」，示例写的是
    // 「我还有哪些待办」「把明天九点那个删掉」——**已删除**。
    //
    // 原因：`TodoIntent.cpp` 的动作词表里只有"建"这一类
    //（提醒我／记得／别忘／叫我／帮我记／加个待办…），
    // **没有"列出"也没有"删除"**。也就是说这两句话程序根本听不懂。
    //
    // 这正是本文件头注释里明令禁止的事：手册写了程序不认识的说法，
    // 用户照着说没反应，比手册里不写这一条更糟——他会以为功能坏了。
    // 想要这条，得先给 TodoIntent 加"列出/删除"词表，那是另一个任务（不是本页的事）。
    //
    // 教训值得留着：写手册的人很容易凭"这软件应该能这样用"去写示例，
    // 而唯一可靠的做法是**照着词表写**，或者干脆让词表来生成（飞书那类就是这么做的）。
}

QVector<FeatureManual::Entry> webEntries()
{
    // T-278 尚未实现，这里**如实标注为未开通**，而不是先把条目写上假装能用。
    //
    // 为什么不"先占位写上去"：手册里写了"可以查天气"，用户说了没反应，
    // 这正是 T-276 要避免的失败模式（以为办成了，实际没做）。
    // 但也不能完全不显示——用户需要知道"这个能力规划了、还没做"。
    // 所以 available=false，界面显示为灰色的"开发中"。
    return {
        {
            QStringLiteral("web-weather"),
            QStringLiteral("天气"),
            QStringLiteral("查指定城市的实时天气与今日温度"),
            {QStringLiteral("今天北京天气怎么样"),
             QStringLiteral("明天上海会下雨吗")},
            false,
            false,
        },
        {
            QStringLiteral("web-exchange"),
            QStringLiteral("汇率"),
            QStringLiteral("查常见货币对人民币的实时汇率"),
            {QStringLiteral("现在美元兑人民币多少"),
             QStringLiteral("日元汇率")},
            false,
            false,
        },
        {
            QStringLiteral("web-date"),
            QStringLiteral("日期计算"),
            QStringLiteral("算两个日期差几天、某天是星期几（纯本地计算，不用联网）"),
            {QStringLiteral("距离元旦还有多少天"),
             QStringLiteral("2027年3月1日是星期几")},
            false,
            false,
        },
        {
            QStringLiteral("web-news"),
            QStringLiteral("新闻热榜"),
            QStringLiteral("看固定站点的今日热榜标题，不做全网搜索"),
            {QStringLiteral("今天有什么新闻")},
            false,
            false,
        },
    };
}

QVector<FeatureManual::Entry> aiEntries()
{
    return {
        {
            QStringLiteral("ai-chat"),
            QStringLiteral("自由对话"),
            QStringLiteral("上面几类没覆盖的问题，都可以直接问；支持发图片一起问"),
            {QStringLiteral("帮我解释一下这段报错"),
             QStringLiteral("把这段话改得客气一点")},
            false,
            true,
        },
    };
}

} // namespace

// ===================== 对外接口 =====================

const QVector<FeatureManual::Category> &FeatureManual::categories()
{
    return buildCategories();
}

QVector<FeatureManual::Entry> FeatureManual::entriesFor(const QString &categoryId)
{
    if (categoryId == QLatin1String("reminder"))
        return reminderEntries();
    if (categoryId == QLatin1String("web"))
        return webEntries();
    if (categoryId == QLatin1String("ai"))
        return aiEntries();

    if (categoryId == QLatin1String("feishu")) {
        // 飞书条目**从能力表动态生成**，不在这里重写一遍。
        //
        // 这是整个文件最关键的一个决定。理由是 T-275 的教训：
        // 飞书关键词表与"设置页展示的能力清单"曾经是两份数据，
        // 改了一份另一份不会跟着变，于是手册教用户说「任务」，
        // 而词表里「任务」已被删掉——用户照说没反应，还以为功能坏了。
        //
        // 现在只有一份事实源：FeishuCapabilities.cpp 的 table。
        // 加一个飞书能力，手册自动多一行，无需改本文件。
        QVector<Entry> out;
        for (const FeishuCapability &c : feishuCapabilities()) {
            Entry e;
            e.id = c.id;
            e.name = c.displayName;
            e.summary = c.description;
            // 示例话术由该能力的**关键词**拼出来，而不是另写一份。
            // 这样"手册教你说的话"与"程序真正认的词"必然是同一批——
            // 用户照着手册说，一定命中。这是本字段唯一正确的来源。
            //
            // 句式固定为"查 + 关键词"：飞书能力全部是查询类（readOnly），
            // "查我的考勤"这种说法最接近真实用户口语（E20 里用的就是这种）。
            for (const QString &kw : c.keywords) {
                if (kw.isEmpty())
                    continue;
                e.examples.append(QStringLiteral("查我的%1").arg(kw));
            }
            if (e.examples.isEmpty())
                e.examples.append(QStringLiteral("查我的%1").arg(c.displayName));
            e.needsSetup = true;   // 飞书能力全部要先授权
            // available 的**真实值由 QML 按 feishu.connected 覆盖**（见 entriesOf 的说明）。
            // 这里给 true 只是"静态层面它已实现"，不代表此刻可用。
            e.available = true;
            out.append(e);
        }
        return out;
    }

    return {};
}

int FeatureManual::totalCount()
{
    int n = 0;
    for (const Category &c : categories())
        n += entriesFor(c.id).size();
    return n;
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

// D-92："本地技能"条目从工具注册表派生——新增插件注册工具后自动多一行。
// 与飞书能力表同一"单一事实源"模式：手册不重写能力，只转述注册表。
QVector<FeatureManual::Entry> FeatureManual::localEntries() const
{
    QVector<Entry> out;
    if (!m_bus)
        return out;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable)
            continue;
        Entry e;
        e.id = t.name;
        e.name = t.title;
        e.summary = t.description;   // D-93：精炼一句话说明
        // D-93：示例=纯命令（"/读取文件"），不写 <占位符> 模板。
        // 用户输入 / 即弹菜单，补路径/问句后解析器按 kind 提取，照着说就能跑。
        if (!t.slashUsage.isEmpty())
            e.examples.append(t.slashUsage);
        e.needsSetup = false;   // 本地技能无需配置
        e.available = true;
        out.append(e);
    }
    return out;
}

QVector<FeatureManual::Entry> FeatureManual::entriesForInstance(const QString &categoryId) const
{
    if (categoryId == QLatin1String("local"))
        return localEntries();
    return entriesFor(categoryId);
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
    const QVector<Entry> es = entriesForInstance(categoryId);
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
        // 带上条目数，页签上直接显示"时间提醒 (3)"——
        // 用户不用点进去就知道每类有多少东西，这是手册类界面的基本要求
        m.insert(QStringLiteral("count"), entriesForInstance(c.id).size());
        out.append(m);
    }
    return out;
}

int FeatureManual::totalEntryCount() const
{
    int n = 0;
    for (const Category &c : categories())
        n += entriesForInstance(c.id).size();
    return n;
}

QVariantMap FeatureManual::entryById(const QString &id) const
{
    for (const Category &c : categories()) {
        for (const Entry &e : entriesForInstance(c.id)) {
            if (e.id == id)
                return toMap(e);
        }
    }
    return {};
}

} // namespace DeskMate