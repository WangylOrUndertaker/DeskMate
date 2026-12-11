#include "integration/FeishuCapabilities.h"

namespace SpiritPet {

const QVector<FeishuCapability> &feishuCapabilities()
{
    // 本期落地 3 项（REQ-232 §2.2）。加能力就在此追加一行。
    // 注意：scopes 必须与该接口的官方权限码完全一致，否则授权指引会误导用户。
    static const QVector<FeishuCapability> table = {
        {
            QStringLiteral("attendance"),
            QStringLiteral("考勤打卡"),
            QStringLiteral("查询指定日期范围内每天的真实上下班打卡时间"),
            {QStringLiteral("attendance:task:readonly")},
            // 关键词覆盖用户口语：工时是"拿到打卡后自己算"的诉求，本质仍查考勤
            {QStringLiteral("考勤"), QStringLiteral("打卡"), QStringLiteral("上下班"),
             QStringLiteral("工时"), QStringLiteral("出勤"), QStringLiteral("加班")},
            true,   // 需要日期区间
            true,
        },
        {
            QStringLiteral("todo"),
            QStringLiteral("我的待办"),
            QStringLiteral("列出我名下的飞书任务（待办）"),
            {QStringLiteral("task:task:read")},
            {QStringLiteral("待办"), QStringLiteral("任务"), QStringLiteral("todo"),
             QStringLiteral("要做的事")},
            false,
            true,
        },
        {
            QStringLiteral("calendar"),
            QStringLiteral("我的日历"),
            QStringLiteral("列出我的飞书日历"),
            {QStringLiteral("calendar:calendar:read")},
            {QStringLiteral("日历"), QStringLiteral("日程"), QStringLiteral("会议"),
             QStringLiteral("安排")},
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

} // namespace SpiritPet
