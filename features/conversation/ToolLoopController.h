#ifndef TOOLLOOPCONTROLLER_H
#define TOOLLOOPCONTROLLER_H

#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <functional>

#include "integration/ILlmClient.h"
#include "core/CapabilityBus.h"

namespace DeskMate {

class ToolLoopController : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxToolRounds = 20;

    using AppendMessageFn = std::function<void(const QString &role, const QString &content,
                                               const QStringList &images, const QString &format,
                                               const QString &reasoning, const QJsonArray &tools)>;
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
    void injectToolLimitForTest(bool reached);
    QString collectToolPartial() const;

    void appendReasoning(const QString &text) { m_pendingReasoning += text; }
    void appendToolStep(const QJsonObject &step) { m_pendingToolSteps.append(step); }
    QString pendingReasoning() const { return m_pendingReasoning; }
    QJsonArray pendingToolSteps() const { return m_pendingToolSteps; }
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
    void setBusy(bool b);
    void setError(const QString &e);

    CapabilityBus *m_bus = nullptr;
    QList<ChatMessage> m_toolContext;
    int m_toolRound = 0;
    bool m_toolLimitReached = false;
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