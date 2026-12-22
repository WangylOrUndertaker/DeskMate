#ifndef LLMERRORTEXT_H
#define LLMERRORTEXT_H

#include <QString>

namespace DeskMate {

// LLM 错误响应 → 用户可操作的中文文案（T-950 / D2 从 OpenAiLlmClient 抽出的纯函数）。
// 可无头单测：402 限流（含 Retry after 秒数解析）/401/403/404/429/5xx/超时/额度。
// 原来这段逻辑埋在 OpenAiLlmClient::friendlyError（需实例化 QObject），
// 最易错的「错误体解析」反而没有最快验证手段（架构 P1-4）。
QString llmFriendlyError(const QString &raw, int httpCode);

// T-1015（D）：从限流错误体解析冷却秒数（Retry after Ns）。
// 非限流/无秒数返回 0；限流但无秒数返回 60（保守默认）。供发送前降级判断。
int llmRetryAfterSeconds(const QString &raw, int httpCode);

} // namespace DeskMate

#endif // LLMERRORTEXT_H
