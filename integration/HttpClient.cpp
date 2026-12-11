#include "integration/HttpClient.h"

#include <QEventLoop>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace SpiritPet {

HttpClient::HttpClient(QObject *parent)
    : QObject(parent)
{
}

std::optional<QByteArray> HttpClient::get(const QString &url,
                                          const QMap<QString, QString> &headers,
                                          int timeoutMs)
{
    QNetworkRequest req(url);
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    return send(req, nullptr, timeoutMs);
}

std::optional<QByteArray> HttpClient::post(const QString &url,
                                           const QByteArray &body,
                                           const QMap<QString, QString> &headers,
                                           int timeoutMs)
{
    QNetworkRequest req(url);
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    return send(req, &body, timeoutMs);
}

std::optional<QByteArray> HttpClient::send(QNetworkRequest &request, const QByteArray *body, int timeoutMs)
{
    m_lastError.clear();
    QNetworkReply *reply = body
        ? m_nam.post(request, *body)
        : m_nam.get(request);

    QEventLoop loop;
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    if (!reply->isFinished()) {
        reply->abort();
        m_lastError = QStringLiteral("timeout after %1 ms: %2").arg(timeoutMs).arg(request.url().toString());
        reply->deleteLater();
        return std::nullopt;
    }

    // 先把响应体读出来再判断错误：飞书/OpenAI 这类接口在 HTTP 4xx 时会返回
    // **带业务错误码的 JSON 体**（例如飞书 code=99991672 表示缺权限）。
    // 旧实现遇到非 2xx 就直接丢弃响应体，导致上层只能看到一个笼统的网络错误，
    // 无法告诉用户真正原因（是缺权限、token 过期，还是没有使用权限）。
    const QByteArray data = reply->readAll();
    const int httpStatus =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString netErr = reply->errorString();
    const QNetworkReply::NetworkError err = reply->error();
    reply->deleteLater();

    if (err != QNetworkReply::NoError) {
        // 有响应体：交给上层解析业务错误码（这才是可展示给用户的原因）
        if (!data.isEmpty()) {
            m_lastError = QStringLiteral("HTTP %1").arg(httpStatus);
            return data;
        }
        m_lastError = netErr;
        return std::nullopt;
    }
    return data;
}

} // namespace SpiritPet
