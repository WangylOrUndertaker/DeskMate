#ifndef OPENAILLMCLIENT_H
#define OPENAILLMCLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

#include "integration/ILlmClient.h"

namespace SpiritPet {

// ILlmClient 的默认实现：OpenAI 兼容接口的流式（SSE）客户端。
//
// 设计要点：
//   - 全异步（QNetworkAccessManager），不阻塞 GUI 线程；回复逐段经 deltaReceived 报出
//   - 兼容"基础地址"与"完整地址"两种写法：用户填 https://ark.cn-beijing.volces.com/api/plan/v3
//     时自动补 /chat/completions；直接填完整地址也照常工作（换厂商不改代码）
//   - 超时分两段：连接 10s + 首包 30s，之后每段增量刷新空闲超时；流中断开连接即报错
//   - 取消 = abort()；正在进行的请求 id 不会收到 finished，避免把半截回复当完整
//   - 错误转成用户可读的中文（密钥无效 / 额度用尽 / 超时 / 网络不可用），面板直接显示
class OpenAiLlmClient : public ILlmClient
{
    Q_OBJECT
public:
    // parent：QObject 父对象（通常为 nullptr，由组合根栈/堆对象持有）
    // 注意：QNetworkAccessManager 在 C++ 构造的线程创建，必须在此线程调用 chat()
    explicit OpenAiLlmClient(QObject *parent = nullptr);
    ~OpenAiLlmClient() override;

    void setConfig(const LlmConfig &config) override;
    LlmConfig config() const override { return m_config; }
    bool isConfigured() const override { return m_config.isComplete(); }

    int chat(const QList<ChatMessage> &messages) override;
    void cancel() override;
    bool isBusy() const override { return m_reply != nullptr; }

    // 供测试注入：返回 http://127.0.0.1:port/v1 之类的本地地址替换 baseUrl
    // （selftest E13 用本地 QTcpServer 模拟流式响应，不访问外网）
    void setEndpointOverride(const QString &url);

private slots:
    void onReadyRead();
    void onFinished();

private:
    void resetRequestState();
    QString endpoint() const;
    QString friendlyError(const QString &raw, int httpCode) const;

    QNetworkAccessManager m_nam;
    LlmConfig m_config;
    QString m_endpointOverride;
    QNetworkReply *m_reply = nullptr;
    int m_requestId = 0;          // 最近一次请求的 id（0 表示无进行中请求）
    int m_activeId = 0;           // 当前收到增量所属的请求 id
    int m_idleTimeoutMs = 30000;
    int m_connectTimeoutMs = 10000;
    int m_idleTimerId = 0;        // 首包/增量间空闲超时
    QTimer *m_idleTimer = nullptr;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_buffer;         // SSE 按行切分前的残留字节（跨 readyRead 拼接）
    QString m_fullText;          // 本次请求已收到的增量文本之和（finished 时一次性给出）
    bool m_sawDone = false;      // 是否收到 data: [DONE]
};

} // namespace SpiritPet

#endif // OPENAILLMCLIENT_H
