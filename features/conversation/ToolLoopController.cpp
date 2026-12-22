#include "ToolLoopController.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"

#include <QJsonDocument>
#include <QSet>

namespace DeskMate {

ToolLoopController::ToolLoopController(CapabilityBus *bus, QObject *parent)
    : QObject(parent), m_bus(bus)
{
}

void ToolLoopController::setBusy(bool b)
{
    m_busy = b;
    if (m_busyFn)
        m_busyFn(b);
    emit busyChanged();
}

void ToolLoopController::setError(const QString &e)
{
    if (m_errorFn)
        m_errorFn(e);
    emit errorChanged();
}

void ToolLoopController::clearToolLimit()
{
    if (!m_toolLimitReached)
        return;
    m_toolLimitReached = false;
    emit toolLimitChanged();
}

void ToolLoopController::reset()
{
    m_toolContext.clear();
    m_toolRound = 0;
    m_toolDoneResults.clear();
    clearToolLimit();
}

void ToolLoopController::clearTurnMeta()
{
    m_pendingReasoning.clear();
    m_pendingToolSteps = QJsonArray();
}

void ToolLoopController::cancel()
{
    m_toolBatchActive = false;
    m_pendingCalls.clear();
    m_toolBatchRequest = 0;
    ++m_localToolGen;
    ++m_feishuBridgeGen;
    reset();
}

void ToolLoopController::onToolCalls(int requestId, const QList<ToolCall> &calls, int activeRequest)
{
    if (requestId != activeRequest || !m_bus)
        return;
    emit activeRequestChanged(0);
    if (m_streamClear)
        m_streamClear();
    emit streamingChanged();

    if (m_toolRound >= kMaxToolRounds) {
        setBusy(false);
        if (!m_toolLimitReached) {
            m_toolLimitReached = true;
            emit toolLimitChanged();
        }
        return;
    }
    ++m_toolRound;

    ChatMessage asst;
    asst.role = QStringLiteral("assistant");
    asst.toolCalls = calls;
    m_toolContext.append(asst);
    startToolBatch(requestId, calls);
}

void ToolLoopController::startToolBatch(int requestId, const QList<ToolCall> &calls)
{
    m_pendingCalls = calls;
    m_toolBatchRequest = requestId;
    m_batchAllDirect = true;
    m_batchDirectReply.clear();
    m_toolBatchActive = true;
    runNextTool();
}

void ToolLoopController::runNextTool()
{
    if (!m_toolBatchActive)
        return;
    if (m_pendingCalls.isEmpty()) {
        finishToolBatch();
        return;
    }
    const ToolCall tc = m_pendingCalls.takeFirst();
    const QJsonObject args = QJsonDocument::fromJson(tc.arguments.toUtf8()).object();
    const int batchReq = m_toolBatchRequest;
    m_bus->invokeToolAsync(tc.name, args,
        [this, tc, batchReq, args](const QJsonObject &result) {
            if (!m_toolBatchActive || batchReq != m_toolBatchRequest)
                return;
            ChatMessage toolMsg;
            toolMsg.role = QStringLiteral("tool");
            toolMsg.toolCallId = tc.id;
            const bool ok = result.value(QStringLiteral("ok")).toBool();
            toolMsg.content = ok
                ? result.value(QStringLiteral("result")).toString()
                : Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString());
            if (ok) {
                const QString doneText = result.value(QStringLiteral("result")).toString();
                if (!doneText.isEmpty())
                    m_toolDoneResults.append(qMakePair(tc.id, doneText));
                if (m_toolExecuted)
                    m_toolExecuted(tc.name, args);
            }
            m_toolContext.append(toolMsg);
            {
                QJsonObject step;
                step.insert(QStringLiteral("name"), tc.name);
                step.insert(QStringLiteral("args"), clipSummary(tc.arguments, 200));
                step.insert(QStringLiteral("result"), clipSummary(toolMsg.content, 300));
                step.insert(QStringLiteral("ok"), ok);
                m_pendingToolSteps.append(step);
            }
            const CapabilityBus::ToolSpec *spec = m_bus->findTool(tc.name);
            if (spec && spec->directResult) {
                m_batchDirectReply += ok
                    ? result.value(QStringLiteral("result")).toString()
                    : Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString());
                m_batchDirectReply += QLatin1Char('\n');
            } else {
                m_batchAllDirect = false;
            }
            runNextTool();
        });
}

void ToolLoopController::finishToolBatch()
{
    m_toolBatchActive = false;
    if (m_batchAllDirect && !m_batchDirectReply.isEmpty()) {
        if (m_append)
            m_append(QStringLiteral("assistant"), m_batchDirectReply.trimmed(),
                     QStringList(), QStringLiteral("plain"), m_pendingReasoning, m_pendingToolSteps);
        clearTurnMeta();
        reset();
        setBusy(false);
        if (m_save)
            m_save();
        emit messagesChanged();
        return;
    }
    setError(QString());
    const int id = m_chat ? m_chat(m_toolContext, m_toolsJson ? m_toolsJson() : QJsonArray()) : 0;
    emit activeRequestChanged(id);
    if (id == 0) {
        setBusy(false);
        reset();
        setError(Text::Conv::kToolRelayFail);
    }
}

bool ToolLoopController::continueToolLoop()
{
    if (!m_toolLimitReached || m_busy)
        return false;
    m_toolRound = 0;
    clearToolLimit();
    setBusy(true);
    const int id = m_chat ? m_chat(m_toolContext, m_toolsJson ? m_toolsJson() : QJsonArray()) : 0;
    emit activeRequestChanged(id);
    if (id == 0) {
        setBusy(false);
        reset();
        setError(Text::Conv::kToolRelayFail);
        return false;
    }
    return true;
}

void ToolLoopController::stopToolLoop()
{
    if (!m_toolLimitReached)
        return;
    const QString partial = collectToolPartial();
    if (!partial.isEmpty()) {
        if (m_append)
            m_append(QStringLiteral("assistant"), partial.trimmed(),
                     QStringList(), QStringLiteral("plain"), m_pendingReasoning, m_pendingToolSteps);
        if (m_save)
            m_save();
    }
    clearTurnMeta();
    reset();
    if (m_streamClear)
        m_streamClear();
    emit streamingChanged();
    setBusy(false);
    if (!partial.isEmpty())
        emit messagesChanged();
}

QString ToolLoopController::collectToolPartial() const
{
    QString partial;
    QSet<QString> seen;
    for (const QPair<QString, QString> &p : m_toolDoneResults) {
        if (seen.contains(p.first))
            continue;
        seen.insert(p.first);
        if (!p.second.isEmpty())
            partial += p.second + QLatin1Char('\n');
    }
    if (!partial.isEmpty())
        return partial;
    for (const ChatMessage &m : m_toolContext) {
        if (m.role == QLatin1String("tool") && !m.toolCallId.isEmpty()
            && !seen.contains(m.toolCallId)) {
            seen.insert(m.toolCallId);
            const QJsonObject r = QJsonDocument::fromJson(m.content.toUtf8()).object();
            if (r.value(QStringLiteral("ok")).toBool()) {
                const QString t = r.value(QStringLiteral("result")).toString();
                if (!t.isEmpty())
                    partial += t + QLatin1Char('\n');
            }
        }
    }
    return partial;
}

void ToolLoopController::injectToolLimitForTest(bool reached)
{
    if (m_toolLimitReached == reached)
        return;
    m_toolLimitReached = reached;
    emit toolLimitChanged();
}

} // namespace DeskMate