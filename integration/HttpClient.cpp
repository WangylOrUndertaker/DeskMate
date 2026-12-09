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

std::optional<QByteArray> HttpClient::get(const QString &url, int timeoutMs)
{
    QNetworkRequest req(url);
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
    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        reply->deleteLater();
        return std::nullopt;
    }
    const QByteArray data = reply->readAll();
    reply->deleteLater();
    return data;
}

} // namespace SpiritPet
