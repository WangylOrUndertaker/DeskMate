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
//   - 超时分三段（T-243 重新划分，原先是"连接 10s + 空闲 30s"两段，会把慢模型误判成超时）：
//       kConnectMs      连接超时：TCP/TLS 建连 + 请求头往返
//       kFirstTokenMs   首字超时：请求已发出，等模型吐第一个字。推理型模型可能要想
//                       十几二十秒且一个字节都不发，所以这里给得比空闲超时更宽
//       kIdleMs         流中途空闲：已经收到过内容，这么久没有新内容才算卡住
//     关键：首包一到就停掉连接计时器。原先只在 chat() 里 start、onFinished 里 stop，
//     两个计时器在请求建立后同时跑，慢首包会被"连接超时"误杀——用户看到的
//     "有时候正常还是报超时"就是这个，报的不是真超时，是计时器没归位。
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

    // 三段超时阈值（T-243）。取值的依据是用户实际遇到的场景，不是凭感觉：
    //   · 连接 15s：国内到海外 API 的 TLS 握手 + 首字节往返，10s 在弱网下偏紧
    //   · 首字 90s：推理型模型思考 20~60s 不出字是常态；给太短就等于"能用的模型也用不了"
    //   · 空闲 30s：已经开讲了却半分钟不出一个字，基本可以判定流断了
    static constexpr int kConnectMs = 15000;
    static constexpr int kFirstTokenMs = 90000;
    static constexpr int kIdleMs = 30000;

    QNetworkAccessManager m_nam;
    LlmConfig m_config;
    QString m_endpointOverride;
    QNetworkReply *m_reply = nullptr;
    int m_requestId = 0;          // 最近一次请求的 id（0 表示无进行中请求）
    int m_activeId = 0;           // 当前收到增量所属的请求 id
    QTimer *m_idleTimer = nullptr;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_buffer;         // SSE 按行切分前的残留字节（跨 readyRead 拼接）
    QString m_fullText;          // 本次请求已收到的增量文本之和（finished 时一次性给出）
    bool m_sawDone = false;      // 是否收到 data: [DONE]
};

} // namespace SpiritPet

#endif // OPENAILLMCLIENT_H
