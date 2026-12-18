#include "integration/HttpClient.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QEventLoop>
#include <QMutexLocker>
#include <QCoreApplication>

namespace DeskMate {

// T-949：请求在专属 worker 线程执行，调用线程条件变量等待。
// worker 线程内部仍用一个**局部** QEventLoop 等 QNetworkReply::finished——
// 那是 worker 自己的事件循环（不是嵌套在调用线程里），调用线程不跑任何事件循环，
// 因此没有重入窗口。integration 层「调用线程嵌套 QEventLoop」的形态被消除。
//
// 为什么 worker 内还要 QEventLoop：QNetworkAccessManager 是异步的，
// 要在 worker 线程里「同步拿到结果」必须有一个事件循环驱动它。
// 这个循环只属于 worker，与 GUI 线程隔离——正是架构要求的「真 worker 线程」。

HttpClient::HttpClient(QObject *parent)
    : QObject(parent)
{
    // worker 线程：QNetworkAccessManager 必须生于它、用在它。
    m_worker.setObjectName(QStringLiteral("DeskMate-HttpWorker"));
    connect(&m_worker, &QThread::started, this, [this]() { workerLoop(); },
            Qt::DirectConnection);
    m_worker.start();
}

HttpClient::~HttpClient()
{
    {
        QMutexLocker lk(&m_mutex);
        m_stop.store(true);
        m_workAvailable.wakeAll();
    }
    m_worker.quit();
    m_worker.wait(3000);
}

void HttpClient::workerLoop()
{
    // NAM 生于 worker 线程（此函数在 worker 线程执行），只在本线程用。
    QNetworkAccessManager nam;

    forever {
        Pending *p = nullptr;
        {
            QMutexLocker lk(&m_mutex);
            while (m_queue.isEmpty() && !m_stop.load())
                m_workAvailable.wait(&m_mutex);
            if (m_stop.load())
                return;
            p = m_queue.dequeue();   // D-110：队列取请求（支持多调用方并发排队）
        }

        // 在 worker 线程发请求，用 worker 自己的事件循环等完成。
        QNetworkReply *reply = p->isPost
            ? nam.post(p->request, p->body)
            : nam.get(p->request);

        QEventLoop loop;   // worker 局部循环，非嵌套于调用线程
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timeout.start(p->timeoutMs);
        loop.exec();

        QByteArray data;
        QString error;
        bool hasBody = false;   // 错误时是否仍保留响应体（交上层解析业务错误码）
        if (!reply->isFinished()) {
            reply->abort();
            error = QStringLiteral("timeout after %1 ms: %2")
                        .arg(p->timeoutMs).arg(p->request.url().toString());
        } else {
            // 先读响应体再判错误：飞书/OpenAI 在 4xx 时返回带业务错误码的 JSON 体，
            // 丢弃它会让上层只看到笼统网络错误（T-924 教训，保留原语义）。
            data = reply->readAll();
            const int httpStatus =
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QString netErr = reply->errorString();
            if (reply->error() != QNetworkReply::NoError) {
                if (!data.isEmpty()) {
                    error = QStringLiteral("HTTP %1").arg(httpStatus);
                    hasBody = true;   // 有响应体：保留 data
                } else {
                    error = netErr;
                }
            }
        }
        reply->deleteLater();

        {
            QMutexLocker lk(&m_mutex);
            // 成功 → data；错误但有响应体 → data（上层解析业务码）；错误无体 → nullopt
            p->result = (error.isEmpty() || hasBody)
                            ? std::optional<QByteArray>(data) : std::nullopt;
            p->error = error;
            p->done = true;
            m_lastError = error;   // D-110：完成即记最近错误（调用方醒后读 lastError 一致）
            m_workDone.wakeAll();
        }
    }
}

std::optional<QByteArray> HttpClient::send(const QNetworkRequest &request, const QByteArray *body, int timeoutMs)
{
    Pending p;
    p.request = request;
    p.isPost = (body != nullptr);
    if (body) p.body = *body;
    p.timeoutMs = timeoutMs;

    {
        QMutexLocker lk(&m_mutex);
        m_queue.enqueue(&p);          // D-110：排队（多调用方并发安全）
        m_workAvailable.wakeAll();
        // 调用线程在此等待——**不跑事件循环**，无重入窗口。
        // 注意：调用方若是 GUI 线程仍会被阻塞（同步语义固有代价）；
        // D-110 起产品路径的工具/飞书查询都在 worker 线程调本方法，GUI 不再进来。
        while (!p.done)
            m_workDone.wait(&m_mutex);
        return p.result;
    }
}

std::optional<QByteArray> HttpClient::get(const QString &url,
                                          const QMap<QString, QString> &headers,
                                          int timeoutMs)
{
    QNetworkRequest req{QUrl(url)};
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    return send(req, nullptr, timeoutMs);
}

std::optional<QByteArray> HttpClient::post(const QString &url,
                                           const QByteArray &body,
                                           const QMap<QString, QString> &headers,
                                           int timeoutMs)
{
    QNetworkRequest req{QUrl(url)};
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    return send(req, &body, timeoutMs);
}

QString HttpClient::lastError() const
{
    QMutexLocker lk(&const_cast<HttpClient *>(this)->m_mutex);
    return m_lastError;
}

} // namespace DeskMate
