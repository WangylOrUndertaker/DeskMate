#include "core/WorkHoursCalculator.h"

#include <QTime>
#include <QTimeZone>
#include <QtMath>

namespace SpiritPet {

namespace {

// 东八区（口径 6.5：接口返回 Unix 秒，必须按 GMT+8 转换）
QDateTime fromUnixGmt8(qint64 secs)
{
    QDateTime dt = QDateTime::fromSecsSinceEpoch(secs, QTimeZone::utc());
    return dt.toTimeZone(QTimeZone(8 * 3600));
}

} // namespace

double WorkHoursCalculator::Summary::weeklyAverage() const
{
    // 口径 3.1：周均 =（总工作日 + 总周末）÷ 工作日天数 × 5
    // 无已完成工作日时无法折算，返回 0（由调用方提示"数据不足"）
    if (workdayCount <= 0)
        return 0.0;
    return totalHours() / workdayCount * 5.0;
}

double WorkHoursCalculator::Summary::gap() const
{
    // 口径 3.2：差额 = 9.3 × 工作日天数 − 合计
    return kDayStandard * workdayCount - totalHours();
}

double WorkHoursCalculator::segmentNetHours(qint64 inTs, qint64 outTs)
{
    if (inTs <= 0 || outTs <= 0 || outTs <= inTs)
        return 0.0;

    const QDateTime in = fromUnixGmt8(inTs);
    const QDateTime out = fromUnixGmt8(outTs);

    // 跨天班段（如夜班）：口径未定义，保守按 0 返回并留待上层标注，
    // 不擅自猜测——避免"看起来算了但算错"。
    if (in.date() != out.date())
        return 0.0;

    const double totalSec = static_cast<double>(outTs - inTs);

    // 午休交集：只在「打卡时段与 11:45–13:00 重叠的部分」扣除（口径 2.1）
    const QDateTime base(in.date(), QTime(0, 0), QTimeZone(8 * 3600));
    const QDateTime lunchStart = base.addSecs(static_cast<qint64>(kLunchStartSec));
    const QDateTime lunchEnd = base.addSecs(static_cast<qint64>(kLunchEndSec));

    const QDateTime ovStart = in > lunchStart ? in : lunchStart;
    const QDateTime ovEnd = out < lunchEnd ? out : lunchEnd;

    double overlapSec = 0.0;
    if (ovEnd > ovStart)
        overlapSec = static_cast<double>(ovStart.secsTo(ovEnd));

    const double net = (totalSec - overlapSec) / 3600.0;
    return net > 0.0 ? net : 0.0;
}

WorkHoursCalculator::DayResult WorkHoursCalculator::calcDay(const QJsonObject &dayObj)
{
    DayResult r;

    const QString dayStr = dayObj.value(QStringLiteral("day")).toString();
    r.date = QDate::fromString(dayStr, QStringLiteral("yyyyMMdd"));
    if (!r.date.isValid())
        r.date = QDate::fromString(dayStr, QStringLiteral("yyyy-MM-dd"));
    if (r.date.isValid())
        r.isWeekend = (r.date.dayOfWeek() >= 6);   // 6=周六 7=周日

    const QJsonArray records = dayObj.value(QStringLiteral("records")).toArray();
    if (records.isEmpty()) {
        r.partial = true;
        r.note = QStringLiteral("无班段记录");
        return r;
    }

    double net = 0.0;
    bool hasIn = false;
    bool hasOut = false;
    bool hasActual = false;

    for (const QJsonValue &v : records) {
        const QJsonObject seg = v.toObject();
        const QJsonObject inRec = seg.value(QStringLiteral("check_in_record")).toObject();
        const QJsonObject outRec = seg.value(QStringLiteral("check_out_record")).toObject();

        // check_time 在接口里是字符串形式的 Unix 秒
        const qint64 inTs = inRec.value(QStringLiteral("check_time")).toString().toLongLong();
        const qint64 outTs = outRec.value(QStringLiteral("check_time")).toString().toLongLong();

        if (inTs > 0)
            hasIn = true;
        if (outTs > 0)
            hasOut = true;

        if (inTs > 0 && outTs > 0) {
            const double segNet = segmentNetHours(inTs, outTs);
            // 跨天班段返回 0，单独标注（口径未定义，不猜测）
            if (segNet > 0.0) {
                net += segNet;
                hasActual = true;
            } else if (fromUnixGmt8(inTs).date() != fromUnixGmt8(outTs).date()) {
                r.note = QStringLiteral("含跨天班段，口径未定义，未计入");
            }
        }
    }

    r.netHours = net;

    if (hasIn && hasOut) {
        r.complete = hasActual;
        if (!hasActual && r.note.isEmpty())
            r.note = QStringLiteral("班段时长无效");
    } else if (hasIn || hasOut) {
        // 口径 6.3：单边打卡不计入已完成统计，单独提醒
        r.partial = true;
        r.note = hasIn ? QStringLiteral("缺下班卡") : QStringLiteral("缺上班卡");
    } else {
        // 无实际打卡（如休息日 NoNeedCheck）：不算缺卡，只是当天无工时
        r.note = QStringLiteral("无实际打卡");
    }

    return r;
}

bool WorkHoursCalculator::fromUserTaskResults(const QJsonArray &results,
                                              Summary *out,
                                              QString *errorOut)
{
    if (!out) {
        if (errorOut)
            *errorOut = QStringLiteral("内部错误：输出参数为空");
        return false;
    }
    if (results.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("考勤数据为空，请确认查询区间内是否有打卡记录");
        return false;
    }

    Summary s;
    for (const QJsonValue &v : results) {
        const DayResult d = calcDay(v.toObject());
        s.days.append(d);

        if (!d.complete) {
            // 缺卡/无打卡的日子：记入待提示清单，不污染两指标
            if (d.partial && d.date.isValid())
                s.incomplete.append(d.date.toString(QStringLiteral("MM-dd")));
            continue;
        }

        if (d.isWeekend) {
            // 口径 2.2：周末工时计入总周末，天数不计入工作日天数
            s.weekendHours += d.netHours;
        } else {
            s.workdayHours += d.netHours;
            ++s.workdayCount;
        }
    }

    *out = s;

    if (s.workdayCount <= 0) {
        if (errorOut)
            *errorOut = QStringLiteral("区间内没有完整的上下班打卡，无法计算周均与差额");
        return false;
    }
    return true;
}

} // namespace SpiritPet
