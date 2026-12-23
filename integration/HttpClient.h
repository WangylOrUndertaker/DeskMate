#ifndef HTTPCLIENT_H
#define HTTPCLIENT_H

#include <QNetworkAccessManager>
#include <QString>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QQueue>
#include <atomic>
#include <functional>
#include "integration/IHttpClient.h"

namespace DeskMate {

// IHttpClient 的默认实现（T-949 重写：消除嵌套 QEventLoop）。
//
// 旧实现在调用线程（主线程）里用嵌套 QEventLoop 等待——等待期间事件循环仍转，
// 用户再点一次会重入状态机（架构 P1-6 的风险）。
//
// 新实现：请求在**专属 worker 线程**执行（QNetworkAccessManager 生于该线程），
// 调用线程用条件变量等待完成。等待期间调用线程**不跑事件循环**→ 无重入窗口；
// GUI 线程虽被本次同步调用阻塞，但这是 IHttpClient 同步语义的固有代价，
// 且不再有任何嵌套事件循环（integration 层 QEventLoop 清零）。
//
// 接口（get/post/lastError）不变 → 飞书 OAuth/查询链路零改动。
// 真正的全异步（调用方也不阻塞）属后续演进，需改 IHttpClient 为回调式。
class HttpClient : public QObject, public IHttpClient
{
    Q_OBJECT
public:
    explicit HttpClient(QObject *parent = nullptr);
    ~HttpClient() override;

    std::optional<QByteArray> get(const QString &url,
                                  const QMap<QString, QString> &headers = {},
                                  int timeoutMs = 10000) override;
    std::optional<QByteArray> post(const QString &url,
                                   const QByteArray &body,
                                   const QMap<QString, QString> &headers = {},
                                   int timeoutMs = 10000) override;
    QString lastError() const override;

    // T-1009：网络出口统一策略钩子（组合根注入）。每个请求 hop（含重定向逐跳）
    // 发送前强制评估，返回非空=拒绝原因。安全边界从"features 自觉调用"变"结构强制"，
    // 新插件不可能忘记过闸门。未注入时不做策略评估（自测/无网络环境）。
    void setUrlPolicy(std::function<QString(const QString &url)> policy);

    // T-1016（D-126）：已配令牌域谓词（组合根注入）。解析后私网拦截对**用户显式
    // 配了令牌的域名**豁免——D-109/D-115 承诺「配令牌就能读内网站」，内网站点
    // 域名解析到私网是正常形态，不是 rebinding 攻击。IP 字面量直连私网仍恒拒；
    // 未配域解析到私网仍恒拒（E72 安全底线不放松）。未注入=无豁免（自测/保守）。
    void setTrustedHostPredicate(std::function<bool(const QString &host)> pred);

private:
    std::optional<QByteArray> send(const QNetworkRequest &request, const QByteArray *body, int timeoutMs);
    void workerLoop();   // worker 线程主循环：取请求→执行→通知

    struct Pending {
        QNetworkRequest request;
        QByteArray body;
        bool isPost = false;
        int timeoutMs = 10000;
        bool done = false;
        std::optional<QByteArray> result;
        QString error;
    };

    QThread m_worker;
    QMutex m_mutex;
    QWaitCondition m_workAvailable;   // 通知 worker 有新请求
    QWaitCondition m_workDone;        // 通知调用方请求完成
    // D-110：请求队列（原单指针 m_pending 只支持一个在途请求，多调用方并发会互相覆盖）。
    // 工具 worker / 飞书桥 / GUI 命令可能同时发请求；排队串行执行，各自条件变量等自己的。
    QQueue<Pending *> m_queue;        // 待执行请求（m_mutex 保护）
    std::atomic<bool> m_stop{false};
    QString m_lastError;              // m_mutex 保护
    std::function<QString(const QString &)> m_urlPolicy;   // m_mutex 保护（启动期注入）
    std::function<bool(const QString &)> m_trustedHost;    // m_mutex 保护（T-1016 启动期注入）
};

} // namespace DeskMate

#endif // HTTPCLIENT_H
