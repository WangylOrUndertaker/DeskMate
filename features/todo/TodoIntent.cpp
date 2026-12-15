#include "TodoIntent.h"

#include <QRegularExpression>
#include <QStringList>
#include <QHash>
#include <QTime>
#include <algorithm>

namespace DeskMate {
namespace {

// ---------- 词表（这是本模块唯一的"知识"，全部集中在这里方便对照维护）----------

// 动作词：出现其一才认为"用户想建待办"。
// 准入标准（与 T-275 的教训一致）：**脱离提醒语境也极常用**的词不许放进来。
// 反例：「要」「想」「帮我」——"我想要一杯咖啡"会被误判。
// 正例：「提醒我」「叫我」——这些词几乎只在"让我记着某事"时出现。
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

// "叫醒"这类近似词要单独排除，否则"明天叫我起床"会被 strip 成"起床"（可以接受），
// 但"公司叫我开会"会误判。这里不额外处理，靠后面的"必须同时有时间词"兜住。

// 相对日：词 → 天数偏移
struct DayOffset { const char *word; int days; };
const DayOffset kDayOffsets[] = {
    { "大后天", 3 }, { "后天", 2 }, { "明天", 1 }, { "明日", 1 }, { "今天", 0 }, { "今日", 0 },
};

// 中文数字 → 阿拉伯数字（只处理 0~59，够用于"九点""二十三分"）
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

    // "十"=10，"十五"=15，"二十"=20，"二十三"=23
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

// 从文本里找一个"几点"表达式，返回 (小时, 分钟, 命中原文)。解析不了返回 false。
bool findClockTime(const QString &text, int *hourOut, int *minuteOut, QString *hitOut)
{
    // 支持：9点 / 九点 / 9:30 / 9：30 / 9点半 / 9点30 / 9点30分 / 晚上8点 / 下午3点
    static const QRegularExpression re(
        QStringLiteral("(凌晨|早上|上午|中午|下午|傍晚|晚上)?\\s*"
                       "([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*"
                       "(?:[:：]\\s*([0-9]{2})|点\\s*(半|([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*分?)?)"));
    auto it = re.globalMatch(text);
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
        if (!colonMin.isEmpty()) {
            minute = colonMin.toInt();
        } else if (halfFlag == QStringLiteral("半")) {
            minute = 30;
        } else if (!cnMin.isEmpty()) {
            minute = cnNum(cnMin);
            if (minute < 0) minute = 0;
        }
        if (minute < 0 || minute > 59) continue;

        // 时段修正：下午/晚上/傍晚 的 1~11 点按 +12 处理
        if (!period.isEmpty()
            && period != QStringLiteral("凌晨")
            && period != QStringLiteral("早上")
            && period != QStringLiteral("上午")
            && period != QStringLiteral("中午")
            && hour >= 1 && hour <= 11) {
            hour += 12;
        }
        // "中午12点"保持 12；"凌晨12点"应为 0
        if (period == QStringLiteral("凌晨") && hour == 12) hour = 0;

        if (hour < 0 || hour > 23) continue;

        if (hourOut) *hourOut = hour;
        if (minuteOut) *minuteOut = minute;
        if (hitOut) *hitOut = m.captured(0).trimmed();
        return true;
    }
    return false;
}

// 删掉时间表达式与动作词后剩下的才是"事由"。
// 顺序有讲究：先删长词再删短词，否则"提醒我"被"提醒"删掉一半会留下"我"。
QString stripAll(const QString &text)
{
    QString s = text;

    // 动作词：长的先删
    QStringList actions = actionWords();
    std::sort(actions.begin(), actions.end(),
              [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &w : actions)
        s.remove(w);

    // 时间词（含时段前缀与中文数字），与 findClockTime 用同一个正则
    static const QRegularExpression clockRe(
        QStringLiteral("(凌晨|早上|上午|中午|下午|傍晚|晚上)?\\s*"
                       "([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*"
                       "(?:[:：]\\s*([0-9]{2})|点\\s*(半|([0-9]{1,2}|[零一二两三四五六七八九十]{1,3})\\s*分?)?)"));
    s.remove(clockRe);

    // 相对日 / 周几 / 相对时长
    static const QStringList kTimeWords = {
        QStringLiteral("大后天"), QStringLiteral("后天"), QStringLiteral("明天"),
        QStringLiteral("明日"), QStringLiteral("今天"), QStringLiteral("今日"),
        QStringLiteral("月底"), QStringLiteral("年底"), QStringLiteral("下个月"),
        QStringLiteral("下周"), QStringLiteral("这周"), QStringLiteral("本周"),
        QStringLiteral("之后"), QStringLiteral("以后"), QStringLiteral("后"),
    };
    for (const QString &w : kTimeWords)
        s.remove(w);

    static const QRegularExpression reWeek(QStringLiteral("(下|这|本)?(周|星期|礼拜)([一二三四五六日天1-7])"));
    s.remove(reWeek);
    // T-925：与 parseTimeExpression 的 reAfter 保持同源，否则会出现
    //   "时间抽对了、标题里却还残留 1s" 的割裂（实测过：title=[1s下班]）。
    static const QRegularExpression reAfter(
        QStringLiteral("[0-9零一二两三四五六七八九十]+\\s*"
                       "(?:分钟|小时|天|秒|sec(?:ond)?s?|minutes?|mins?|hours?|hrs?|days?|s|min|h|d)"));
    s.remove(reAfter);
    static const QRegularExpression reDate(QStringLiteral("[0-9]{1,2}\\s*月\\s*[0-9]{1,2}\\s*[日号]"));
    s.remove(reDate);

    // 清理残留的标点与连接词
    static const QStringList kFillers = {
        QStringLiteral("帮我"), QStringLiteral("请"), QStringLiteral("麻烦"),
        QStringLiteral("一下"), QStringLiteral(","), QStringLiteral("，"),
        QStringLiteral("。"), QStringLiteral("、"), QStringLiteral("了"),
    };
    for (const QString &w : kFillers)
        s.remove(w);

    return s.trimmed();
}

} // namespace

bool hasTodoActionWord(const QString &text)
{
    for (const QString &w : actionWords()) {
        if (text.contains(w))
            return true;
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

    // ① 绝对日期：12月25日
    static const QRegularExpression reAbs(
        QStringLiteral("([0-9]{1,2})\\s*月\\s*([0-9]{1,2})\\s*[日号]"));
    const auto mAbs = reAbs.match(text);
    if (mAbs.hasMatch()) {
        const int mon = mAbs.captured(1).toInt();
        const int day = mAbs.captured(2).toInt();
        const QDate candidate(now.date().year(), mon, day);
        if (candidate.isValid()) {
            date = candidate;
            // 跨年：如果这个日期已经过去，理解为明年
            if (date < now.date()) date = QDate(now.date().year() + 1, mon, day);
            dateResolved = true;
        }
    }

    // ② 相对日：今天/明天/后天/大后天
    if (!dateResolved) {
        for (const auto &d : kDayOffsets) {
            if (text.contains(QString::fromUtf8(d.word))) {
                date = now.date().addDays(d.days);
                dateResolved = true;
                break;
            }
        }
    }

    // ③ 周几：下周三 / 周三 / 周五
    if (!dateResolved) {
        static const QRegularExpression reWeek(
            QStringLiteral("(下|这|本)?\\s*(?:周|星期|礼拜)\\s*([一二三四五六日天1-7])"));
        const auto mW = reWeek.match(text);
        if (mW.hasMatch()) {
            const QString which = mW.captured(1);
            const QString dayStr = mW.captured(2);
            int target = -1;   // 1=周一 … 7=周日
            static const QHash<QString, int> kMap = {
                {QStringLiteral("一"),1},{QStringLiteral("二"),2},{QStringLiteral("三"),3},
                {QStringLiteral("四"),4},{QStringLiteral("五"),5},{QStringLiteral("六"),6},
                {QStringLiteral("日"),7},{QStringLiteral("天"),7},
                {QStringLiteral("1"),1},{QStringLiteral("2"),2},{QStringLiteral("3"),3},
                {QStringLiteral("4"),4},{QStringLiteral("5"),5},{QStringLiteral("6"),6},
                {QStringLiteral("7"),7},
            };
            target = kMap.value(dayStr, -1);
            if (target > 0) {
                const int todayDow = now.date().dayOfWeek();   // 1..7
                int delta = target - todayDow;
                if (which == QStringLiteral("下")) {
                    // "下周三"= 下一周的周三（不是"7 天内的周三"）
                    delta = (7 - todayDow) + target;
                } else if (delta < 0) {
                    // 只说"周三"且本周已过 → 指下周的周三
                    delta += 7;
                }
                date = now.date().addDays(delta);
                dateResolved = true;
            }
        }
    }

    // ④ 相对时长：30分钟后 / 2小时后 / 3天后 / 1s后 / 5min后
    if (!dateResolved) {
        // T-925：补英文单位。用户原话「我说我1s后下班」——`1s` 里的 s 是英文，
        //   而原来的单位表只有中文，于是整句落到 NeedTime 反问，
        //   更糟的是 `s` 被当成标题的一部分（实测 title=[1s下班]）。
        //   英文用 s/min/h/d，长写法（sec/min/hour/day）一并收，
        //   要求前面有数字、后面紧跟"后/之后/以后"才算时间，避免把
        //   "Python 3s" 之类的普通词误判成时间。
        static const QRegularExpression reAfter(
            QStringLiteral("([0-9零一二两三四五六七八九十]+)\\s*"
                           "(分钟|小时|天|秒|sec(?:ond)?s?|minutes?|mins?|hours?|hrs?|days?|s|min|h|d)"
                           "\\s*(?:之后|以后|后)"));
        const auto mA = reAfter.match(text);
        if (mA.hasMatch()) {
            const int n = cnNum(mA.captured(1));
            const QString unit = mA.captured(2).toLower();
            if (n > 0) {
                // 单位归类：中文精确匹配，英文用前缀判断（sec/分钟 等写法都要落到同一档）
                const bool isSec  = unit == QStringLiteral("秒")
                                 || unit.startsWith(QStringLiteral("sec"))
                                 || unit == QStringLiteral("s");
                const bool isMin  = unit == QStringLiteral("分钟")
                                 || unit.startsWith(QStringLiteral("min"))
                                 || unit == QStringLiteral("min");
                const bool isHour = unit == QStringLiteral("小时")
                                 || unit.startsWith(QStringLiteral("hour"))
                                 || unit.startsWith(QStringLiteral("hr"))
                                 || unit == QStringLiteral("h");
                const bool isDay  = unit == QStringLiteral("天")
                                 || unit.startsWith(QStringLiteral("day"))
                                 || unit == QStringLiteral("d");
                if (isSec)
                    return now.addSecs(n);
                if (isMin)
                    return now.addSecs(qint64(n) * 60);
                if (isHour)
                    return now.addSecs(qint64(n) * 3600);
                if (isDay) {
                    date = now.date().addDays(n);
                    dateResolved = true;
                }
            }
        }
    }

    // ⑤ 模糊词：月底/年底。**不猜具体日期，交给调用方反问**
    // 用户原话：「它如果不懂可以问我，而不是自己就去做」。月底是哪天只有用户知道
    // （28/29/30/31，还可能是"工作日的最后一天"），猜错比不建更糟。
    if (!dateResolved) {
        if (text.contains(QStringLiteral("月底"))) {
            dateVague = true;
            vagueNote = QStringLiteral("「月底」具体是哪天？");
            date = now.date();   // 占位，真正的日期要用户确认
        } else if (text.contains(QStringLiteral("年底"))) {
            dateVague = true;
            vagueNote = QStringLiteral("「年底」具体是哪天？");
            date = now.date();
        } else if (text.contains(QStringLiteral("下个月"))) {
            dateVague = true;
            vagueNote = QStringLiteral("「下个月」具体是哪天？");
            date = now.date();
        }
    }

    // 时间点：几点
    int hour = -1, minute = 0;
    QString clockHit;
    const bool hasClock = findClockTime(text, &hour, &minute, &clockHit);

    // 只有"几点"没有日期 → 取今天；若已过则明天。
    // 这是**唯一一处替用户推断日期的地方**，理由是"9点提醒我"在中文里
    // 默认指数天中最近的 9 点，不推反而奇怪。但结果会明确告知用户。
    if (!dateResolved && !dateVague && hasClock) {
        date = now.date();
        const QDateTime candidate(date, QTime(hour, minute));
        if (candidate <= now)
            date = now.date().addDays(1);
        dateResolved = true;
    }

    if (!dateResolved && !dateVague)
        return QDateTime();   // 一个时间线索都没有

    QTime t(9, 0);   // 只说日期不说时间 → 默认 9 点（会告知用户，不静默）
    if (hasClock)
        t = QTime(hour, minute);

    const QDateTime result(date, t);
    if (dateVague && ambiguityOut)
        *ambiguityOut = vagueNote;
    return result;
}

QString stripTimeAndAction(const QString &text)
{
    return stripAll(text);
}

TodoIntent parseTodoIntent(const QString &text, const QDateTime &now)
{
    TodoIntent out;
    const QString t = text.trimmed();
    if (t.isEmpty())
        return out;

    // ① 必须命中动作词，否则一律当闲聊。
    // 这条是"防骚扰"的第一道闸：用户聊十句，只有明确说"提醒我"才会进入解析。
    const bool hasAction = hasTodoActionWord(t);
    if (!hasAction) {
        // 例外：纯时间表达（用于"反问后补槽"）——由调用方用 parseTimeExpression 处理，
        // 这里不擅自把"明天九点"当成要建待办，因为它可能是回答别的问题。
        return out;
    }

    for (const QString &w : actionWords()) {
        if (t.contains(w)) {
            out.actionText = w;
            break;
        }
    }

    // ② 时间槽
    QString ambiguity;
    const QDateTime due = parseTimeExpression(t, now, &ambiguity);
    out.timeText = t;   // 原文先记着，下面如果能定位到具体片段会覆盖

    // ③ 事由槽
    const QString title = stripAll(t);
    // strip 后可能只剩标点或空。少于 1 个字符就当没抽到。
    const bool hasTitle = !title.isEmpty() && title.size() >= 1;

    if (!ambiguity.isEmpty()) {
        out.kind = TodoIntentKind::Ambiguous;
        out.title = title;
        out.dueAt = due;
        out.ambiguity = ambiguity;
        out.timeText = ambiguity;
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
        // 有动作词、有时间，但没说做什么。
        // 注意：这句也可能是"提醒我"三个字单独出现，那就是缺事由。
        out.kind = TodoIntentKind::NeedTitle;
        out.dueAt = due;
        return out;
    }

    // 有动作词，但时间事由都没抽出来（如"帮我记一下"）→ 也要反问，
    // 不能静默丢弃：用户明确表达了"要我记"，什么都不做是最糟的。
    out.kind = TodoIntentKind::NeedTitle;
    return out;
}

} // namespace DeskMate