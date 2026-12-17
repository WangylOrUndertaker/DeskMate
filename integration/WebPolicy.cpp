#include "integration/WebPolicy.h"

#include <QUrl>
#include <QHostAddress>
#include <QRegularExpression>

namespace DeskMate {

bool matchAllowlistEntry(const QString &host, const QString &path, const QString &entry)
{
    QString e = entry.trimmed().toLower();
    if (e.isEmpty())
        return false;
    // 允许用户直接粘贴完整 URL 当白名单条目：取其 host+path。
    if (e.contains(QLatin1String("://"))) {
        const QUrl u(e);
        if (!u.isValid() || u.host().isEmpty())
            return false;
        e = u.host().toLower() + u.path();
    }
    // 拆 entry 的 host 与路径前缀
    const int slash = e.indexOf(QLatin1Char('/'));
    const QString eHost = (slash >= 0 ? e.left(slash) : e);
    const QString ePrefix = (slash >= 0 ? e.mid(slash) : QString());

    const QString h = host.toLower();
    // 通配子域：*.example.com 匹配 a.example.com（不含 example.com 本身）
    if (eHost.startsWith(QLatin1String("*."))) {
        const QString base = eHost.mid(2);
        if (!h.endsWith(QLatin1Char('.') + base))
            return false;
    } else if (h != eHost) {
        // 精确 host：子域不自动越权
        return false;
    }
    if (ePrefix.isEmpty())
        return true;   // 只配了 host：该 host 全部路径放行
    // 路径前缀匹配（大小写敏感——路径是大小写敏感的）
    QString p = path.isEmpty() ? QStringLiteral("/") : path;
    return p.startsWith(ePrefix);
}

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

    if (!in.enabled) {
        d.reason = QStringLiteral(
            "联网查询未开启。请到设置页打开「联网查询」开关，"
            "并把要查的域名加入白名单后再试。");
        return d;
    }

    const QString host = u.host();
    const QString path = u.path();
    for (const QString &entry : in.allowlist) {
        if (matchAllowlistEntry(host, path, entry)) {
            d.allowed = true;
            d.inAllowlist = true;
            return d;   // 白名单内不计量
        }
    }

    if (!in.openNet) {
        d.reason = QStringLiteral(
            "%1 不在白名单里。可以到设置页把它加入「允许访问的域名」，"
            "或打开「允许全网」开关（有每日次数上限）。").arg(host);
        return d;
    }

    if (isPrivateAddress(host)) {
        d.reason = QStringLiteral(
            "全网模式不允许直连内网/本机地址（%1）。"
            "如确需访问，请把它显式加入白名单。").arg(host);
        return d;
    }

    if (in.usedToday >= in.dailyLimit) {
        d.reason = QStringLiteral(
            "今天的全网查询次数已用完（%1/%2）。白名单内的域名不受此限；"
            "明天额度重置，或到设置页调高上限。").arg(in.usedToday).arg(in.dailyLimit);
        return d;
    }

    d.allowed = true;
    d.countsAgainstLimit = true;
    return d;
}

} // namespace DeskMate
