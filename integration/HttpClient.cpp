#include "integration/HttpClient.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QEventLoop>
#include <QMutexLocker>
#include <QCoreApplication>
#include <QHostInfo>
#include <QHostAddress>
#include <QElapsedTimer>
#include <QDateTime>
#include <QHash>
#include <QPair>
#include "integration/WebPolicy.h"

namespace DeskMate {

// T-1009：解析后私网复核（防 DNS rebinding）。域名→IP 后逐个判私网；
// 解析失败放行（后续连接自会失败），解析到私网一律拒绝。带 60s 缓存避免重复 DNS。
static bool resolvesToPrivate(const QString &host)
{
    static QMutex cacheMutex;
    static QHash<QString, QPair<qint64, bool>> cache;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    {
        QMutexLocker lk(&cacheMutex);
        auto it = cache.constFind(host);
        if (it != cache.constEnd() && now - it->first < 60000)
            return it->second;
    }
    const QHostInfo info = QHostInfo::fromName(host);
    bool priv = false;
    for (const QHostAddress &a : info.addresses())
        if (isPrivateAddress(a.toString())) { priv = true; break; }
    QMutexLocker lk(&cacheMutex);
    cache[host] = qMakePair(now, priv);
    return priv;
}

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

        // T-1009：手动重定向 + 逐跳闸门。每个 hop 发送前先过策略钩子 + 解析后私网复核，
        // 重定向不自动跟随（NoLessSafeRedirectPolicy 手动实现），逐跳重新评估，
        // 防 DNS rebinding / 重定向到内网绕过。总时长仍受 p->timeoutMs 约束。
        std::function<QString(const QString &)> policy;
        std::function<bool(const QString &)> trustedHost;
        {
            QMutexLocker lk(&m_mutex);
            policy = m_urlPolicy;
            trustedHost = m_trustedHost;
        }
        QElapsedTimer clock;
        clock.start();
        QNetworkRequest req = p->request;
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
        QByteArray body = p->body;
        bool isPost = p->isPost;

        QByteArray data;
        QString error;
        bool hasBody = false;   // 错误时是否仍保留响应体（交上层解析业务错误码）
        int redirects = 0;
        forever {
            const QString url = req.url().toString();
            const QString host = req.url().host();
            // 逐跳安全底线：私网 IP 字面量恒拒；解析后私网（防 rebinding）对
            // 未配令牌的域恒拒。T-1016：用户显式配了令牌的域名豁免解析后拦截——
            // 内网站点域名解析到私网是正常形态（D-109「配令牌就能读内网站」）。
            const bool trusted = trustedHost && trustedHost(host);
            if (isPrivateAddress(host) || (!trusted && resolvesToPrivate(host))) {
                error = QStringLiteral("出于安全考虑，不允许直连内网/本机地址（%1）").arg(host);
                break;
            }
            if (policy) {
                const QString reason = policy(url);
                if (!reason.isEmpty()) { error = reason; break; }
            }
            const int remain = p->timeoutMs - int(clock.elapsed());
            if (remain <= 0) {
                error = QStringLiteral("timeout after %1 ms: %2").arg(p->timeoutMs).arg(url);
                break;
            }
            QNetworkReply *reply = isPost ? nam.post(req, body) : nam.get(req);
            QEventLoop loop;   // worker 局部循环，非嵌套于调用线程
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            timeout.start(remain);
            loop.exec();
            if (!reply->isFinished()) {
                reply->abort();
                reply->deleteLater();
                error = QStringLiteral("timeout after %1 ms: %2").arg(p->timeoutMs).arg(url);
                break;
            }
            data = reply->readAll();
            const int httpStatus =
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QVariant redir = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
            const QString netErr = reply->errorString();
            const QNetworkReply::NetworkError netCode = reply->error();
            reply->deleteLater();
            // 重定向：逐跳重新过闸门（303/POST→GET 按 RFC；其余保持方法）
            if (redir.isValid() && !redir.toUrl().isEmpty()
                && (httpStatus == 301 || httpStatus == 302 || httpStatus == 303
                    || httpStatus == 307 || httpStatus == 308)) {
                if (++redirects > 5) { error = QStringLiteral("重定向次数过多"); break; }
                QUrl next = req.url().resolved(redir.toUrl());
                req.setUrl(next);
                if (httpStatus == 303 || ((httpStatus == 301 || httpStatus == 302) && isPost)) {
                    isPost = false;
                    body.clear();
                }
                data.clear();
                continue;
            }
            if (netCode != QNetworkReply::NoError) {
                if (!data.isEmpty()) {
                    error = QStringLiteral("HTTP %1").arg(httpStatus);
                    hasBody = true;   // 有响应体：保留 data
                } else {
                    error = netErr;
                }
            }
            break;
        }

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

void HttpClient::setUrlPolicy(std::function<QString(const QString &)> policy)
{
    QMutexLocker lk(&m_mutex);
    m_urlPolicy = std::move(policy);
}

void HttpClient::setTrustedHostPredicate(std::function<bool(const QString &)> pred)
{
    QMutexLocker lk(&m_mutex);
    m_trustedHost = std::move(pred);
}

} // namespace DeskMate
