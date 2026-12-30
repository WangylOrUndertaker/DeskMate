#ifndef OPENAILLMCLIENT_H
#define OPENAILLMCLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QMutex>
#include <QNetworkReply>
#include <QTimer>
#include <QJsonValue>
#include <QJsonObject>
#include <QStringList>
#include <QMap>
#include <QNetworkRequest>
#include <functional>

#include "integration/ILlmClient.h"
#include "integration/LlmErrorText.h"   // T-1039（D-143）：emitClassifiedFailure 用 LlmErrorInfo

namespace DeskMate {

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

    int chat(const QList<ChatMessage> &messages,
             const QJsonArray &tools = QJsonArray()) override;
    int chatWithConfig(const LlmConfig &config,
                       const QList<ChatMessage> &messages,
                       const QJsonArray &tools = QJsonArray()) override;
    void cancel() override;
    bool isBusy() const override { return m_reply != nullptr; }

    // 供测试注入：返回 http://127.0.0.1:port/v1 之类的本地地址替换 baseUrl
    // （selftest E13 用本地 QTcpServer 模拟流式响应，不访问外网）
    void setEndpointOverride(const QString &url);

    // T-1034（D-139）：测试注入首字/空闲超时阈值（仅 selftest 缩短等待用；默认走
    // kFirstTokenMs/kIdleMs，传 <=0 表示该项不变）。
    void setIdleTimeoutsForTest(int firstTokenMs, int idleMs);

    // T-1033（D-138）：请求体惩罚护栏（抑制模型复读）。模型服务若不支持这些参数
    // （返回 400 unsupported/invalid 之一）会自动去掉两参数重发一次并记住（本实例不再带）。
    //
    // T-1036（D-141）：**移除 max_tokens=4096**。根因：对推理型模型（deepseek-v4.1-flash 等），
    // 单轮 max_tokens 同时限制「思考 + 正文」；思考稍长就被服务端按上限截断，正文还没开始
    // 就 finish_reason=length，客户端当时不认 length，空正文时误报「只返回思考请换模型」，
    // 长任务多轮思考时反复中断。惩罚项保留（不限长，只抑复读）。
    static constexpr double kFrequencyPenalty = 0.3;
    static constexpr double kPresencePenalty = 0.2;

    // D-111：回复图落盘目录由组合根注入（DataPaths::imagesDir）。
    // integration 层不得依赖 platform（分层门禁）；未注入 → 不落图、只回文字，
    // 绝不回退系统 temp（用户铁律：运行时缓存永远在配置的保存路径下）。
    void setImagesDirProvider(std::function<QString()> provider) { m_imagesDirProvider = std::move(provider); }

private slots:
    void onReadyRead();
    void onFinished();

private:
    // T-1039（D-143）：按分类结果发结构化信号并发出 failed（先分类信号、后 failed）。
    void emitClassifiedFailure(int id, const LlmErrorInfo &info);
    // T-1034（D-139）：SSE 增量解析本体。armIdle=false 表示收尾解析（onFinished 里
    // 捡最后一行），**不得**重启空闲计时器——否则请求结束后会残留一个计时器，到点发幽灵失败。
    void parseReadyRead(bool armIdle);
    void resetRequestState();
    int sendChat(const LlmConfig &config, const QList<ChatMessage> &messages,
                 const QJsonArray &tools);
    QString endpointFor(const LlmConfig &config) const;
    QString friendlyError(const QString &raw, int httpCode) const;

    // 三段超时阈值（T-243）。取值的依据是用户实际遇到的场景，不是凭感觉：
    //   · 连接 15s：国内到海外 API 的 TLS 握手 + 首字节往返，10s 在弱网下偏紧
    //   · 首字 90s：推理型模型思考 20~60s 不出字是常态；给太短就等于"能用的模型也用不了"
    //   · 空闲 30s：已经开讲了却半分钟不出一个字，基本可以判定流断了
    static constexpr int kConnectMs = 15000;
    static constexpr int kFirstTokenMs = 90000;
    static constexpr int kIdleMs = 30000;
    // T-1034（D-139）：运行时阈值（默认等于上面三个常量；测试可经 setIdleTimeoutsForTest 缩短）。
    int m_firstTokenMs = kFirstTokenMs;
    int m_idleMs = kIdleMs;

    QNetworkAccessManager m_nam;
    LlmConfig m_config;
    QString m_endpointOverride;
    std::function<QString()> m_imagesDirProvider;   // D-111：组合根注入保存根 images/
    QNetworkReply *m_reply = nullptr;
    int m_requestId = 0;          // 最近一次请求的 id（0 表示无进行中请求）
    int m_activeId = 0;           // 当前收到增量所属的请求 id
    QTimer *m_idleTimer = nullptr;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_buffer;         // SSE 按行切分前的残留字节（跨 readyRead 拼接）
    QString m_fullText;          // 本次请求已收到的增量文本之和（finished 时一次性给出）
    QString m_reasoningText;     // T-999：本次请求已收到的思考过程增量之和（诊断/日志用）
    bool m_sawDone = false;      // 是否收到 data: [DONE]
    // T-1033（D-138）：请求体护栏降级状态——本次请求是否带了三参数（m_guardSent）、
    // 该客户端实例是否还允许带（m_guardParamsAllowed，遇到不支持后置 false）、
    // 重发用的原始请求与去掉三参数的 body。
    bool m_guardSent = false;
    bool m_guardParamsAllowed = true;
    QNetworkRequest m_lastRequest;
    QJsonObject m_retryBody;

    // T-1036（D-141）：本轮服务端给的 finish_reason（取最后一次非空值）。
    // 关键值 "length" = 单轮输出到上限被服务端截断（思考/正文/工具参数都可能是半截）。
    // 此前全仓不读它，于是被截断时仍按「正常结束」处理：空正文误报成
    // 「只返回思考请换模型」，有半截正文则把截断内容当完整回复落盘。
    QString m_finishReason;

    // T-924：记录本次流是否出现过 **只给 reasoning、不给 content** 的增量。
    //   背景（实测 2026-12-15，内置免费通道）：部分推理型模型的流式增量长这样
    //     {"delta":{"reasoning":"User asks..."}}      ← 思维链，非正文
    //     {"delta":{"content":""}}                    ← 正文一直是空串
    //   本客户端只认 content，于是整轮 fullText 为空 → 界面上是**空气泡**，
    //   用户看到的就是"对面没回复"，且没有任何报错可查。
    //   记下来是为了在 finished 时能给出准确原因，而不是默默交个空串上去。
    bool m_sawReasoningOnly = false;

    // T-255：本条回复已收下的图片本地路径（模型返回多模态内容时才有）。
    // 只在内存里累积，finished 时由上层取用；临时文件由上层决定何时清理，
    // 因为对话历史里存的是路径，过早删除会让历史里的图变成"图片已不在本地"。
    QStringList m_replyImages;
    QMutex m_imageMutex;   // T-949：保护 m_replyImages（后台下载线程与主线程共享）

    // ---- D-92：function calling ----
    // 流式 tool_calls 按 index 分片到达（id/name 通常首片给全，arguments 逐片拼），
    // 这里按 index 累积，finish_reason=tool_calls 时一次性经 toolCallsReceived 报出。
    struct PendingToolCall {
        QString id;
        QString name;
        QString arguments;
    };
    QMap<int, PendingToolCall> m_pendingToolCalls;
    bool m_sawToolCalls = false;   // 本轮 finish_reason 是否为 tool_calls

    // 解析一条 SSE data 负载里的 content：
    // 既支持字符串形式（多数厂商），也支持数组形式（OpenAI 多模态）：
    //   "content": "你好"
    //   "content": [{"type":"text","text":"你好"},
    //               {"type":"image_url","image_url":{"url":"https://..."}}]
    // 返回提取到的文本增量；图片走 imageReceived 信号并记录到 m_replyImages。
    QString consumeContent(const QJsonValue &content, int requestId);
    // T-949：图下载在后台线程完成后，经此方法回主线程记录+发信号（线程安全）。
    void noteReplyImage(int requestId, const QString &path);
};

} // namespace DeskMate

#endif // OPENAILLMCLIENT_H
