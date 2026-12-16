#include "integration/LlmErrorText.h"

namespace DeskMate {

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
                                     ? QStringLiteral("请等 %1 秒").arg(waitSec)
                                     : QStringLiteral("请约一分钟后");
        return QStringLiteral("内置免费通道有频率限制（每 45 秒 1 条消息），%1再发。"
                              "如需连续对话，请在设置里填入自己的 API Key 走自定义接口。")
            .arg(waitText);
    }
    if (httpCode == 401 || httpCode == 403)
        return QStringLiteral("密钥无效或已过期，请在设置里更新 API Key");
    if (httpCode == 404)
        return QStringLiteral("接口地址不正确（404），请检查 Base URL");
    if (httpCode == 429)
        return QStringLiteral("请求过于频繁或额度已用尽，请稍后再试");
    if (raw.contains(QLatin1String("AccountQuotaExceeded"), Qt::CaseInsensitive))
        return QStringLiteral("账户额度已用尽，请检查该 API Key 的可用额度");
    if (raw.contains(QLatin1String("timeout"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("timed out"), Qt::CaseInsensitive)) {
        return QStringLiteral("模型响应超时，请稍后重试");
    }
    if (httpCode >= 500)
        return QStringLiteral("模型服务暂时不可用（%1），请稍后重试").arg(httpCode);
    return QStringLiteral("连接模型服务失败：%1").arg(raw);
}

} // namespace DeskMate
