#ifndef IHTTPCLIENT_H
#define IHTTPCLIENT_H

#include <QByteArray>
#include <QMap>
#include <QString>
#include <optional>

namespace DeskMate {

// 集成层接口：联网基建。
// 所有外部 HTTP 调用经本接口，便于统一超时/重试/代理与测试替身。
// 约定：get/post 为同步调用（嵌套 QEventLoop 等待）。**当前无 worker 线程，
// 实际在调用线程（主线程）执行**——等待期间事件循环仍转，UI 不冻结但可重入。
// T-938 订正原「必须在 worker 线程」误述（全仓无线程创建点，静态已确证）。
// 改异步/真 worker 属独立优化任务，不在本次范围。
class IHttpClient
{
public:
    virtual ~IHttpClient() = default;

    // GET；失败返回 std::nullopt，错误信息见 lastError()
    // headers 用于需要鉴权的接口（飞书 OpenAPI 全都要 Authorization: Bearer ...）。
    virtual std::optional<QByteArray> get(const QString &url,
                                          const QMap<QString, QString> &headers = {},
                                          int timeoutMs = 10000) = 0;

    // POST（JSON 或表单，由 headers 决定 Content-Type）
    virtual std::optional<QByteArray> post(const QString &url,
                                           const QByteArray &body,
                                           const QMap<QString, QString> &headers = {},
                                           int timeoutMs = 10000) = 0;

    // 最近一次失败的错误描述（成功后清空）
    virtual QString lastError() const = 0;
};

} // namespace DeskMate

#endif // IHTTPCLIENT_H
