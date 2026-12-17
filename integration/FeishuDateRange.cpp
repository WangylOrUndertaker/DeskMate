#include "integration/FeishuDateRange.h"

#include <QRegularExpression>
#include <QStringList>
#include <QHash>

namespace DeskMate {
namespace {

// 中文数字 → 阿拉伯（0~99，够用于"近三天""十五号"）
int cnNum(const QString &s)
{
    static const QHash<QString, int> kMap = {
        {QStringLiteral("零"),0},{QStringLiteral("一"),1},{QStringLiteral("二"),2},
        {QStringLiteral("两"),2},{QStringLiteral("三"),3},{QStringLiteral("四"),4},
        {QStringLiteral("五"),5},{QStringLiteral("六"),6},{QStringLiteral("七"),7},
        {QStringLiteral("八"),8},{QStringLiteral("九"),9},{QStringLiteral("十"),10},
    };
    const QString t = s.trimmed();
    if (t.isEmpty()) return -1;
    bool ok = false;
    const int direct = t.toInt(&ok);
    if (ok) return direct;
    if (t == QStringLiteral("十")) return 10;
    if (t.startsWith(QStringLiteral("十"))) {
        const int ones = kMap.value(t.mid(1), -1);
        return ones < 0 ? -1 : 10 + ones;
    }
    if (t.endsWith(QStringLiteral("十"))) {
        const int tens = kMap.value(t.left(t.size() - 1), -1);
        return tens < 0 ? -1 : tens * 10;
    }
    if (t.contains(QStringLiteral("十"))) {
        const int p = t.indexOf(QStringLiteral("十"));
        const int tens = kMap.value(t.left(p), -1);
        const int ones = kMap.value(t.mid(p + 1), -1);
        if (tens < 0 || ones < 0) return -1;
        return tens * 10 + ones;
    }
    return kMap.value(t, -1);
}

// 周几字符 → 1..7（周一=1，周日=7，与国内习惯一致）
int weekdayNum(const QString &s)
{
    static const QHash<QString, int> kMap = {
        {QStringLiteral("一"),1},{QStringLiteral("二"),2},{QStringLiteral("三"),3},
        {QStringLiteral("四"),4},{QStringLiteral("五"),5},{QStringLiteral("六"),6},
        {QStringLiteral("日"),7},{QStringLiteral("天"),7},
        {QStringLiteral("1"),1},{QStringLiteral("2"),2},{QStringLiteral("3"),3},
        {QStringLiteral("4"),4},{QStringLiteral("5"),5},{QStringLiteral("6"),6},
        {QStringLiteral("7"),7},
    };
    return kMap.value(s, -1);
}

void setRange(const QDate &from, const QDate &to, QString *fromIso, QString *toIso)
{
    *fromIso = from.toString(Qt::ISODate);
    *toIso = to.toString(Qt::ISODate);
}

} // namespace

bool parseFeishuDateRange(const QString &text, const QDate &today,
                          QString *fromIso, QString *toIso)
{
    if (!fromIso || !toIso) return false;
    const QString t = text;
    // 周一为一周起点（国内习惯），Qt dayOfWeek：周一=1
    const int dow = today.dayOfWeek();
    const QDate thisMonday = today.addDays(-(dow - 1));

    // ---- ① 绝对日期区间：12月1号到10号 / 12月1日到12月10日 ----
    // 必须最先判：它最具体，且含"月/日"不会被后面的相对词误命中。
    static const QRegularExpression reRange(
        QStringLiteral("([0-9]{1,2})\\s*月\\s*([0-9]{1,2})\\s*[日号]?\\s*(?:到|至|-|~|—)\\s*"
                       "(?:([0-9]{1,2})\\s*月\\s*)?([0-9]{1,2})\\s*[日号]"));
    const auto mRange = reRange.match(t);
    if (mRange.hasMatch()) {
        const int mon1 = mRange.captured(1).toInt();
        const int day1 = mRange.captured(2).toInt();
        const int mon2 = mRange.captured(3).isEmpty() ? mon1 : mRange.captured(3).toInt();
        const int day2 = mRange.captured(4).toInt();
        QDate from(today.year(), mon1, day1);
        QDate to(today.year(), mon2, day2);
        if (from.isValid() && to.isValid()) {
            if (to < from) to = QDate(to.year() + 1, to.month(), to.day());  // 跨年
            setRange(from, to, fromIso, toIso);
            return true;
        }
    }

    // ---- ② 单日绝对日期：12月25日 / 12月25号 ----
    static const QRegularExpression reAbs(
        QStringLiteral("([0-9]{1,2})\\s*月\\s*([0-9]{1,2})\\s*[日号]"));
    const auto mAbs = reAbs.match(t);
    if (mAbs.hasMatch()) {
        const int mon = mAbs.captured(1).toInt();
        const int day = mAbs.captured(2).toInt();
        QDate d(today.year(), mon, day);
        if (d.isValid()) {
            if (d < today) d = QDate(today.year() + 1, mon, day);  // 已过去 → 明年
            setRange(d, d, fromIso, toIso);
            return true;
        }
    }

    // ---- ③ 周几（单日优先于整周！）：上周五 / 下周一 / 这周三 / 周三 ----
    // 关键：必须先判"周X"再判"上周/本周"整周。否则"上周五"含"上周"
    // 会命中整周规则返回 7 天——T-928 的核心缺陷。
    static const QRegularExpression reWeekday(
        QStringLiteral("(上|下|这|本)?\\s*(?:周|星期|礼拜)\\s*([一二三四五六日天1-7])"));
    const auto mW = reWeekday.match(t);
    if (mW.hasMatch()) {
        const QString which = mW.captured(1);
        const int target = weekdayNum(mW.captured(2));
        if (target > 0) {
            QDate base = thisMonday;
            if (which == QStringLiteral("上")) base = thisMonday.addDays(-7);
            else if (which == QStringLiteral("下")) base = thisMonday.addDays(7);
            // 这/本/无前缀 → 本周；若该日已过且无前缀，指下周（与待办解析一致）
            QDate d = base.addDays(target - 1);
            if (which.isEmpty() && d < today) d = d.addDays(7);
            setRange(d, d, fromIso, toIso);
            return true;
        }
    }

    // ---- ④ 相对日：今天/昨天/明天/后天/大后天 ----
    struct DayOff { const char *word; int days; };
    static const DayOff kDays[] = {
        { "大后天", 3 }, { "后天", 2 }, { "明天", 1 }, { "明日", 1 },
        { "今天", 0 }, { "今日", 0 }, { "昨天", -1 }, { "昨日", -1 },
    };
    for (const auto &d : kDays) {
        if (t.contains(QString::fromUtf8(d.word))) {
            const QDate day = today.addDays(d.days);
            setRange(day, day, fromIso, toIso);
            return true;
        }
    }

    // ---- ⑤ 近 N 天 / 前 N 天 / 最近 N 天 ----
    static const QRegularExpression reRecent(
        QStringLiteral("(?:最近|近|前)\\s*([0-9零一二两三四五六七八九十]+)\\s*天"));
    const auto mR = reRecent.match(t);
    if (mR.hasMatch()) {
        const int n = cnNum(mR.captured(1));
        if (n > 0) {
            setRange(today.addDays(-(n - 1)), today, fromIso, toIso);
            return true;
        }
    }

    // ---- ⑥ 整周：上周/本周（放在周几之后，确保"上周五"不被误命中）----
    if (t.contains(QStringLiteral("上周")) || t.contains(QStringLiteral("上个星期"))) {
        setRange(thisMonday.addDays(-7), thisMonday.addDays(-1), fromIso, toIso);
        return true;
    }
    if (t.contains(QStringLiteral("本周")) || t.contains(QStringLiteral("这周"))
        || t.contains(QStringLiteral("这星期")) || t.contains(QStringLiteral("这个星期"))) {
        setRange(thisMonday, today, fromIso, toIso);
        return true;
    }

    // ---- ⑦ 整月：上个月/本月 ----
    if (t.contains(QStringLiteral("上个月")) || t.contains(QStringLiteral("上月"))) {
        const QDate firstOfThis(today.year(), today.month(), 1);
        const QDate lastOfPrev = firstOfThis.addDays(-1);
        setRange(QDate(lastOfPrev.year(), lastOfPrev.month(), 1), lastOfPrev, fromIso, toIso);
        return true;
    }
    if (t.contains(QStringLiteral("这个月")) || t.contains(QStringLiteral("本月"))) {
        setRange(QDate(today.year(), today.month(), 1), today, fromIso, toIso);
        return true;
    }

    // ---- ⑧ N号（无月份）：15号 → 本月15号，已过则下月 ----
    static const QRegularExpression reDayOnly(QStringLiteral("([0-9]{1,2})\\s*号"));
    const auto mD = reDayOnly.match(t);
    if (mD.hasMatch()) {
        const int day = mD.captured(1).toInt();
        QDate d(today.year(), today.month(), day);
        if (d.isValid()) {
            if (d < today) {
                d = (today.month() == 12) ? QDate(today.year() + 1, 1, day)
                                          : QDate(today.year(), today.month() + 1, day);
            }
            if (d.isValid()) {
                setRange(d, d, fromIso, toIso);
                return true;
            }
        }
    }

    return false;   // 没有任何可识别的日期线索
}

QString feishuDateClarification()
{
    return QStringLiteral(
        "想查哪几天的？可以说「今天」「昨天」「上周五」「本周」「12月1号到10号」"
        "「最近7天」这样的说法。");
}

bool clampAttendanceRange(const QDate &today, QString *fromIso, QString *toIso,
                          QString *note)
{
    if (note)
        note->clear();
    if (!fromIso || !toIso)
        return false;

    const QDate kFloor(2019, 7, 1);          // 接口硬下界
    const QDate ceiling = today.addDays(-1);  // 上界=昨天（当天数据未同步完）

    QDate from = QDate::fromString(*fromIso, Qt::ISODate);
    QDate to   = QDate::fromString(*toIso, Qt::ISODate);
    if (!from.isValid() || !to.isValid())
        return false;

    const QDate origFrom = from, origTo = to;
    if (to > ceiling)
        to = ceiling;
    if (from < kFloor)
        from = kFloor;
    if (from > to)
        from = to;   // 整段都在未来：退化为可查的最后一天，下面 note 会说明

    if (from == origFrom && to == origTo)
        return false;   // 原区间合法，无需钳制

    *fromIso = from.toString(Qt::ISODate);
    *toIso   = to.toString(Qt::ISODate);

    if (note) {
        QStringList parts;
        if (origTo > ceiling) {
            // 关键：如实说明取不到哪几天，绝不静默少算（用户明确要求过）
            const QDate missFrom = origFrom > ceiling ? origFrom : ceiling.addDays(1);
            parts << QStringLiteral("飞书考勤接口目前只能查到 %1（当天数据尚未同步）。"
                                    "%2 至 %3 这段取不到，本次结果**不含**这几天，"
                                    "按天/按周汇总时请把它们当缺失区间，不要当成 0 工时。")
                         .arg(ceiling.toString(Qt::ISODate),
                              missFrom.toString(Qt::ISODate),
                              origTo.toString(Qt::ISODate));
        }
        if (origFrom < kFloor) {
            parts << QStringLiteral("接口最早只能查 %1，更早的取不到。")
                         .arg(kFloor.toString(Qt::ISODate));
        }
        parts << QStringLiteral("本次实际查询区间：%1 至 %2。")
                     .arg(*fromIso, *toIso);
        *note = parts.join(QStringLiteral("\n"));
    }
    return true;
}

} // namespace DeskMate
