#include "integration/LlmErrorText.h"
#include "interfaces/TextCatalog.h"

namespace DeskMate {

int llmRetryAfterSeconds(const QString &raw, int httpCode)
{
    if (httpCode != 402 && !raw.contains(QLatin1String("FREE_LIMIT"), Qt::CaseInsensitive))
        return 0;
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

QString llmFriendlyError(const QString &raw, int httpCode)
{
    // T-924：402 是内置免费通道的限流码，必须先于其它分支判定。
    // 这不是网络故障，用户重试几次也不会好（越重试等得越久）。
    if (httpCode == 402 || raw.contains(QLatin1String("FREE_LIMIT"), Qt::CaseInsensitive)) {
        int waitSec = 0;
        const int idx = raw.indexOf(QLatin1String("Retry after "), 0, Qt::CaseInsensitive);
        if (idx >= 0) {
            const QString after = raw.mid(idx + 12);
            const int sIdx = after.indexOf(QLatin1Char('s'));
            if (sIdx > 0) {
                bool ok = false;
                const int parsed = after.left(sIdx).trimmed().toInt(&ok);
                if (ok && parsed > 0)
                    waitSec = parsed;
            }
        }
        const QString waitText = waitSec > 0
                                     ? Text::Llm::kWaitSec.arg(waitSec)
                                     : Text::Llm::kWaitMinute;
        return Text::Llm::kRateLimit
            .arg(waitText);
    }
    if (httpCode == 401 || httpCode == 403)
        return Text::Llm::kBadKey;
    if (httpCode == 404)
        return Text::Llm::kBadUrl;
    if (httpCode == 429)
        return Text::Llm::kTooFrequent;
    if (raw.contains(QLatin1String("AccountQuotaExceeded"), Qt::CaseInsensitive))
        return Text::Llm::kQuota;
    if (raw.contains(QLatin1String("timeout"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("timed out"), Qt::CaseInsensitive)) {
        return Text::Llm::kTimeout;
    }
    if (httpCode >= 500)
        return Text::Llm::kUnavailable.arg(httpCode);
    return Text::Llm::kConnFail.arg(raw);
}

} // namespace DeskMate
