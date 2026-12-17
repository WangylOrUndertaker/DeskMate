#include "TodoIntent.h"

#include <QRegularExpression>
#include <QStringList>
#include <QHash>
#include <QTime>
#include <algorithm>

namespace DeskMate {
namespace {

// ============================================================================
// 单一事实源（T-942 / D-79，REQ-004 第①步）
//
// 原来动作词、相对日、周几正则、时长正则、strip 词表散在多处且手工抄两份，
// 加一个说法要改 1~4 处、漏改不报错（T-925 曾因此 title=[1s下班]）。
// 现在全部集中在这张表里：解析（parseTimeExpression）与剥离（stripAll）
// **消费同一份数据**，加词只改一处，两边自动同步。
//
// 准入标准（D-56 / T-275）：脱离提醒语境也极常用的词不许进动作词表。
// ============================================================================

// 动作词：出现其一才认为"用户想建待办"。
const QStringList &actionWords()
{
    static const QStringList kWords = {
        QStringLiteral("提醒我"), QStringLiteral("提醒一下"),
        QStringLiteral("记得"), QStringLiteral("别忘"),
        QStringLiteral("叫我"), QStringLiteral("帮我记"),
        QStringLiteral("设个提醒"), QStringLiteral("设置提醒"),
        QStringLiteral("加个待办"), QStringLiteral("建个待办"),
    };
    return kWords;
}

// 相对日：词 → 天数偏移。长的先匹配（大后天 > 后天 > 明天）。
// T-942 补「明早/明晚/今晚/今早」——原来不在表里，残渣漏进标题（静默错）。
struct DayOffset { const char *word; int days; };
const DayOffset kDayOffsets[] = {
    { "大后天", 3 }, { "后天", 2 },
    { "明早", 1 }, { "明晚", 1 }, { "明天", 1 }, { "明日", 1 },
    { "今晚", 0 }, { "今早", 0 }, { "今天", 0 }, { "今日", 0 },
};

// 时段前缀（用于时钟修正与 strip）。明早/今晚 等已含日偏移，这里只管"几点"的上午下午。
const QStringList &periodWords()
{
    static const QStringList kW = {
        QStringLiteral("凌晨"), QStringLiteral("早上"), QStringLiteral("上午"),
        QStringLiteral("中午"), QStringLiteral("下午"), QStringLiteral("傍晚"),
        QStringLiteral("晚上"),
    };
    return kW;
}

// 周几字符 → 1..7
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

// ---- 共享正则（解析与 strip 同源，杜绝手抄漂移）----

// 时钟：9点 / 九点 / 9:30 / 9点半 / 晚上8点 / 早8点 / 晚8点
// T-942：补「早/晚」单字时段——「明早八点」「今晚八点」的日偏移（明早/今晚）
// 被剥离后，残留的「早/晚」必须仍能被时钟识别并做 +12 修正，否则 8 点变早上 8 点。
const QRegularExpression &clockRe()
{
    static const QRegularExpression re(
        QStringLiteral("(凌晨|早上|上午|中午|下午|傍晚|晚上|早|晚)?\\s*"
                       "([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*"
                       "(?:[:：]\\s*([0-9]{2})|点\\s*(半|([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*分?)?)"));
    return re;
}

// 周几全形：(下|这|本)?(周|星期|礼拜)(一二三四五六日天1-7)
// T-942：原来 strip 用的 reWeek 没有 \s*，与解析用的不一致 → 「下周一」残留。
const QRegularExpression &weekdayRe()
{
    static const QRegularExpression re(
        QStringLiteral("(下|这|本)?\\s*(?:周|星期|礼拜)\\s*([一二三四五六日天1-7])"));
    return re;
}

// 相对时长：30分钟后 / 2小时后 / 1s后 / 5min后（数字+单位+后/之后/以后）
const QRegularExpression &durationRe()
{
    static const QRegularExpression re(
        QStringLiteral("([0-9零一二两三四五六七八九十]+)\\s*"
                       "(分钟|小时|天|秒|sec(?:ond)?s?|minutes?|mins?|hours?|hrs?|days?|s|min|h|d)"
                       "\\s*(?:之后|以后|后)"));
    return re;
}

// 绝对日期：12月25日 / 12月25号
const QRegularExpression &absDateRe()
{
    static const QRegularExpression re(
        QStringLiteral("([0-9]{1,2})\\s*月\\s*([0-9]{1,2})\\s*[日号]"));
    return re;
}

// 中文数字 → 阿拉伯（0~59）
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

bool findClockTime(const QString &text, int *hourOut, int *minuteOut, QString *hitOut)
{
    auto it = clockRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString period = m.captured(1);
        const QString hourStr = m.captured(2);
        const QString colonMin = m.captured(3);
        const QString halfFlag = m.captured(4).trimmed();
        const QString cnMin = m.captured(5);

        int hour = cnNum(hourStr);
        if (hour < 0) continue;
        int minute = 0;
        if (!colonMin.isEmpty()) minute = colonMin.toInt();
        else if (halfFlag == QStringLiteral("半")) minute = 30;
        else if (!cnMin.isEmpty()) { minute = cnNum(cnMin); if (minute < 0) minute = 0; }
        if (minute < 0 || minute > 59) continue;

        // 下午/晚上/傍晚/晚 的 1~11 点 +12；早/早上/上午/中午/凌晨 不加
        if (!period.isEmpty()
            && period != QStringLiteral("凌晨")
            && period != QStringLiteral("早上")
            && period != QStringLiteral("早")
            && period != QStringLiteral("上午")
            && period != QStringLiteral("中午")
            && hour >= 1 && hour <= 11) {
            hour += 12;
        }
        if (period == QStringLiteral("凌晨") && hour == 12) hour = 0;
        if (hour < 0 || hour > 23) continue;

        if (hourOut) *hourOut = hour;
        if (minuteOut) *minuteOut = minute;
        if (hitOut) *hitOut = m.captured(0).trimmed();
        return true;
    }
    return false;
}

// 周期重复标记：每个周一 / 每周一 / 每天 / 每周。
// T-942：原来整体丢失，建成一次性待办（静默错）。本期不实现重复调度，
// 但**必须识别并反问**，不能静默建成一次性的（D-56：不懂就问，不擅自做）。
const QRegularExpression &recurringRe()
{
    static const QRegularExpression re(
        QStringLiteral("每(?:个)?\\s*(?:周|星期|礼拜)\\s*[一二三四五六日天1-7]|每天|每周|每月|每年"));
    return re;
}

// 删掉时间表达式与动作词后剩下的才是"事由"。
// T-942：与 parseTimeExpression 消费**同一份**词表/正则，不再手抄。
QString stripAll(const QString &text)
{
    QString s = text;

    // 动作词：长的先删
    QStringList actions = actionWords();
    std::sort(actions.begin(), actions.end(),
              [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &w : actions)
        s.remove(w);

    // 周期标记（每个周一 / 每天）——先删，避免「每个」残留
    s.remove(recurringRe());
    s.remove(QStringLiteral("每个"));

    // 相对日（同源 kDayOffsets，长的先删）——**必须在时钟之前**：
    // 「明早九点」若先删时钟（早九点），会剩「明」无法再被「明早」匹配。
    QStringList dayWords;
    for (const auto &d : kDayOffsets) dayWords << QString::fromUtf8(d.word);
    std::sort(dayWords.begin(), dayWords.end(),
              [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &w : dayWords)
        s.remove(w);

    // 时钟（同源 clockRe）
    s.remove(clockRe());

    // 模糊词
    static const QStringList kVague = {
        QStringLiteral("月底"), QStringLiteral("年底"), QStringLiteral("下个月"),
    };
    for (const QString &w : kVague) s.remove(w);

    // 周几（同源 weekdayRe）
    s.remove(weekdayRe());
    // 整周/整月词（无周几时）
    static const QStringList kWeekMonth = {
        QStringLiteral("下周"), QStringLiteral("这周"), QStringLiteral("本周"),
        QStringLiteral("上周"), QStringLiteral("下个月"), QStringLiteral("上个月"),
    };
    for (const QString &w : kWeekMonth) s.remove(w);

    // 相对时长（同源 durationRe）+ 残留连接词
    s.remove(durationRe());
    static const QStringList kAfterWords = {
        QStringLiteral("之后"), QStringLiteral("以后"), QStringLiteral("后"),
    };
    for (const QString &w : kAfterWords) s.remove(w);

    // 绝对日期（同源 absDateRe）
    s.remove(absDateRe());

    // 时段前缀残留（明早/今晚 已删，但「早上/晚上/早/晚」可能单独残留）
    for (const QString &w : periodWords()) s.remove(w);
    s.remove(QStringLiteral("早"));
    s.remove(QStringLiteral("晚"));

    // 标点与连接词
    static const QStringList kFillers = {
        QStringLiteral("帮我"), QStringLiteral("请"), QStringLiteral("麻烦"),
        QStringLiteral("一下"), QStringLiteral(","), QStringLiteral("，"),
        QStringLiteral("。"), QStringLiteral("、"), QStringLiteral("了"),
    };
    for (const QString &w : kFillers) s.remove(w);

    return s.trimmed();
}

// 残渣检测（T-942）：strip 后仍含时间词模式 → 说明有没被识别的时间说法
// 漏进了标题。这是"静默抽错"的根源——原来不检测，错也照样建。
// 返回 true 表示标题里还有时间残渣，调用方应反问而不是静默建。
bool hasTimeResidue(const QString &title)
{
    if (title.isEmpty()) return false;
    // 仍含数字+时间单位（如「15号」「3天」漏网）
    static const QRegularExpression reNumUnit(
        QStringLiteral("[0-9零一二两三四五六七八九十]+\\s*(?:月|号|日|点|天|周|分钟|小时)"));
    if (reNumUnit.match(title).hasMatch()) return true;
    // 仍含周几/相对日词
    if (weekdayRe().match(title).hasMatch()) return true;
    for (const auto &d : kDayOffsets) {
        if (title.contains(QString::fromUtf8(d.word))) return true;
    }
    return false;
}

} // namespace

bool hasTodoActionWord(const QString &text)
{
    for (const QString &w : actionWords()) {
        if (text.contains(w)) return true;
    }
    return false;
}

QDateTime parseTimeExpression(const QString &text, const QDateTime &now, QString *ambiguityOut)
{
    if (ambiguityOut) ambiguityOut->clear();
    if (text.trimmed().isEmpty()) return QDateTime();

    QDate date = now.date();
    bool dateResolved = false;
    bool dateVague = false;
    QString vagueNote;

    // ① 绝对日期：12月25日（同源 absDateRe）
    const auto mAbs = absDateRe().match(text);
    if (mAbs.hasMatch()) {
        const int mon = mAbs.captured(1).toInt();
        const int day = mAbs.captured(2).toInt();
        const QDate candidate(now.date().year(), mon, day);
        if (candidate.isValid()) {
            date = candidate;
            if (date < now.date()) date = QDate(now.date().year() + 1, mon, day);
            dateResolved = true;
        }
    }

    // ② 相对日（同源 kDayOffsets，含明早/今晚）
    if (!dateResolved) {
        for (const auto &d : kDayOffsets) {
            if (text.contains(QString::fromUtf8(d.word))) {
                date = now.date().addDays(d.days);
                dateResolved = true;
                break;
            }
        }
    }

    // ③ 周几（同源 weekdayRe）：下周三 / 周三 / 周五
    if (!dateResolved) {
        const auto mW = weekdayRe().match(text);
        if (mW.hasMatch()) {
            const QString which = mW.captured(1);
            const int target = weekdayNum(mW.captured(2));
            if (target > 0) {
                const int todayDow = now.date().dayOfWeek();
                int delta = target - todayDow;
                if (which == QStringLiteral("下")) {
                    delta = (7 - todayDow) + target;
                } else if (delta < 0) {
                    delta += 7;
                }
                date = now.date().addDays(delta);
                dateResolved = true;
            }
        }
    }

    // ④ 相对时长（同源 durationRe）
    if (!dateResolved) {
        const auto mA = durationRe().match(text);
        if (mA.hasMatch()) {
            const int n = cnNum(mA.captured(1));
            const QString unit = mA.captured(2).toLower();
            if (n > 0) {
                const bool isSec  = unit == QStringLiteral("秒") || unit.startsWith(QStringLiteral("sec")) || unit == QStringLiteral("s");
                const bool isMin  = unit == QStringLiteral("分钟") || unit.startsWith(QStringLiteral("min"));
                const bool isHour = unit == QStringLiteral("小时") || unit.startsWith(QStringLiteral("hour")) || unit.startsWith(QStringLiteral("hr")) || unit == QStringLiteral("h");
                const bool isDay  = unit == QStringLiteral("天") || unit.startsWith(QStringLiteral("day")) || unit == QStringLiteral("d");
                if (isSec) return now.addSecs(n);
                if (isMin) return now.addSecs(qint64(n) * 60);
                if (isHour) return now.addSecs(qint64(n) * 3600);
                if (isDay) { date = now.date().addDays(n); dateResolved = true; }
            }
        }
    }

    // ⑤ 模糊词：月底/年底/下个月 → 反问（不猜）
    if (!dateResolved) {
        if (text.contains(QStringLiteral("月底"))) {
            dateVague = true; vagueNote = QStringLiteral("「月底」具体是哪天？"); date = now.date();
        } else if (text.contains(QStringLiteral("年底"))) {
            dateVague = true; vagueNote = QStringLiteral("「年底」具体是哪天？"); date = now.date();
        } else if (text.contains(QStringLiteral("下个月"))) {
            dateVague = true; vagueNote = QStringLiteral("「下个月」具体是哪天？"); date = now.date();
        }
    }

    // 时间点：几点
    int hour = -1, minute = 0;
    QString clockHit;
    const bool hasClock = findClockTime(text, &hour, &minute, &clockHit);

    if (!dateResolved && !dateVague && hasClock) {
        date = now.date();
        const QDateTime candidate(date, QTime(hour, minute));
        if (candidate <= now) date = now.date().addDays(1);
        dateResolved = true;
    }

    if (!dateResolved && !dateVague) return QDateTime();

    QTime t(9, 0);
    if (hasClock) t = QTime(hour, minute);

    const QDateTime result(date, t);
    if (dateVague && ambiguityOut) *ambiguityOut = vagueNote;
    return result;
}

QString stripTimeAndAction(const QString &text)
{
    return stripAll(text);
}

TodoIntent parseTodoIntent(const QString &text, const QDateTime &now, bool explicitIntent)
{
    TodoIntent out;
    const QString t = text.trimmed();
    if (t.isEmpty()) return out;

    const bool hasAction = hasTodoActionWord(t);
    // D-92：显式意图（/设提醒 命令）不要求动作词——用户已明确要建待办，
    // 裸 "明天九点 交周报" 也应抽槽。待办页输入框走默认 false（保持 D-56 词表准入）。
    if (!hasAction && !explicitIntent) return out;

    for (const QString &w : actionWords()) {
        if (t.contains(w)) { out.actionText = w; break; }
    }

    // T-942：周期重复（每个周一/每天）——本期不实现重复调度，
    // 但必须反问，不能静默建成一次性待办（D-56：不懂就问）。
    if (recurringRe().match(t).hasMatch()) {
        out.kind = TodoIntentKind::Ambiguous;
        out.title = stripAll(t);
        out.ambiguity = QStringLiteral("「%1」是重复提醒吗？目前只支持一次性提醒，"
                                       "要设成最近的一次吗？").arg(t);
        out.timeText = out.ambiguity;
        return out;
    }

    QString ambiguity;
    const QDateTime due = parseTimeExpression(t, now, &ambiguity);
    out.timeText = t;

    const QString title = stripAll(t);
    const bool hasTitle = !title.isEmpty() && title.size() >= 1;

    if (!ambiguity.isEmpty()) {
        out.kind = TodoIntentKind::Ambiguous;
        out.title = title;
        out.dueAt = due;
        out.ambiguity = ambiguity;
        out.timeText = ambiguity;
        return out;
    }

    // T-942：残渣检测——标题里还有时间词 → 有没识别的说法漏进来了，
    // 反问而不是静默建（原来「明早九点叫我起来干活」→「明早起来干活」就是这么错的）。
    if (due.isValid() && hasTitle && hasTimeResidue(title)) {
        out.kind = TodoIntentKind::Ambiguous;
        out.title = title;
        out.dueAt = due;
        out.ambiguity = QStringLiteral("「%1」里的时间我没完全听懂，"
                                       "能换个说法吗？比如「明天九点」「12月25日」。").arg(title);
        out.timeText = out.ambiguity;
        return out;
    }

    if (due.isValid() && hasTitle) {
        out.kind = TodoIntentKind::Ready;
        out.title = title;
        out.dueAt = due;
        return out;
    }
    if (!due.isValid() && hasTitle) {
        out.kind = TodoIntentKind::NeedTime;
        out.title = title;
        return out;
    }
    if (due.isValid() && !hasTitle) {
        out.kind = TodoIntentKind::NeedTitle;
        out.dueAt = due;
        return out;
    }

    out.kind = TodoIntentKind::NeedTitle;
    return out;
}

} // namespace DeskMate
