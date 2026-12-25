#include "ConnProbe.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"
#include "platform/DataPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>

namespace DeskMate {

namespace {
// T-1033（D-138）：toolSupported -1 未知 / 0 不支持 / 1 支持。
QString formatCheckText(const QString &okAt, const QString &failReason, int toolSupported)
{
    if (!failReason.isEmpty()) {
        if (!okAt.isEmpty())
            return Text::Conv::kLastFailWithOk.arg(failReason, prettyTime(okAt));
        return Text::Conv::kLastFail.arg(failReason);
    }
    if (!okAt.isEmpty()) {
        QString base = Text::Conv::kLastOk.arg(prettyTime(okAt));
        if (toolSupported == 1)
            base += Text::Conv::kToolCallOkSuffix;
        else if (toolSupported == 0)
            base += Text::Conv::kToolCallUnsupported;
        return base;
    }
    return Text::Conv::kNeverChecked;
}

bool sameConfig(const LlmConfig &a, const LlmConfig &b)
{
    return a.baseUrl.trimmed() == b.baseUrl.trimmed()
        && a.model.trimmed() == b.model.trimmed()
        && a.apiKey == b.apiKey;
}
} // namespace

ConnProbe::ConnProbe(QObject *parent)
    : QObject(parent)
{
}

QString ConnProbe::connStatePath()
{
    return DataPaths::connStateFile();
}

void ConnProbe::load()
{
    QFile f(connStatePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_lastModelOkAt = o.value(QStringLiteral("lastModelOkAt")).toString();
    m_lastModelFailReason = o.value(QStringLiteral("lastModelFailReason")).toString();
    // T-1033（D-138）：旧文件无此键 → -1（未知），不显示任何工具调用提示。
    m_lastToolCallsSupported = o.contains(QStringLiteral("toolCallsSupported"))
        ? (o.value(QStringLiteral("toolCallsSupported")).toBool() ? 1 : 0) : -1;
}

void ConnProbe::save()
{
    QJsonObject o;
    o.insert(QStringLiteral("lastModelOkAt"), m_lastModelOkAt);
    o.insert(QStringLiteral("lastModelFailReason"), m_lastModelFailReason);
    if (m_lastToolCallsSupported >= 0)
        o.insert(QStringLiteral("toolCallsSupported"), m_lastToolCallsSupported == 1);
    QDir().mkpath(QFileInfo(connStatePath()).absolutePath());
    QSaveFile out(connStatePath());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    out.commit();
}

QString ConnProbe::connCheckText() const
{
    if (m_connChecking)
        return Text::Conv::kChecking;
    if (m_draftMode)
        return formatCheckText(m_draftOkAt, m_draftFailReason, m_draftToolCallsSupported);
    return formatCheckText(m_lastModelOkAt, m_lastModelFailReason, m_lastToolCallsSupported);
}

void ConnProbe::failIncomplete(bool draft)
{
    const QString reason = QStringLiteral(
        "接口配置不完整：请在设置里填写接口地址、模型名与密钥");
    if (draft) {
        m_draftMode = true;
        m_draftOkAt.clear();
        m_draftFailReason = reason;
        m_draftToolCallsSupported = -1;
        emit connCheckChanged();
        return;
    }
    m_lastModelFailReason = reason;
    m_lastToolCallsSupported = -1;
    emit connCheckChanged();
    save();
}

int ConnProbe::sendStep(const QList<ChatMessage> &probe, const QJsonArray &tools)
{
    if (m_probeIsDraft)
        return m_chatWithConfig ? m_chatWithConfig(m_draftConfig, probe, tools) : 0;
    return m_chat ? m_chat(probe, tools) : 0;
}

void ConnProbe::startStep1()
{
    m_connChecking = true;
    emit connCheckChanged();
    QList<ChatMessage> probe;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = Text::Conv::kProbeSys;
    probe.append(sys);
    ChatMessage user;
    user.role = QStringLiteral("user");
    user.content = Text::Conv::kProbeUser;
    probe.append(user);
    m_probeStep = 1;
    m_probeOkAt.clear();
    m_connCheckRequestId = sendStep(probe, QJsonArray());
    if (m_connCheckRequestId == 0) {
        m_connChecking = false;
        m_probeStep = 0;
        if (m_probeIsDraft) {
            finishDraft(QString(), Text::Conv::kProbeNotSent);
        } else {
            m_lastModelFailReason = Text::Conv::kProbeNotSent;
            m_lastToolCallsSupported = -1;
            emit connCheckChanged();
            save();
        }
    }
}

void ConnProbe::startStep2()
{
    QList<ChatMessage> probe;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = Text::Conv::kProbeToolSys;
    probe.append(sys);
    ChatMessage user;
    user.role = QStringLiteral("user");
    user.content = Text::Conv::kProbeToolUser;
    probe.append(user);

    QJsonObject props;
    QJsonObject textProp;
    textProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    props.insert(QStringLiteral("text"), textProp);
    QJsonObject params;
    params.insert(QStringLiteral("type"), QStringLiteral("object"));
    params.insert(QStringLiteral("properties"), props);
    QJsonObject fn;
    fn.insert(QStringLiteral("name"), Text::Conv::kProbeToolName);
    fn.insert(QStringLiteral("description"),
              QStringLiteral("连通性检查用的探针工具，只回显参数 text。"));
    fn.insert(QStringLiteral("parameters"), params);
    QJsonObject tool;
    tool.insert(QStringLiteral("type"), QStringLiteral("function"));
    tool.insert(QStringLiteral("function"), fn);
    QJsonArray tools;
    tools.append(tool);

    m_probeStep = 2;
    m_connCheckRequestId = sendStep(probe, tools);
    if (m_connCheckRequestId == 0) {
        // 第二步发不出去：连通性已确认成功，工具支持未知（-1）
        finishStep2(-1);
    }
}

void ConnProbe::finishStep2(int toolSupported)
{
    m_connCheckRequestId = 0;
    m_connChecking = false;
    m_probeStep = 0;
    const QString okAt = m_probeOkAt;
    m_probeOkAt.clear();
    if (m_probeIsDraft) {
        m_draftToolCallsSupported = toolSupported;
        finishDraft(okAt, QString());
        return;
    }
    m_lastToolCallsSupported = toolSupported;
    m_lastModelOkAt = okAt;
    m_lastModelFailReason.clear();
    save();
    emit connCheckChanged();
}

void ConnProbe::check()
{
    if (m_connChecking)
        return;
    m_draftMode = false;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = LlmConfig();
    m_draftToolCallsSupported = -1;
    if (!m_configured || !m_configured()) {
        m_lastToolCallsSupported = -1;
        failIncomplete(false);
        return;
    }
    m_probeIsDraft = false;
    m_discardDraft = false;
    startStep1();
}

void ConnProbe::checkWithConfig(const LlmConfig &config)
{
    if (m_connChecking)
        return;
    m_discardDraft = false;
    m_draftMode = true;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = config;
    m_draftToolCallsSupported = -1;
    if (!config.isComplete()) {
        failIncomplete(true);
        return;
    }
    m_probeIsDraft = true;
    startStep1();
}

void ConnProbe::clearDraftResult()
{
    if (m_connChecking) {
        if (m_probeIsDraft)
            m_discardDraft = true;
        return;
    }
    if (!m_draftMode && m_draftOkAt.isEmpty() && m_draftFailReason.isEmpty())
        return;
    m_draftMode = false;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = LlmConfig();
    m_draftToolCallsSupported = -1;
    emit connCheckChanged();
}

void ConnProbe::syncDraftToSaved(const LlmConfig &config)
{
    if (!m_draftMode || m_connChecking)
        return;
    const bool matches = sameConfig(m_draftConfig, config);
    const bool wasOk = !m_draftOkAt.isEmpty();
    const QString draftOkAt = m_draftOkAt;
    const QString draftFail = m_draftFailReason;
    const int draftTool = m_draftToolCallsSupported;
    m_draftMode = false;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = LlmConfig();
    m_draftToolCallsSupported = -1;
    if (!matches) {
        emit connCheckChanged();
        return;
    }
    if (wasOk) {
        m_lastModelOkAt = draftOkAt;
        m_lastModelFailReason = draftFail;
        m_lastToolCallsSupported = draftTool;
    } else {
        m_lastModelFailReason = draftFail;
        m_lastToolCallsSupported = -1;
    }
    save();
    emit connCheckChanged();
}

void ConnProbe::finishDraft(const QString &okAt, const QString &failReason)
{
    m_probeIsDraft = false;
    if (m_discardDraft) {
        m_discardDraft = false;
        m_draftMode = false;
        m_draftOkAt.clear();
        m_draftFailReason.clear();
        m_draftConfig = LlmConfig();
        m_draftToolCallsSupported = -1;
        emit connCheckChanged();
        return;
    }
    if (m_savedConfig && sameConfig(m_draftConfig, m_savedConfig())) {
        if (!okAt.isEmpty()) {
            m_lastModelOkAt = okAt;
            m_lastModelFailReason = failReason;
            m_lastToolCallsSupported = m_draftToolCallsSupported;
        } else {
            m_lastModelFailReason = failReason;
            m_lastToolCallsSupported = -1;
        }
        m_draftMode = false;
        m_draftOkAt.clear();
        m_draftFailReason.clear();
        m_draftConfig = LlmConfig();
        m_draftToolCallsSupported = -1;
        save();
        emit connCheckChanged();
        return;
    }
    if (!okAt.isEmpty()) {
        m_draftOkAt = okAt;
        m_draftFailReason.clear();
    } else {
        m_draftFailReason = failReason;
        m_draftToolCallsSupported = -1;
    }
    emit connCheckChanged();
}

void ConnProbe::restoreOnStartup()
{
    if (!m_configured || !m_configured())
        return;
    check();
}

void ConnProbe::abortCheck()
{
    // T-1034（D-139）：没有在检查（或请求号已是 0）→ 无状态可复位。
    if (!m_connChecking && m_connCheckRequestId == 0 && m_probeStep == 0)
        return;
    m_connCheckRequestId = 0;
    m_connChecking = false;
    m_probeStep = 0;
    m_probeOkAt.clear();
    if (m_probeIsDraft) {
        m_probeIsDraft = false;
        m_discardDraft = false;
        // 草稿测到一半被打断：回到「未测」，不显示成功也不显示失败。
        m_draftMode = false;
        m_draftOkAt.clear();
        m_draftFailReason.clear();
        m_draftConfig = LlmConfig();
        m_draftToolCallsSupported = -1;
    }
    emit connCheckChanged();
}

void ConnProbe::onFinished(int requestId, const QString &fullText)
{
    // T-1034（D-139）：id<=0 是无效/无主事件（历史 bug 里探针默认号 0 与假失败 0==0 命中）。
    if (requestId <= 0 || requestId != m_connCheckRequestId)
        return;
    if (m_probeStep == 1) {
        if (fullText.trimmed().isEmpty()) {
            m_connCheckRequestId = 0;
            m_probeStep = 0;
            m_connChecking = false;
            if (m_probeIsDraft) {
                finishDraft(QString(), Text::Conv::kConnEmptyReply);
            } else {
                m_lastToolCallsSupported = -1;
                m_lastModelFailReason = Text::Conv::kConnEmptyReply;
                save();
                emit connCheckChanged();
            }
            return;
        }
        // 第一步连通成功 → 记下成功时间，立刻做第二步函数调用探针
        m_probeOkAt = QDateTime::currentDateTime().toString(Qt::ISODate);
        startStep2();
        return;
    }
    if (m_probeStep == 2) {
        // 第二步返回了文字而不是 tool_calls → 不支持原生函数调用（连通仍算成功）
        finishStep2(0);
    }
}

void ConnProbe::onToolCalls(int requestId, const QList<ToolCall> &calls)
{
    Q_UNUSED(calls)
    if (requestId <= 0 || requestId != m_connCheckRequestId)
        return;
    if (m_probeStep == 1) {
        // 意外在文本探针就回了工具调用：连通成功，继续第二步确认
        m_probeOkAt = QDateTime::currentDateTime().toString(Qt::ISODate);
        startStep2();
        return;
    }
    if (m_probeStep == 2)
        finishStep2(1);
}

void ConnProbe::onFailed(int requestId, const QString &message)
{
    if (requestId <= 0 || requestId != m_connCheckRequestId)
        return;
    if (m_probeStep == 2) {
        // 第二步失败（如服务端拒绝 tools 参数）：第一步已确认连通成功，工具支持未知(-1)
        finishStep2(-1);
        return;
    }
    m_connCheckRequestId = 0;
    m_connChecking = false;
    m_probeStep = 0;
    m_probeOkAt.clear();
    if (m_probeIsDraft) {
        finishDraft(QString(), message);
        return;
    }
    m_lastToolCallsSupported = -1;
    m_lastModelFailReason = message;
    save();
    emit connCheckChanged();
}

} // namespace DeskMate
