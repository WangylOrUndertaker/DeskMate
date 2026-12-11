#ifndef HTTPCLIENT_H
#define HTTPCLIENT_H

#include <QNetworkAccessManager>
#include <QString>
#include "integration/IHttpClient.h"

namespace SpiritPet {

// IHttpClient 的默认实现：基于 QNetworkAccessManager 的同步阻塞封装。
// 约定：get/post 阻塞当前线程直到完成或超时，必须在 worker 线程调用，禁止在 GUI 线程直接调用。
class HttpClient : public QObject, public IHttpClient
{
    Q_OBJECT
public:
    explicit HttpClient(QObject *parent = nullptr);
    ~HttpClient() override = default;

    std::optional<QByteArray> get(const QString &url,
                                  const QMap<QString, QString> &headers = {},
                                  int timeoutMs = 10000) override;
    std::optional<QByteArray> post(const QString &url,
                                   const QByteArray &body,
                                   const QMap<QString, QString> &headers = {},
                                   int timeoutMs = 10000) override;
    QString lastError() const override { return m_lastError; }

private:
    std::optional<QByteArray> send(QNetworkRequest &request, const QByteArray *body, int timeoutMs);

    QNetworkAccessManager m_nam;
    QString m_lastError;
};

} // namespace SpiritPet

#endif // HTTPCLIENT_H
