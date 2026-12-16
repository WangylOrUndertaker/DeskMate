#ifndef IHTTPCLIENT_H
#define IHTTPCLIENT_H

#include <QByteArray>
#include <QMap>
#include <QString>
#include <optional>

namespace DeskMate {

// 集成层接口：联网基建。
// 所有外部 HTTP 调用经本接口，便于统一超时/重试/代理与测试替身。
// 约定（T-949 重写）：get/post 对调用方仍是同步语义，但**请求在专属 worker
// 线程执行**（HttpClient 内部 QThread + 条件变量），调用线程等待期间不跑事件
// 循环 → 无嵌套 QEventLoop、无重入窗口。integration 层调用线程嵌套事件循环已清零。
// 调用方（飞书 OAuth/查询）在 GUI 线程同步等待是 IHttpClient 同步语义的固有代价；
// 真正全异步（调用方也不阻塞）需把接口改回调式，属后续演进。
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
