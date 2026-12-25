#ifndef CONVERSATIONFORMAT_H
#define CONVERSATIONFORMAT_H

#include <QString>
#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <QByteArray>
#include <QList>

#include "integration/ILlmClient.h"   // ChatMessage（出站消息归一化，T-1021/D-131）

namespace DeskMate {

// T-1012：对话扩展拆出的纯函数层（消息格式 + 附件分类），仅 QtCore/interfaces，可无头单测。
// ConversationExtension 经 using 引入，行为不变；独立成单元后可单独测试/修改，缩小热点。

// 消息时间/日期格式
QString prettyTime(const QString &iso);
QString dateGroupLabel(const QDate &d);
QString timeBadgeLabel(const QDateTime &local);

// 附件分类（纯按扩展名 + 存在性，不读内容）
const QStringList &imageExts();
const QStringList &docExts();
const QStringList &binaryExts();
bool looksLikeTextExt(const QString &ext);
QString normalizeLocalPath(const QString &raw);
QJsonObject classifyOnePath(const QString &rawPath, bool *isImage, QString *errorOut);
int utf8PrefixLen(const QByteArray &raw);
QString attachmentContextFor(const QJsonArray &files, int maxTextBytes);

// 摘要
QString clipSummary(const QString &s, int maxLen);
QString searchSnippet(const QString &content, const QString &keyword);

// T-1021（D-131）：出站消息归一化——把上下文里所有 role=="system" 合并为**一条**并置于最前。
// 为什么（用户实测 vLLM/Qwen3，2026-12-24）：
//   vLLM 严格校验 system 位置：system 出现在 user 之后 → 400
//   {"error":{"message":"System message must be at the beginning.",...}}；
//   两条 system 即使都在开头 → 同样 400（服务端只接受"恰好一条、位于最开头"）。
//   DeskMate 的飞书桥会把一条 system 上下文追加到上下文末尾，于是对话必 400。
// 归一化是**唯一出口**兜底：任何调用方都不会再产生非法的 system 形态。
//   · 多条 system 内容按出现顺序以 "\n" 连接为一条（空内容跳过）；
//   · 没有 system 时原样返回（user/assistant/tool 顺序与条数不变，工具循环不受影响）；
//   · tool_calls / tool 消息等非 system 消息原样保留。
QList<ChatMessage> normalizeOutgoingMessages(const QList<ChatMessage> &messages);

// T-1021（D-131）：把一段 system 文本并入上下文——有 system 就并进**首条**（换行连接），
// 没有就在最前补一条。仍保持「恰好一条、位于最开头」的合法形态（vLLM/Qwen3 只收这种）。
// ConversationExtension 飞书桥用它在源头注入上下文；与 normalizeOutgoingMessages 配合：
// 前者不制造非法形态，后者是出站兜底。
QList<ChatMessage> appendSystemContext(const QList<ChatMessage> &messages, const QString &text);

// T-1022（D-132）：识别模型输出里的思维链标签（`<think>…</think>`）并把思考与正文分离。
// 为什么（用户实测 vLLM/Qwen3，2026-12-24）：该服务未启用 reasoning 解析时，思维链直接
// 落在 `content` 里（`<think>` 包裹），而现有链路只认 `reasoning`/`reasoning_content` 字段——
// 于是思考文本既撑爆了流式区、又混进了最终回复正文。
// 规则（按顺序）：
//   1. 有 `<think>` 且有 `</think>`：thinking = 两者之间；answer = 前缀 + 后缀（前后空白裁掉）；
//   2. 只有 `</think>`（未见起始标签）：thinking = 之前全部；answer = 之后全部；
//   3. 只有 `<think>`（流式未闭合中间态）：thinking = 之后全部；answer 为空（正常中间态，
//      调用方不得据此判「空回复」）；
//   4. 都没有：thinking 为空；answer = 原文（不裁剪，保持原样）。
// `answer` 为空且 `hasThink` 为真时，调用方仍应按「思考完还没出正文」看待。
struct ThinkSplit {
    QString thinking;
    QString answer;
    bool hasThink = false;
};
ThinkSplit splitThinkOut(const QString &raw);

// T-1022（D-132）：落盘用的最终形态——把 raw 里的思考标签拆开：
//   · 有正文 answer → content=answer；思考（非空）并入 existingReasoning（换行连接）；
//   · 只有思考没有正文 → content=思考（避免整条消息变空被当「空回复」），reasoning 只留已有的；
//   · 无标签 → 原样（content=raw，reasoning=existingReasoning）。
struct ThinkFinal {
    QString content;
    QString reasoning;
};
ThinkFinal finalizeAssistantOutput(const QString &raw, const QString &existingReasoning);

// T-1024（D-134）：步骤时间线——一次回复轮次内的思考与工具调用按发生顺序组成有序步骤：
//   {"kind":"think","text":"...","ms":1200}   一次思考（ms=该步用时，毫秒）
//   {"kind":"tool","name":"read_file","args":"...","result":"...","ok":true,"ms":400}
// normalizeSteps 把落盘的 steps（或旧消息兜底）整理成 QML/诊断可用的同一种形态：
//   · 有 steps 字段且为数组 → 逐项清洗（缺 kind 的丢弃；think 的 ms 缺省 0；tool 缺 ok 视为 true）；
//   · 没有 steps（T-1024 之前的历史消息）→ 由 reasoning + tools 兜底组装：一段 reasoning 作为一个
//     think 步（ms=0，旧数据没有计时），每条 tool 作为一个 tool 步（ms=0）；
//   · 两者都空 → 空数组（无折叠卡片）。
// 旧消息只在展示层兜底，不改历史文件。
QJsonArray normalizeSteps(const QJsonArray &rawSteps, const QString &reasoning,
                          const QJsonArray &tools);

// ---- T-1033（D-138）：对话防死循环护栏的纯函数层（可无头单测）----
// 流式复读尾部检测：模型陷入「重复输出同一段内容」时，尾部会呈现周期块连续重复。
// 规则：
//   ① 字符级小周期（p < minBlock）：尾部跨度 span≥max(200, p*10)，p≤4 需 count≥20；
//      p≤2 时单字符块不能是空白/标点（防「……」「aaaa」之外的分隔符误报）；
//   ② 字符级大周期（minBlock ≤ p ≤ maxBlock）：尾部 ≥3 个相同块、span≥120，
//      块内须含 ≥4 个实义字符（防 `----`/`====` 分隔线误报）；
//   ③ 行级块（2~10 行组成的块连续重复 ≥3 次）：块总长≥60、span≥120（覆盖块 >maxBlock 的多行重复）。
// 命中返回首组（repeated=true、blockLen、repeatCount、sample=截断样本）；不命中 repeated=false。
struct RepeatTail {
    bool repeated = false;
    int blockLen = 0;
    int repeatCount = 0;
    QString sample;
};
RepeatTail detectRepeatTail(const QString &text, int minBlock = 20, int maxBlock = 600);

// 伪工具调用识别：模型没发原生 tool_calls，而是把「（执行）list_dir (path: "...")」这类
// 工具调用写进了正文（vLLM/Qwen3 未开 tool-call-parser 时的典型症状，会无限循环）。
// 规则（toolNames 为当前声明的真实工具名）：
//   ① 含 <tool_call> / </tool_call> 标签 → true；
//   ② 括号标记 + 已知工具名：`（执行）list_dir`（标记为 执行/等待/调用/下一步）；
//   ③ 已知工具名 + 括号参数：`list_dir (path: "...")`；
//   ④ JSON 形态：`{"name":"<已知工具名>", ...}` 或含带引号的 `"tool_calls"` 键。
// 防误报：未知工具名 + 普通括号标记不触发；讲解性文字（出现 tool_calls / name / arguments /
// 工具名但不成上述形态）不触发。
bool looksLikePseudoToolCall(const QString &text, const QStringList &toolNames);

// 工具调用签名的参数归一化：把 JSON 参数按键排序重序列化（compact），数组保序递归归一；
// 非 JSON 原样（去首尾空白）返回。用于判断「同一工具同一参数」的重复调用。
QString canonicalJsonArgs(const QString &rawArgs);
QString toolCallSignature(const QString &name, const QString &rawArgs);

} // namespace DeskMate

#endif // CONVERSATIONFORMAT_H
