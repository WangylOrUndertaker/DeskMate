#ifndef WORKHOURSCALCULATOR_H
#define WORKHOURSCALCULATOR_H

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

namespace SpiritPet {

// 工时计算（REQ-201 §4 验收 1~3；口径来源：工时统计规则.md v1.1）
//
// 纯算法、零 IO、无 Qt 网络依赖——放 core/ 层，可独立断言。
// 口径不得自行修改（团队定义）：午休 11:45–13:00 共 1.25h，只扣与打卡时段的交集；
// 周标准 46.5h = 日均 9.3h × 5；周均与差额按"已完成打卡的工作日天数"折算。
class WorkHoursCalculator
{
public:
    // 固定常量（口径 3.3）
    static constexpr double kLunchStartSec = 11 * 3600 + 45 * 60;   // 11:45:00
    static constexpr double kLunchEndSec   = 13 * 3600;             // 13:00:00
    static constexpr double kLunchHours    = 1.25;
    static constexpr double kDayStandard   = 9.3;                   // 日标准净工时
    static constexpr double kWeekStandard  = 46.5;                  // 46.5 = 9.3 × 5

    // 单日计算结果
    struct DayResult {
        QDate   date;
        double  netHours = 0.0;      // 净工时（已扣午休交集）
        bool    isWeekend = false;   // 周六/周日
        bool    complete = false;    // 上下班卡齐全（才计入工作日天数）
        bool    partial = false;     // 单边打卡（缺卡），不计入
        bool    estimated = false;   // 只有上班卡、用当前时间估算（不计入两指标）
        QString note;                // 说明（缺卡/估算/多班段等）
    };

    // 汇总结果
    struct Summary {
        double workdayHours = 0.0;   // 总工作日工时
        double weekendHours = 0.0;   // 总周末工时
        int    workdayCount = 0;     // 已完成打卡的工作日天数
        double totalHours() const { return workdayHours + weekendHours; }
        // 周均 = 合计 ÷ 工作日天数 × 5（口径 3.1）
        double weeklyAverage() const;
        // 差额 = 9.3 × 天数 − 合计；正=还差，负=超出（口径 3.2）
        double gap() const;
        QList<DayResult> days;       // 逐日明细（用于气泡展示/调试）
        QStringList incomplete;      // 缺卡/进行中的日期（按口径 6.3 单独提示）
    };

    // 从飞书 attendance/v1/user_tasks/query 的 data.user_task_results 数组解析并计算。
    // 返回 false 表示输入不可用（空数组/结构不符），errorOut 给出中文原因。
    static bool fromUserTaskResults(const QJsonArray &results,
                                    Summary *out,
                                    QString *errorOut = nullptr);

    // 计算单个班段的净工时（供单元断言直接调用）。
    // inTs/outTs 为 Unix 秒；两者任一为 0/无效返回 0。
    static double segmentNetHours(qint64 inTs, qint64 outTs);

private:
    // 解析单个日记录（内部使用）
    static DayResult calcDay(const QJsonObject &dayObj);
};

} // namespace SpiritPet

#endif // WORKHOURSCALCULATOR_H
