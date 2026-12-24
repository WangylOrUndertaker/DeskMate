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

} // namespace DeskMate

#endif // CONVERSATIONFORMAT_H
