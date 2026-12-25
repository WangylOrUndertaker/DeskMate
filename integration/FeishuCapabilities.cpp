#include "integration/FeishuCapabilities.h"
#include "interfaces/TextBridge.h"
#include "interfaces/TextCatalog.h"

namespace DeskMate {

const QVector<FeishuCapability> &feishuCapabilities()
{
    // 表内能力（REQ-232 §2.2 起落地考勤/待办/日历）。加能力就在此追加一行
    // （用户拍板后再加，不擅自逐条适配——D-108）。
    // 注意：scopes 必须与该接口的官方权限码完全一致，否则授权指引会误导用户。
    //
    // D-56（2026-12-14）关键词准入标准——**加词之前先看这一行**：
    //   一个词如果"脱离飞书语境也极常用"，就**不能**单独作为触发条件。
    //   反例（原来就在这里，已删）：`任务`、`安排`——用户说「我今天的任务好多」
    //   「这个安排挺好」被拽去查飞书待办和日历时，会显得这个软件"乱猜"。
    //   正例（可保留）：`打卡`、`考勤`、`出勤`——这些词几乎只在考勤语境出现。
    //   如果一个能力只剩通用词能描述它，宁可不做关键词，也不要让它乱触发。
    static const QVector<FeishuCapability> table = {
        {
            QStringLiteral("attendance"),
            TextBridge::t("#000435"),
            QStringLiteral("查询指定日期范围内每天的真实上下班打卡时间"),
            {QStringLiteral("attendance:task:readonly")},
            // 关键词覆盖用户口语：工时是"拿到打卡后自己算"的诉求，本质仍查考勤。
            // 这一组都是考勤专有词，安全性高，保留原样。
            {QStringLiteral("考勤"), QStringLiteral("打卡"), QStringLiteral("上下班"),
             QStringLiteral("出勤"), QStringLiteral("加班"), QStringLiteral("工时")},
            true,   // 需要日期区间
            true,
        },
        {
            QStringLiteral("todo"),
            TextBridge::t("#000436"),
            QStringLiteral("列出我名下的飞书任务（待办）"),
            {QStringLiteral("task:task:read")},
            // `任务` 是通用词（"我今天的任务好多"），已删。
            // 保留的 `待办`/`todo` 有明确指向性：日常中文很少把"待办"用在非清单语境。
            {QStringLiteral("待办"), QStringLiteral("todo")},
            false,
            true,
        },
        {
            QStringLiteral("calendar"),
            TextBridge::t("#000437"),
            QStringLiteral("列出我的飞书日历"),
            {QStringLiteral("calendar:calendar:read")},
            // `安排` 是通用词（"这个安排挺好"），已删。
            // `会议`/`日程`/`日历` 都在"查日程"语境，保留。
            {QStringLiteral("日历"), QStringLiteral("日程"), QStringLiteral("会议")},
            false,
            true,
        },
        {
            QStringLiteral("docsearch"),
            TextBridge::t("#000571"),
            Text::Conv::kFeishuDocSearchToolDesc,
            // 搜索云文档：接口 POST /open-apis/search/v2/doc_wiki/search（T-1035 调研确认）
            // only_title=false 即按正文全文检索，同时覆盖云文档与知识库（见 FeishuDocSearch）。
            {QStringLiteral("search:docs:read")},
            // D-56 准入：`文档`/`资料` 是通用词（"文档怎么写"），不能单独触发；
            // 保留的 `云文档`/`知识库`/`飞书文档` 指向明确。
            {QStringLiteral("云文档"), QStringLiteral("知识库"), QStringLiteral("飞书文档")},
            false,
            true,
        },
    };
    return table;
}

const FeishuCapability *findFeishuCapability(const QString &id)
{
    for (const FeishuCapability &c : feishuCapabilities()) {
        if (c.id == id)
            return &c;
    }
    return nullptr;
}

QString matchFeishuIntent(const QString &text)
{
    // 极简关键词匹配，不追求语义理解——目的是"不依赖模型也能查"。
    // 命中多个能力时取"关键词更长"的那个（更具体的说法优先），
    // 例如"我的待办任务"里 "待办" 与 "任务" 都属 todo，不影响；
    // 但"这周会议安排"同时含"会议"和"安排"，都指向 calendar，也不冲突。
    const QString t = text.toLower();
    QString best;
    int bestLen = 0;
    for (const FeishuCapability &c : feishuCapabilities()) {
        for (const QString &kw : c.keywords) {
            if (kw.isEmpty())
                continue;
            if (t.contains(kw.toLower()) && kw.size() > bestLen) {
                best = c.id;
                bestLen = kw.size();
            }
        }
    }
    return best;
}

bool isFeishuStatusQuery(const QString &text)
{
    const QString t = text.toLower();

    // D-56（2026-12-14）：这里原来写的是
    //     if (!mentionsFeishu && !mentionsConnect) return false;
    // 语义是"两个都没提到才否决"，等价于"提到'连'就放行"——
    // 于是用户随口说「连接」时，mentionConnect 因含"连"成立，通过第一关；
    // 紧接着状态词表里又有「连接」，一词自相命中，直接返回 true。
    // 用户原话：「我说连接这个词语，其实跟飞书没有任何关系，它自动就跟飞书关联在一起了」。
    //
    // 正确语义只能是「必须提到飞书」：授权/接入/连接这些动词离开具体对象毫无指向性，
    // 单独成立不能作为判据。所以这里用 mentionsFeishu 单条件，mentionsConnect 不参与放行。
    const bool mentionsFeishu = t.contains(QStringLiteral("飞书"))
                                || t.contains(QStringLiteral("feishu"));
    if (!mentionsFeishu)
        return false;

    // 提到飞书之后，才判断这句话是不是在问"状态"而不是在问"数据"。
    // 「连接」留在这里是安全的：它已被上面的 mentionsFeishu 兜住归属，
    // 只有句中真的出现「飞书」时才会走到这里。删掉它反而会漏掉「飞书连接」这种说法。
    static const QStringList kStateWords = {
        QStringLiteral("连上"), QStringLiteral("连接"), QStringLiteral("接入"),
        QStringLiteral("授权"), QStringLiteral("成功"), QStringLiteral("好了"),
        QStringLiteral("能连"), QStringLiteral("通不"), QStringLiteral("通了"),
        QStringLiteral("可用"), QStringLiteral("能用"), QStringLiteral("状态"),
        QStringLiteral("有没有连"), QStringLiteral("连上没有"),
    };
    for (const QString &w : kStateWords) {
        if (t.contains(w))
            return true;
    }
    return false;
}

} // namespace DeskMate
