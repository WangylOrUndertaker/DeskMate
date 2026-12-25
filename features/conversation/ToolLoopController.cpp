#include "ToolLoopController.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"

#include <QJsonDocument>
#include <QSet>
#include <QDateTime>

namespace {
// T-1024（D-134）：单步用时（秒，一位小数）上限——计时异常/时钟跳变时封顶，避免界面出现荒唐数字。
int clipStepMs(qint64 ms)
{
    if (ms < 0)
        return 0;
    return static_cast<int>(qMin<qint64>(ms, 3600 * 1000));
}
} // namespace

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
    // T-1033（D-138）：签名计数与暂停原因无论是否处于暂停态都清（reset/继续=重新给一整轮预算）。
    m_sigCounts.clear();
    m_toolLimitReason.clear();
    if (!m_toolLimitReached)
        return;
    m_toolLimitReached = false;
    emit toolLimitChanged();
}

// T-1033（D-138）：命中防死循环熔断（轮数上限 rounds / 同签名反复调用 repeat）。
void ToolLoopController::reachToolLimit(const QString &reason)
{
    setBusy(false);
    m_toolLimitReason = reason;
    if (!m_toolLimitReached) {
        m_toolLimitReached = true;
        emit toolLimitChanged();
    }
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
    // T-1024（D-134）：步骤时间线与 live 思考计时一并清掉（新一轮从零开始）。
    m_pendingSteps = QJsonArray();
    m_liveThink.clear();
    m_thinkStartMs = 0;
    m_thinkTiming = false;
}

// T-1024（D-134）：模型 reasoning 字段增量（老链路）——累积并开始计时。
void ToolLoopController::appendReasoning(const QString &text)
{
    m_pendingReasoning += text;
    m_liveThink += text;
    if (!m_thinkTiming) {
        m_thinkTiming = true;
        m_thinkStartMs = QDateTime::currentMSecsSinceEpoch();
    }
}

// T-1024（D-134）：<think> 标签里的一整段思考封口成一步并记用时（秒）。
void ToolLoopController::appendThinkStep(const QString &text, int ms, bool mergeReasoning)
{
    const QString t = text.trimmed();
    if (!t.isEmpty()) {
        int useMs = ms;
        if (useMs < 0) {
            useMs = m_thinkTiming
                ? clipStepMs(QDateTime::currentMSecsSinceEpoch() - m_thinkStartMs) : 0;
        }
        QJsonObject o;
        o.insert(QStringLiteral("kind"), QStringLiteral("think"));
        o.insert(QStringLiteral("text"), t);
        o.insert(QStringLiteral("ms"), clipStepMs(useMs));
        m_pendingSteps.append(o);
        // mergeReasoning=true 时并入兼容字段 pendingReasoning（中途工具轮次的思考）；
        // 最后一轮传 false，由 finalizeAssistantOutput(fullText, pendingReasoning) 合并，避免重复拼接。
        if (mergeReasoning)
            m_pendingReasoning = m_pendingReasoning.isEmpty()
                ? t : m_pendingReasoning + QLatin1Char('\n') + t;
        // 步骤列表变化 → 流式区刷新（streamingSteps 绑定 streamingChanged）。
        emit streamingChanged();
    }
    m_liveThink.clear();
    m_thinkStartMs = 0;
    m_thinkTiming = false;
}

void ToolLoopController::sealLiveThink(bool mergeReasoning)
{
    // reasoning 字段链路的增量在 appendReasoning 里已同步进 pendingReasoning，
    // 封口成步骤时不能再 merge 一次（否则兼容字段重复拼接）；mergeReasoning 仅对
    // <think> 标签链路（sealStreamingThink 的 think 分支）有意义。
    Q_UNUSED(mergeReasoning);
    if (!m_liveThink.trimmed().isEmpty())
        appendThinkStep(m_liveThink, -1, false);
    else {
        m_liveThink.clear();
        m_thinkStartMs = 0;
        m_thinkTiming = false;
    }
}

void ToolLoopController::beginThinkIfIdle()
{
    if (m_thinkTiming)
        return;
    m_thinkTiming = true;
    m_thinkStartMs = QDateTime::currentMSecsSinceEpoch();
}

void ToolLoopController::sealStreamingThink(const QString &streamingText, bool mergeReasoning)
{
    const ThinkSplit ts = splitThinkOut(streamingText);
    if (ts.hasThink && !ts.thinking.trimmed().isEmpty())
        appendThinkStep(ts.thinking.trimmed(), -1, mergeReasoning);
    else
        sealLiveThink(mergeReasoning);
}

void ToolLoopController::appendToolStep(const QJsonObject &step, int ms)
{
    m_pendingToolSteps.append(step);
    QJsonObject tl = step;
    tl.insert(QStringLiteral("kind"), QStringLiteral("tool"));
    tl.insert(QStringLiteral("ms"), clipStepMs(ms));
    m_pendingSteps.append(tl);
    emit streamingChanged();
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
        reachToolLimit(QStringLiteral("rounds"));
        return;
    }
    // T-1033（D-138）：同一工具同参数反复调用（模型陷入死循环）→ 第 kMaxSameCallRepeats 次熔断，
    // 不执行该批、不追加 context、不加轮数；用户点「继续」后计数清零重新给预算。
    for (const ToolCall &tc : calls) {
        const QString sig = toolCallSignature(tc.name, tc.arguments);
        const int hit = m_sigCounts.value(sig) + 1;
        m_sigCounts.insert(sig, hit);
        if (hit >= kMaxSameCallRepeats) {
            reachToolLimit(QStringLiteral("repeat"));
            return;
        }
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
    const qint64 toolStartMs = QDateTime::currentMSecsSinceEpoch();
    m_bus->invokeToolAsync(tc.name, args,
        [this, tc, batchReq, args, toolStartMs](const QJsonObject &result) {
            if (!m_toolBatchActive || batchReq != m_toolBatchRequest)
                return;
            ChatMessage toolMsg;
            toolMsg.role = QStringLiteral("tool");
            toolMsg.toolCallId = tc.id;
            const bool ok = result.value(QStringLiteral("ok")).toBool();
            // T-1024（D-134）：工具步用时（从发起到回调，毫秒）。
            const int toolMs = clipStepMs(QDateTime::currentMSecsSinceEpoch() - toolStartMs);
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
                // T-1024（D-134）：同一步进入有序时间线（带 kind 与用时，顺序 = 思考→工具→思考…）。
                appendToolStep(step, toolMs);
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
                     QStringList(), QStringLiteral("plain"), m_pendingReasoning, m_pendingToolSteps,
                     m_pendingSteps);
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
                     QStringList(), QStringLiteral("plain"), m_pendingReasoning, m_pendingToolSteps,
                     m_pendingSteps);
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
    m_toolLimitReason = reached ? QStringLiteral("rounds") : QString();
    if (m_toolLimitReached == reached)
        return;
    m_toolLimitReached = reached;
    emit toolLimitChanged();
}

} // namespace DeskMate