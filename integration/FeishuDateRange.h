#ifndef FEISHUDATERANGE_H
#define FEISHUDATERANGE_H

#include <QString>
#include <QDate>

namespace DeskMate {

// 飞书查询的日期区间解析（T-943 / D-79，从 FeishuExtension 抽出的纯函数）。
//
// 为什么单独成文件：解析逻辑是纯函数，缺陷形态是"某句话算错了区间"。
// 抽出来后 unit-tests 可直接固定"今天"逐条断言，不需要起进程、不需要连飞书。
//
// 两条硬规则（D-79 用户拍板）：
//   ① **单日优先于整周**："上周五"必须返回上周五单日，不能因为含"上周"
//      就返回整周——那是错误答案，不是"没听懂"（T-928 实测缺陷）。
//   ② **认不出就返回 false**，由调用方决定反问还是默认——解析器不擅自猜。
//
// today 显式传入而不是内部取 currentDate，测试必须能固定时间才能断言。

// 解析一句中文里的日期区间。成功写 fromIso/toIso（yyyy-MM-dd）返回 true；
// 没有任何可识别的日期线索返回 false（fromIso/toIso 不动）。
bool parseFeishuDateRange(const QString &text, const QDate &today,
                          QString *fromIso, QString *toIso);

// 缺日期时的反问文案（程序直接回复，不经模型转述——这是确定事实，不是推测）。
QString feishuDateClarification();

} // namespace DeskMate

#endif // FEISHUDATERANGE_H
