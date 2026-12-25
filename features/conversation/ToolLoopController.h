#ifndef TOOLLOOPCONTROLLER_H
#define TOOLLOOPCONTROLLER_H

#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QHash>
#include <functional>

#include "integration/ILlmClient.h"
#include "core/CapabilityBus.h"

namespace DeskMate {

class ToolLoopController : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxToolRounds = 20;
    // T-1033（D-138）：同一工具同参数反复调用的熔断阈值（第 3 次同签名即暂停，不再执行该批）。
    static constexpr int kMaxSameCallRepeats = 3;

    // T-1024（D-134）：新增 steps（有序步骤时间线：每轮思考/每次工具各一步，带用时）。
    using AppendMessageFn = std::function<void(const QString &role, const QString &content,
                                               const QStringList &images, const QString &format,
                                               const QString &reasoning, const QJsonArray &tools,
                                               const QJsonArray &steps)>;
    using SaveFn = std::function<void()>;
    using BusyFn = std::function<void(bool)>;
    using ErrorFn = std::function<void(const QString &)>;
    using ToolsJsonFn = std::function<QJsonArray()>;
    using ChatFn = std::function<int(const QList<ChatMessage> &, const QJsonArray &)>;
    using StreamingClearFn = std::function<void()>;
    // T-1015（D）：工具执行成功回调（承接/学习回记用）。
    using ToolExecutedFn = std::function<void(const QString &name, const QJsonObject &args)>;

    explicit ToolLoopController(CapabilityBus *bus, QObject *parent = nullptr);

    void setBus(CapabilityBus *bus) { m_bus = bus; }
    void setAppendMessage(AppendMessageFn f) { m_append = std::move(f); }
    void setSave(SaveFn f) { m_save = std::move(f); }
    void setBusy(BusyFn f) { m_busyFn = std::move(f); }
    void setError(ErrorFn f) { m_errorFn = std::move(f); }
    void setToolsJson(ToolsJsonFn f) { m_toolsJson = std::move(f); }
    void setChat(ChatFn f) { m_chat = std::move(f); }
    void setStreamingClear(StreamingClearFn f) { m_streamClear = std::move(f); }
    void setToolExecuted(ToolExecutedFn f) { m_toolExecuted = std::move(f); }

    void setContext(const QList<ChatMessage> &ctx) { m_toolContext = ctx; }
    void onToolCalls(int requestId, const QList<ToolCall> &calls, int activeRequest);
    void startToolBatch(int requestId, const QList<ToolCall> &calls);
    void runNextTool();
    void finishToolBatch();
    bool continueToolLoop();
    void stopToolLoop();
    void cancel();
    void reset();

    bool toolLimitReached() const { return m_toolLimitReached; }
    // T-1033（D-138）：暂停原因（"rounds" / "repeat"；未暂停为空）。
    QString toolLimitReason() const { return m_toolLimitReason; }
    void injectToolLimitForTest(bool reached);
    QString collectToolPartial() const;

    // T-1024（D-134）：思考/工具步骤统一成有序时间线 m_pendingSteps。
    // appendReasoning：模型 reasoning 字段增量（老链路）——累积到 live 缓冲并开始/延续计时；
    // appendThinkStep：<think> 标签里的一整段思考封口成一步（ms<0 时按计时时钟现算）；
    // sealLiveThink：把 live 缓冲封口成一步（工具调用前/结束时/取消时调）；空缓冲不产生步骤。
    void appendReasoning(const QString &text);
    // mergeReasoning=true：封口的 <think> 曲折思考同时并入兼容字段 pendingReasoning（工具轮次用；
    // 最后一轮的思考由 finalizeAssistantOutput 合并，传 false 防重复拼接）。
    // reasoning 字段链路（appendReasoning）已在增量时进了 pendingReasoning，封口不重复合并。
    void appendThinkStep(const QString &text, int ms = -1, bool mergeReasoning = false);
    void appendToolStep(const QJsonObject &step, int ms = 0);
    void sealLiveThink(bool mergeReasoning = false);
    // 一次流式尾巴的思考封口：带 <think> 标签取标签内思考；无标签则封口 reasoning 字段链路
    // 的 live 缓冲。两条链路同一时刻只有一条在产思考，避免重复步骤（S10 门面瘦身）。
    void sealStreamingThink(const QString &streamingText, bool mergeReasoning = false);
    void beginThinkIfIdle();
    QString pendingReasoning() const { return m_pendingReasoning; }
    QJsonArray pendingToolSteps() const { return m_pendingToolSteps; }
    QJsonArray pendingSteps() const { return m_pendingSteps; }
    void clearTurnMeta();

    int localToolGen() const { return m_localToolGen; }
    int bumpLocalToolGen() { return ++m_localToolGen; }
    int feishuBridgeGen() const { return m_feishuBridgeGen; }
    int bumpFeishuBridgeGen() { return ++m_feishuBridgeGen; }

signals:
    void toolLimitChanged();
    void busyChanged();
    void messagesChanged();
    void streamingChanged();
    void errorChanged();
    void activeRequestChanged(int id);

private:
    void clearToolLimit();
    void reachToolLimit(const QString &reason);
    void setBusy(bool b);
    void setError(const QString &e);

    CapabilityBus *m_bus = nullptr;
    QList<ChatMessage> m_toolContext;
    int m_toolRound = 0;
    bool m_toolLimitReached = false;
    QString m_toolLimitReason;
    QHash<QString, int> m_sigCounts;   // T-1033（D-138）：工具调用签名出现次数
    QList<QPair<QString, QString>> m_toolDoneResults;
    QList<ToolCall> m_pendingCalls;
    int m_toolBatchRequest = 0;
    bool m_batchAllDirect = true;
    QString m_batchDirectReply;
    bool m_toolBatchActive = false;
    int m_localToolGen = 0;
    int m_feishuBridgeGen = 0;
    QString m_pendingReasoning;
    QJsonArray m_pendingToolSteps;
    // T-1024（D-134）：跳时间内有序步骤 + 当前正在进行的思考计时（live 缓冲/起钟时刻/是否计时中）。
    QJsonArray m_pendingSteps;
    QString m_liveThink;
    qint64 m_thinkStartMs = 0;
    bool m_thinkTiming = false;
    int m_activeRequest = 0;
    bool m_busy = false;

    AppendMessageFn m_append;
    SaveFn m_save;
    BusyFn m_busyFn;
    ErrorFn m_errorFn;
    ToolsJsonFn m_toolsJson;
    ChatFn m_chat;
    StreamingClearFn m_streamClear;
    ToolExecutedFn m_toolExecuted;
};

} // namespace DeskMate

#endif // TOOLLOOPCONTROLLER_H