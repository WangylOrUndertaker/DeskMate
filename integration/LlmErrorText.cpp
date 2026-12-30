#include "integration/LlmErrorText.h"
#include "interfaces/TextCatalog.h"

namespace DeskMate {

namespace {
// T-1039（D-143）：上下文过长关键字表（集中常量、大小写不敏感命中）。
// 各家服务端措辞不同，只认这些常见原文；未命中落 Other4xx 并保留原文摘要，不猜。
const char *const kContextLongKeys[] = {
    "context_length_exceeded", "maximum context length", "context window",
    "too many tokens", "prompt is too long", "reduce the length",
    "context length", "exceeds the context",
};
// 中文关键字必须用 QStringLiteral（源码为 UTF-8，QLatin1String 会按 Latin-1 误读）。
const QString kContextLongKeysZh[] = {
    QStringLiteral("上下文长度"), QStringLiteral("上下文过长"),
    QStringLiteral("超出最大长度"), QStringLiteral("超过最大长度"),
};
const int kContextLongKeysEnN = int(sizeof(kContextLongKeys) / sizeof(kContextLongKeys[0]));
const int kContextLongKeysZhN = int(sizeof(kContextLongKeysZh) / sizeof(kContextLongKeysZh[0]));

bool containsAnyEn(const QString &raw)
{
    for (int i = 0; i < kContextLongKeysEnN; ++i) {
        if (raw.contains(QLatin1String(kContextLongKeys[i]), Qt::CaseInsensitive))
            return true;
    }
    return false;
}
bool containsAnyZh(const QString &raw)
{
    for (int i = 0; i < kContextLongKeysZhN; ++i) {
        if (raw.contains(kContextLongKeysZh[i], Qt::CaseInsensitive))
            return true;
    }
    return false;
}

int retryAfterOf(const QString &raw)
{
    // 与既有 llmRetryAfterSeconds 同源：Retry after Ns → N；无限流标记 → 60。
    const int idx = raw.indexOf(QLatin1String("Retry after "), 0, Qt::CaseInsensitive);
    if (idx >= 0) {
        const QString after = raw.mid(idx + 12);
        const int sIdx = after.indexOf(QLatin1Char('s'));
        if (sIdx > 0) {
            bool ok = false;
            const int parsed = after.left(sIdx).trimmed().toInt(&ok);
            if (ok && parsed > 0)
                return parsed;
        }
    }
    return 60;
}

QString summaryOf(const QString &raw, int maxChars = 200)
{
    const QString t = raw.simplified();
    if (t.isEmpty())
        return Text::Llm::kNoRawBody;
    return t.size() > maxChars ? t.left(maxChars) : t;
}

LlmErrorInfo make(LlmErrorKind k, const QString &main, int retrySec = 0)
{
    LlmErrorInfo i;
    i.kind = k;
    i.main = main;
    i.advice = llmAdviceFor(k);
    i.retryAfterSec = retrySec;
    return i;
}
} // namespace

QString llmAdviceFor(LlmErrorKind kind)
{
    switch (kind) {
    case LlmErrorKind::DnsFail:          return Text::Llm::kAdviceDnsFail;
    case LlmErrorKind::ConnRefused:      return Text::Llm::kAdviceConnRefused;
    case LlmErrorKind::ConnClosed:       return Text::Llm::kAdviceConnClosed;
    case LlmErrorKind::SslFail:          return Text::Llm::kAdviceSslFail;
    case LlmErrorKind::ConnectTimeout:   return Text::Llm::kAdviceConnectTimeout;
    case LlmErrorKind::FirstTokenTimeout:return Text::Llm::kAdviceFirstToken;
    case LlmErrorKind::MidStreamStall:   return Text::Llm::kAdviceMidStream;
    case LlmErrorKind::Auth:             return Text::Llm::kAdviceAuth;
    case LlmErrorKind::NotFound:         return Text::Llm::kAdviceNotFound;
    case LlmErrorKind::ContextTooLong:   return Text::Llm::kAdviceContextTooLong;
    case LlmErrorKind::TooFrequent:      return Text::Llm::kAdviceTooFrequent;
    case LlmErrorKind::RateLimited:      return Text::Llm::kAdviceRateLimit;
    case LlmErrorKind::Quota:            return Text::Llm::kAdviceQuota;
    case LlmErrorKind::Server5xx:        return Text::Llm::kAdviceServer5xx;
    case LlmErrorKind::Other4xx:         return Text::Llm::kAdviceOther4xx;
    case LlmErrorKind::Truncated:        return Text::Llm::kAdviceTruncated;
    case LlmErrorKind::EmptyOrToolCall:  return Text::Llm::kAdviceEmptyOrToolCall;
    case LlmErrorKind::Timeout:          return Text::Llm::kAdviceTimeout;
    default:                             return Text::Llm::kAdviceUnknown;
    }
}

QString llmErrorKindKey(LlmErrorKind kind)
{
    switch (kind) {
    case LlmErrorKind::DnsFail:           return QStringLiteral("dns");
    case LlmErrorKind::ConnRefused:       return QStringLiteral("refused");
    case LlmErrorKind::ConnClosed:        return QStringLiteral("closed");
    case LlmErrorKind::SslFail:           return QStringLiteral("ssl");
    case LlmErrorKind::ConnectTimeout:    return QStringLiteral("connect-timeout");
    case LlmErrorKind::FirstTokenTimeout: return QStringLiteral("first-token-timeout");
    case LlmErrorKind::MidStreamStall:    return QStringLiteral("midstream-stall");
    case LlmErrorKind::Auth:              return QStringLiteral("auth");
    case LlmErrorKind::NotFound:          return QStringLiteral("notfound");
    case LlmErrorKind::ContextTooLong:    return QStringLiteral("context-too-long");
    case LlmErrorKind::TooFrequent:       return QStringLiteral("too-frequent");
    case LlmErrorKind::RateLimited:       return QStringLiteral("rate-limited");
    case LlmErrorKind::Quota:             return QStringLiteral("quota");
    case LlmErrorKind::Server5xx:         return QStringLiteral("server-5xx");
    case LlmErrorKind::Other4xx:          return QStringLiteral("other-4xx");
    case LlmErrorKind::Truncated:         return QStringLiteral("truncated");
    case LlmErrorKind::EmptyOrToolCall:   return QStringLiteral("empty-or-toolcall");
    case LlmErrorKind::Timeout:           return QStringLiteral("timeout");
    default:                              return QStringLiteral("unknown");
    }
}

int llmRetryAfterSeconds(const QString &raw, int httpCode)
{
    if (httpCode != 402 && !raw.contains(QLatin1String("FREE_LIMIT"), Qt::CaseInsensitive))
        return 0;
    return retryAfterOf(raw);
}

LlmErrorInfo llmClassifyError(const QString &raw, int httpCode, int netError)
{
    // T-924：402 是内置免费通道的限流码，必须先于其它分支判定（不是网络故障，越重试等得越久）。
    if (httpCode == 402 || raw.contains(QLatin1String("FREE_LIMIT"), Qt::CaseInsensitive)) {
        const int waitSec = retryAfterOf(raw);
        const QString waitText = waitSec > 0 ? Text::Llm::kWaitSec.arg(waitSec)
                                             : Text::Llm::kWaitMinute;
        return make(LlmErrorKind::RateLimited, Text::Llm::kRateLimit.arg(waitText), waitSec);
    }
    // 鉴权 / 地址或模型名 / 请求过频（保留既有主提示与关键词）
    if (httpCode == 401 || httpCode == 403)
        return make(LlmErrorKind::Auth, Text::Llm::kBadKey);
    if (httpCode == 404)
        return make(LlmErrorKind::NotFound, Text::Llm::kBadUrl);
    if (httpCode == 429)
        return make(LlmErrorKind::TooFrequent, Text::Llm::kTooFrequent);
    if (raw.contains(QLatin1String("AccountQuotaExceeded"), Qt::CaseInsensitive))
        return make(LlmErrorKind::Quota, Text::Llm::kQuota);

    // 网络错误枚举（OpenAiLlmClient 映射后传入）：断网/拒连/连接中断/SSL 各自命中，不再全落兜底。
    switch (netError) {
    case LlmNetError::HostNotFound:
        return make(LlmErrorKind::DnsFail, Text::Llm::kDnsFail);
    case LlmNetError::ConnectionRefused:
        return make(LlmErrorKind::ConnRefused, Text::Llm::kConnRefused);
    case LlmNetError::RemoteHostClosed:
    case LlmNetError::TemporaryNetworkFailure:
        return make(LlmErrorKind::ConnClosed, Text::Llm::kConnClosed);
    case LlmNetError::SslHandshakeFailed:
        return make(LlmErrorKind::SslFail, Text::Llm::kSslFail);
    case LlmNetError::Timeout:
        return make(LlmErrorKind::Timeout, Text::Llm::kTimeout);
    default:
        break;
    }
    // 网络错误枚举缺失（明文原文/旧调用方）：按原文关键字补判。
    if (raw.contains(QLatin1String("could not resolve host"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("getaddrinfo"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("host not found"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("host lookup failed"), Qt::CaseInsensitive)) {
        return make(LlmErrorKind::DnsFail, Text::Llm::kDnsFail);
    }
    if (raw.contains(QLatin1String("connection refused"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("connection refused by"), Qt::CaseInsensitive)) {
        return make(LlmErrorKind::ConnRefused, Text::Llm::kConnRefused);
    }
    if (raw.contains(QLatin1String("SslHandshakeFailed"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("SSL handshake failed"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("ssl handshake"), Qt::CaseInsensitive)) {
        return make(LlmErrorKind::SslFail, Text::Llm::kSslFail);
    }
    if (raw.contains(QLatin1String("connection closed"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("Remote host closed"), Qt::CaseInsensitive)) {
        return make(LlmErrorKind::ConnClosed, Text::Llm::kConnClosed);
    }
    // 上下文过长（400/422 + 关键字）：先于 timeout 关键字/5xx/其它 4xx 判（服务端有的用 400 有的用 422）。
    if ((httpCode == 400 || httpCode == 422) && (containsAnyEn(raw) || containsAnyZh(raw)))
        return make(LlmErrorKind::ContextTooLong, Text::Llm::kContextTooLong);
    if (raw.contains(QLatin1String("timeout"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("timed out"), Qt::CaseInsensitive)) {
        return make(LlmErrorKind::Timeout, Text::Llm::kTimeout);
    }
    if (httpCode >= 500)
        return make(LlmErrorKind::Server5xx, Text::Llm::kUnavailable.arg(httpCode));
    // 其它 4xx（400/422 未命中上下文关键字等）：主提示带 HTTP 码与原文摘要（前 200 字符）。
    if (httpCode >= 400 && httpCode < 500)
        return make(LlmErrorKind::Other4xx,
                    Text::Llm::kRejected.arg(httpCode).arg(summaryOf(raw)));
    // 兜底：保留既有「连接模型服务失败：原文」以兼容旧调用与断言。
    return make(LlmErrorKind::Unknown, Text::Llm::kConnFail.arg(raw));
}

LlmErrorInfo llmClassifyIdleTimeout(bool firstToken, int producedChars, int waitedSec)
{
    if (firstToken) {
        return make(LlmErrorKind::FirstTokenTimeout,
                    Text::Llm::kFirstTokenTimeout.arg(waitedSec));
    }
    return make(LlmErrorKind::MidStreamStall,
                Text::Llm::kMidStreamStall.arg(producedChars).arg(waitedSec));
}

LlmErrorInfo llmClassifyConnectTimeout()
{
    return make(LlmErrorKind::ConnectTimeout, Text::Llm::kConnectTimeout);
}

LlmErrorInfo llmClassifyMessage(const QString &message)
{
    // 纯文本回退（对话层只拿到 failed 文本、没有结构化分类信号时用，如测试替身注入）。
    // 先按限流模板形态识别（开头「接口有频率限制」且含「再发」），不依赖某一具体秒数文案；
    // 再按既有主提示文案精确比对（不改文案即可回补类别与建议）。
    const QString t = message.trimmed();
    if (t.isEmpty())
        return LlmErrorInfo();
    if (t.startsWith(QStringLiteral("接口有频率限制")) && t.contains(QStringLiteral("再发"))) {
        int waitSec = 60;
        const int p = t.indexOf(QStringLiteral("请等"));
        if (p >= 0) {
            const QString after = t.mid(p + 2);
            const int sp = after.indexOf(QStringLiteral(" 秒"));
            bool ok = false;
            const int parsed = (sp > 0 ? after.left(sp).trimmed() : QString()).toInt(&ok);
            if (ok && parsed > 0)
                waitSec = parsed;
        }
        LlmErrorInfo i = make(LlmErrorKind::RateLimited, t, waitSec);
        i.advice = Text::Llm::kAdviceRateLimit;
        return i;
    }
    if (t == Text::Llm::kBadKey)
        return make(LlmErrorKind::Auth, t);
    if (t == Text::Llm::kBadUrl)
        return make(LlmErrorKind::NotFound, t);
    if (t == Text::Llm::kTooFrequent)
        return make(LlmErrorKind::TooFrequent, t);
    if (t == Text::Llm::kQuota)
        return make(LlmErrorKind::Quota, t);
    if (t == Text::Llm::kTimeout)
        return make(LlmErrorKind::Timeout, t);
    if (t == Text::Llm::kConnectTimeout)
        return make(LlmErrorKind::ConnectTimeout, t);
    if (t == Text::Llm::kDnsFail)
        return make(LlmErrorKind::DnsFail, t);
    if (t == Text::Llm::kConnRefused)
        return make(LlmErrorKind::ConnRefused, t);
    if (t == Text::Llm::kConnClosed)
        return make(LlmErrorKind::ConnClosed, t);
    if (t == Text::Llm::kSslFail)
        return make(LlmErrorKind::SslFail, t);
    if (t == Text::Llm::kContextTooLong)
        return make(LlmErrorKind::ContextTooLong, t);
    if (t == Text::Llm::kFirstTokenTimeout)
        return make(LlmErrorKind::FirstTokenTimeout, t);
    if (t == Text::Llm::kMidStreamStall)
        return make(LlmErrorKind::MidStreamStall, t);
    if (t == Text::Llm::kReasoningTruncated || t == Text::Llm::kTruncatedEmpty
        || t == Text::Llm::kToolCallTruncated) {
        return make(LlmErrorKind::Truncated, t);
    }
    if (t == Text::Llm::kReasoningOnly || t == Text::Llm::kNoContent
        || t == Text::Llm::kBadToolCall) {
        return make(LlmErrorKind::EmptyOrToolCall, t);
    }
    return LlmErrorInfo();
}

QString llmFriendlyError(const QString &raw, int httpCode)
{
    return llmClassifyError(raw, httpCode).main;
}

} // namespace DeskMate
