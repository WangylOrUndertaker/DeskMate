// T-1033（D-138）：对话防死循环护栏——流式复读熔断 + 伪工具调用识别与纠偏。
// 为什么独立成单元（不写在 ConversationExtension.cpp 里）：
//   ① S10 门禁要求 features/conversation 单文件 ≤1000 行，ConversationExtension.cpp 已贴上限；
//   ② 护栏逻辑（流式增量检测 + 收尾判定）自成一类，单独成文件便于审阅与回归定位。
// 声明仍在 ConversationExtension.h（不新增 .h，保持头文件规模稳定）。
#include "ConversationExtension.h"
#include "integration/ConversationFormat.h"
#include "integration/LlmErrorText.h"   // T-1039（D-143）：错误分型与建议
#include "interfaces/TextCatalog.h"

#include <QRegularExpression>
#include <QTimer>

namespace DeskMate {

// T-1039（D-143）：清空错误与建议（正常完成 / 切会话 / 新一轮发送前）。
void ConversationExtension::clearError()
{
    if (m_lastError.isEmpty() && m_lastErrorAdvice.isEmpty())
        return;
    m_lastError.clear();
    m_lastErrorAdvice.clear();
    emit errorChanged();
}

// T-1039（D-143）：结构化分类信号（failed 之前同步发出）——先记下，onFailed 时消费一次。
void ConversationExtension::onErrorClassified(int requestId, int kind, const QString &advice)
{
    if (requestId <= 0)
        return;
    m_clsRequest = requestId;
    m_clsKind = kind;
    m_clsAdvice = advice;
}

// T-1039（D-143）：失败落地——优先结构化分类（真实客户端）；测试替身只发 failed 文本时按
// 文本回退分类（llmClassifyMessage，兼容 E75 注入的限流文案）。限流冷却按类别启动，
// 不再依赖「频率限制」字面量匹配。
void ConversationExtension::applyFailure(int requestId, const QString &message)
{
    LlmErrorInfo info;
    const bool structured = (m_clsRequest == requestId && m_clsKind != 0);
    if (structured) {
        info.kind = static_cast<LlmErrorKind>(m_clsKind);
        info.advice = m_clsAdvice;
    } else {
        info = llmClassifyMessage(message);
        if (info.kind == LlmErrorKind::Unknown) {
            const LlmErrorInfo fb = llmClassifyError(message, 0);
            if (fb.kind != LlmErrorKind::Unknown)
                info = fb;
        }
    }
    m_clsRequest = 0;
    m_clsKind = 0;
    m_clsAdvice.clear();
    setError(message, info.advice);
    if (info.kind == LlmErrorKind::RateLimited) {
        int waitSec = info.retryAfterSec > 0 ? info.retryAfterSec : 60;
        if (info.retryAfterSec <= 0) {
            static const QRegularExpression waitRe(QStringLiteral("请等\\s*(\\d+)\\s*秒"));
            const auto m = waitRe.match(message);
            if (m.hasMatch())
                waitSec = m.captured(1).toInt();
        }
        m_rateLimitUntil = QDateTime::currentDateTime().addSecs(waitSec);
    }
}

// 当前声明的真实工具名（伪工具调用识别只认这些名字，防误报）。
QStringList ConversationExtension::currentToolNames() const
{
    QStringList names;
    if (!m_bus)
        return names;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools())
        names << t.name;
    return names;
}

// T-1034（D-139）：给对话页发一条新请求前，先复位可能正在跑的连接探针。
// 底层客户端同一时刻只允许一个请求（sendChat 开头 cancel 旧请求，cancel 不触发
// finished/failed），探针若正在跑会被直接掐断——不清状态就会永远 connChecking=true、
// 请求号停在旧值，后续所有 failed(0) 类假事件都因不匹配探针号而漏进对话层。
void ConversationExtension::abortActiveProbe()
{
    if (m_probe)
        m_probe->abortCheck();
}

// 重置护栏状态（新一轮对话 / 测试替身切换）：伪调用重试标记与复读检测门槛。
void ConversationExtension::resetLoopGuard()
{
    m_pseudoRetry = false;
    m_nextRepeatCheckAt = 0;
}

void ConversationExtension::onDelta(int requestId, const QString &text)
{
    // T-1034（D-139）：requestId<=0 是无效/无主事件（例如超时残留计时器发出的 id=0 假失败），
    // 一律拒绝；探针号与 active 号默认都是 0，不先挡会让 0==0 误放行。
    if (requestId <= 0)
        return;
    if (requestId == m_probe->requestId())
        return;
    if (requestId != m_activeRequest)
        return;
    m_streamingText += text;
    // T-1024（D-134）：思考步计时从首个思考增量开始（<think> 标签或正文尚未出现即视为思考阶段）。
    m_toolLoop->beginThinkIfIdle();
    // T-1033（D-138）：流式复读熔断——节流扫描（每 256 字一次），命中即中止本次回复且不落盘。
    // 直接用 ConversationExtension 自己的状态中止（不走 cancel()：cancel 会把半截复读写进历史）。
    if (m_streamingText.size() >= m_nextRepeatCheckAt) {
        m_nextRepeatCheckAt = m_streamingText.size() + 256;
        if (detectRepeatTail(m_streamingText).repeated) {
            m_activeRequest = 0;
            if (m_llm)
                m_llm->cancel();   // 假客户端会同步发 failed → 因 requestId != 0 被 onFailed 忽略
            if (m_streamTimer)
                m_streamTimer->stop();
            m_streamingText.clear();
            m_pendingReplyImages.clear();
            m_toolLoop->cancel();
            clearTurnMeta();
            setBusy(false);
            setError(Text::Conv::kRepeatAborted);
            emit streamingChanged();
            return;
        }
    }
    if (m_streamTimer) {
        if (!m_streamTimer->isActive())
            m_streamTimer->start();
    } else {
        emit streamingChanged();
    }
}

void ConversationExtension::onFinished(int requestId, const QString &fullText)
{
    // T-1034（D-139）：无效/无主事件直接拒绝（探针号与 active 号默认 0，先挡 <=0）。
    if (requestId <= 0)
        return;
    if (requestId == m_probe->requestId()) {
        m_probe->onFinished(requestId, fullText);
        return;
    }
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    setBusy(false);
    if (fullText.trimmed().isEmpty()) {
        m_pendingReplyImages.clear();
        resetToolLoop();
        clearTurnMeta();
        setError(Text::Conv::kEmptyReply);
        emit streamingChanged();
        return;
    }
    // T-1033（D-138）：伪工具调用（模型把「（执行）list_dir (path: ...)」写进正文而不是发
    // 原生 tool_calls）——首次纠偏重试一次（不落盘、不重复保存用户消息）；再犯则终止并提示
    // 服务端开启函数调用。只重试一次，绝不无限重试。
    if (!m_suppressTools && looksLikePseudoToolCall(fullText, currentToolNames())) {
        m_pendingReplyImages.clear();
        if (m_streamTimer)
            m_streamTimer->stop();
        clearTurnMeta();
        resetToolLoop();
        if (!m_pseudoRetry) {
            m_pseudoRetry = true;
            QList<ChatMessage> retryCtx = m_lastContext;
            ChatMessage asst;
            asst.role = QStringLiteral("assistant");
            asst.content = fullText;
            retryCtx.append(asst);
            retryCtx = appendSystemContext(retryCtx, Text::Conv::kPseudoRetryHint);
            setError(QString());
            if (m_streamingText.isEmpty())
                emit streamingChanged();
            dispatchChat(retryCtx);
            return;
        }
        setError(Text::Conv::kPseudoToolCallUnsupported);
        emit streamingChanged();
        return;
    }
    m_pseudoRetry = false;
    // T-1022（D-132）：`<think>` 标签输出的服务（vLLM/Qwen3 未开 reasoning 解析）——思考进
    // reasoning 折叠卡片，content 只写正文；无标签时原样（思考字段链路老样子）。
    // T-1024（D-134）：最后一轮的思考封口为时间线最后一步（带用时），随 steps 落盘；
    // 无标签时把 reasoning 链路的 live 缓冲封口。
    m_toolLoop->sealStreamingThink(fullText, false);
    const ThinkFinal tf = finalizeAssistantOutput(fullText, m_toolLoop->pendingReasoning());
    appendMessageFull(QStringLiteral("assistant"), tf.content, m_pendingReplyImages,
                      QStringLiteral("markdown"), QString(), tf.reasoning,
                      m_toolLoop->pendingToolSteps(), QJsonArray(), m_toolLoop->pendingSteps());
    m_pendingReplyImages.clear();
    clearTurnMeta();
    if (m_streamTimer)
        m_streamTimer->stop();
    resetToolLoop();
    clearError();
    save();
    emit streamingChanged();
}

} // namespace DeskMate
