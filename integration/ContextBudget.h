#ifndef CONTEXTBUDGET_H
#define CONTEXTBUDGET_H

#include <QList>
#include <QString>

#include "integration/ILlmClient.h"   // ChatMessage（上下文治理的对象，T-1038/D-143）

namespace DeskMate {

// T-1038（D-143）：发消息组装上下文的预算治理——纯函数层（零 UI、零 I/O，可无头单测）。
// 为什么放在 integration：
//   · 只依赖同层的 ChatMessage 与 interfaces 的文案 key，不碰 features/网络；
//   · buildContext() 所在门面文件距 1000 行上限仅剩 29 行，AI/字符串逻辑必须下沉到这里；
//   · 独立单元可整体删除（删本文件 + CMake 两处源清单 + buildContext 还原调用点）。
//
// 规则（与 REQ-1038 §2/§4 一致）：
//   ① 条数 ≤ maxMessages 且总字符 ≤ maxTotalChars → 原样返回（不截断、不摘要、计数为 0）；
//   ② 最近一条消息**硬豁免**：不受条数、总字符预算与单条上限影响（E71 的 64KB 附件注入必须完整）；
//   ③ 其余历史从倒数第二条起由近到远累计：单条超 maxSingleChars 截头并附说明；
//      剩余预算放不下的当前条及其更早消息整条丢弃；
//   ④ 被整条丢弃的较早消息压成一段本地规则摘要（每条 ≤ maxSummaryLineChars、总 ≤ maxSummaryChars，
//      从最近被丢弃者往回取、输出按时间正序），空内容跳过；
//   ⑤ 摘要并入首条系统消息末尾（带「根据更早对话整理的摘要（较早 N 条已省略）」说明），
//      出站消息仍恰好一条系统消息且置顶；任何情况下至少保留系统提示与最近一条消息。
// 不做：调模型生成摘要、摘要落盘/缓存、改会话落盘格式、改工具循环上下文（归 REQ-1030）。
struct ContextBudget {
    int maxMessages = 20;          // 历史条数上限（不含 system）
    int maxTotalChars = 12000;     // 历史总字符预算（不含 system，亦不含最后一条豁免消息）
    int maxSingleChars = 3000;     // 单条历史上限（仅对较早消息生效）
    int maxSummaryChars = 1200;    // 摘要整段（含说明行）字符上限
    int maxSummaryLineChars = 120; // 摘要每条行上限
};

struct ContextBudgetResult {
    QList<ChatMessage> messages;   // 首条为合并后的唯一 system（有则置顶），随后是保留的历史
    int keptCount = 0;             // 保留的历史条数（含最后一条）
    int droppedCount = 0;          // 整条丢弃的历史条数（= 摘要说明里的「较早 N 条」）
    int clippedCount = 0;          // 被截头并附说明的较早消息条数
};

// 对「system（0..n 条）+ 历史」做统一预算治理。不修改入参；返回新列表。
ContextBudgetResult applyContextBudget(const QList<ChatMessage> &input,
                                       const ContextBudget &budget = ContextBudget());

} // namespace DeskMate

#endif // CONTEXTBUDGET_H
