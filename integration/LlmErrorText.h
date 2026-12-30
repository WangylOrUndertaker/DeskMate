#ifndef LLMERRORTEXT_H
#define LLMERRORTEXT_H

#include <QString>

namespace DeskMate {

// T-1039（D-143）：错误分型枚举——请求失败说清原因（主提示）并给出下一步（建议）。
// 16 类分类清单见 docs/dev/requirements/REQ-1039-error-classification.md §4；
// 其中「额度或限流」细分 RateLimited（402/FREE_LIMIT）与 Quota（AccountQuotaExceeded）
// 两个子类，主提示沿用既有文案；Truncated / EmptyOrToolCall 由客户端按 finish_reason 分流。
enum class LlmErrorKind : int {
    Unknown = 0,
    DnsFail = 1,          // 1 域名解析失败
    ConnRefused = 2,      // 2 连接被拒
    ConnClosed = 3,       // 3 连接中断
    SslFail = 4,          // 4 安全连接（HTTPS）握手失败
    ConnectTimeout = 5,   // 5 连接超时（连接计时器）
    FirstTokenTimeout = 6,// 6 首字无响应（空闲计时器、尚未产出正文）
    MidStreamStall = 7,   // 7 中途停住（空闲计时器、已输出 N 字）
    Auth = 8,             // 8 鉴权失败 401/403
    NotFound = 9,         // 9 地址或模型名错误 404
    ContextTooLong = 10,  // 10 上下文过长 400/422 + 关键字
    TooFrequent = 11,     // 11 请求过频 429
    RateLimited = 12,     // 12 额度/限流 402 / FREE_LIMIT
    Quota = 13,           // 12 子类：AccountQuotaExceeded
    Server5xx = 14,       // 13 服务端 5xx
    Other4xx = 15,        // 14 其它 4xx（主提示带原文摘要）
    Truncated = 16,       // 15 输出被截断四类
    EmptyOrToolCall = 17, // 16 空回复 / 工具调用异常
    Timeout = 18,         // 超时关键字（既有 kTimeout）
    // 计数（测试用）
    KindCount = 19
};

// 网络错误枚举（纯 int，不依赖 QtNetwork：unit-tests 仅链接 Qt5::Core/Test）。
// OpenAiLlmClient 负责把 QNetworkReply::NetworkError 映射到这些常量再传进分类函数。
namespace LlmNetError {
constexpr int None = 0;
constexpr int HostNotFound = 1;
constexpr int ConnectionRefused = 2;
constexpr int RemoteHostClosed = 3;
constexpr int TemporaryNetworkFailure = 4;
constexpr int SslHandshakeFailed = 5;
constexpr int Timeout = 6;
}

// 分类结果：类别 + 主提示（说明发生了什么）+ 建议（下一步怎么做）+ 限流冷却秒数。
struct LlmErrorInfo {
    LlmErrorKind kind = LlmErrorKind::Unknown;
    QString main;
    QString advice;
    int retryAfterSec = 0;
};

// 分类纯函数（HTTP 码 + 网络错误枚举 + 原文关键字，关键字大小写不敏感）。
// 判据集中在本文件常量表；未命中落 Other4xx（保留前 200 字符原文摘要）或 Unknown，不猜。
LlmErrorInfo llmClassifyError(const QString &raw, int httpCode,
                              int netError = LlmNetError::None);

// 客户端内部触发的两类故障（不走网络响应体）。
LlmErrorInfo llmClassifyIdleTimeout(bool firstToken, int producedChars, int waitedSec);
LlmErrorInfo llmClassifyConnectTimeout();

// 纯文本回退分类（对话层只拿到 failed 文本、没有结构化分类信号时用，如测试替身注入）：
// 按 TextCatalog::Llm::kRateLimit 模板形态识别限流并解析「请等 N 秒」。
LlmErrorInfo llmClassifyMessage(const QString &message);

// 类别 → 一行可操作建议（TextCatalog::Llm::kAdvice*）。
QString llmAdviceFor(LlmErrorKind kind);

// 类别 → 稳定 ASCII 名（日志/诊断/测试）。
QString llmErrorKindKey(LlmErrorKind kind);

// 原主提示入口（T-950 / D2，签名与语义保持）：= llmClassifyError(raw, httpCode).main。
// 既有单测 llmErrorFreeLimit / llmErrorCodes 不破。
QString llmFriendlyError(const QString &raw, int httpCode);

// T-1015（D）：从限流错误体解析冷却秒数（Retry after Ns）。
// 非限流/无秒数返回 0；限流但无秒数返回 60（保守默认）。供发送前降级判断。
int llmRetryAfterSeconds(const QString &raw, int httpCode);

} // namespace DeskMate

#endif // LLMERRORTEXT_H
