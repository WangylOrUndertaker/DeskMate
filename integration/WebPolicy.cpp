#include "integration/WebPolicy.h"

#include <QUrl>
#include <QHostAddress>

namespace DeskMate {

bool isPrivateAddress(const QString &host)
{
    const QHostAddress addr(host);
    if (addr.isNull())
        return false;   // 不是 IP 字面量（域名解析后的校验由抓取层做）
    if (addr.isLoopback())
        return true;
    const quint32 v4 = addr.toIPv4Address();
    if (v4 == 0)
        return addr.protocol() == QAbstractSocket::IPv6Protocol
               && (host == QLatin1String("::1") || host.startsWith(QLatin1String("fc"))
                   || host.startsWith(QLatin1String("fd")));
    const quint32 b1 = v4 >> 24, b2 = (v4 >> 16) & 0xFF;
    if (b1 == 10 || b1 == 127) return true;
    if (b1 == 172 && b2 >= 16 && b2 <= 31) return true;
    if (b1 == 192 && b2 == 168) return true;
    if (b1 == 169 && b2 == 254) return true;
    return false;
}

WebDecision evaluateWebUrl(const QString &rawUrl, const WebPolicyInput &in)
{
    WebDecision d;
    const QString trimmed = rawUrl.trimmed();
    const QUrl u(trimmed);
    if (!u.isValid() || u.host().isEmpty()) {
        d.reason = QStringLiteral("这不是一个有效的网址：%1").arg(trimmed.left(80));
        return d;
    }
    const QString scheme = u.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        d.reason = QStringLiteral("只支持 http/https 网址，不支持 %1://").arg(scheme);
        return d;
    }
    d.normalizedUrl = QString::fromLatin1(u.toEncoded());

    // 安全底线（无论开关状态）：拒绝私有网段 IP 直连（防 SSRF）。
    const QString host = u.host();
    if (isPrivateAddress(host)) {
        d.reason = QStringLiteral(
            "出于安全考虑，不允许直连内网/本机地址（%1）。"
            "如需访问内网站点，请在浏览器打开后把内容发给我。").arg(host);
        return d;
    }

    // D-109：全网开关开 → 任意公网 URL 放行（按路由决策树走）。
    if (in.openNet) {
        d.allowed = true;
        return d;
    }

    // D-109：全网开关关 → 只允许「已配令牌的站点」（用户配置的地方）。
    if (in.hostConfigured) {
        d.allowed = true;
        return d;
    }

    // 开关关 + 未配令牌 → 拒绝，引导开全网开关或配令牌。
    d.reason = QStringLiteral(
        "%1 还没配访问令牌，且全网开关未开启。"
        "可以到设置页「站点令牌」为该域配只读令牌，"
        "或点对话页输入框内的联网按钮开启全网后再查。").arg(host);
    return d;
}

} // namespace DeskMate