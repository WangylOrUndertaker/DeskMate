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
#include <QDateTime>

namespace DeskMate {

namespace {
QString formatCheckText(const QString &okAt, const QString &failReason)
{
    if (!failReason.isEmpty()) {
        if (!okAt.isEmpty())
            return Text::Conv::kLastFailWithOk.arg(failReason, prettyTime(okAt));
        return Text::Conv::kLastFail.arg(failReason);
    }
    if (!okAt.isEmpty())
        return Text::Conv::kLastOk.arg(prettyTime(okAt));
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
}

void ConnProbe::save()
{
    QJsonObject o;
    o.insert(QStringLiteral("lastModelOkAt"), m_lastModelOkAt);
    o.insert(QStringLiteral("lastModelFailReason"), m_lastModelFailReason);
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
        return formatCheckText(m_draftOkAt, m_draftFailReason);
    return formatCheckText(m_lastModelOkAt, m_lastModelFailReason);
}

void ConnProbe::failIncomplete(bool draft)
{
    const QString reason = QStringLiteral(
        "接口配置不完整：请在设置里填写接口地址、模型名与密钥");
    if (draft) {
        m_draftMode = true;
        m_draftOkAt.clear();
        m_draftFailReason = reason;
        emit connCheckChanged();
        return;
    }
    m_lastModelFailReason = reason;
    emit connCheckChanged();
    save();
}

int ConnProbe::sendProbe(const std::function<int(const QList<ChatMessage> &)> &send)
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
    m_connCheckRequestId = send(probe);
    if (m_connCheckRequestId == 0) {
        m_connChecking = false;
        if (m_probeIsDraft) {
            finishDraft(QString(), Text::Conv::kProbeNotSent);
        } else {
            m_lastModelFailReason = Text::Conv::kProbeNotSent;
            emit connCheckChanged();
            save();
        }
    }
    return m_connCheckRequestId;
}

void ConnProbe::check()
{
    if (m_connChecking)
        return;
    m_draftMode = false;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = LlmConfig();
    if (!m_configured || !m_configured()) {
        failIncomplete(false);
        return;
    }
    m_probeIsDraft = false;
    m_discardDraft = false;
    sendProbe([this](const QList<ChatMessage> &probe) {
        return m_chat ? m_chat(probe) : 0;
    });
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
    if (!config.isComplete()) {
        failIncomplete(true);
        return;
    }
    m_probeIsDraft = true;
    sendProbe([this, config](const QList<ChatMessage> &probe) {
        return m_chatWithConfig ? m_chatWithConfig(config, probe) : 0;
    });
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
    m_draftMode = false;
    m_draftOkAt.clear();
    m_draftFailReason.clear();
    m_draftConfig = LlmConfig();
    if (!matches) {
        emit connCheckChanged();
        return;
    }
    if (wasOk) {
        m_lastModelOkAt = draftOkAt;
        m_lastModelFailReason = draftFail;
    } else {
        m_lastModelFailReason = draftFail;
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
        emit connCheckChanged();
        return;
    }
    if (m_savedConfig && sameConfig(m_draftConfig, m_savedConfig())) {
        if (!okAt.isEmpty()) {
            m_lastModelOkAt = okAt;
            m_lastModelFailReason = failReason;
        } else {
            m_lastModelFailReason = failReason;
        }
        m_draftMode = false;
        m_draftOkAt.clear();
        m_draftFailReason.clear();
        m_draftConfig = LlmConfig();
        save();
        emit connCheckChanged();
        return;
    }
    if (!okAt.isEmpty()) {
        m_draftOkAt = okAt;
        m_draftFailReason.clear();
    } else {
        m_draftFailReason = failReason;
    }
    emit connCheckChanged();
}

void ConnProbe::restoreOnStartup()
{
    if (!m_configured || !m_configured())
        return;
    check();
}

void ConnProbe::onFinished(int requestId, const QString &fullText)
{
    if (requestId != m_connCheckRequestId)
        return;
    m_connCheckRequestId = 0;
    m_connChecking = false;
    if (m_probeIsDraft) {
        if (fullText.trimmed().isEmpty())
            finishDraft(QString(), Text::Conv::kConnEmptyReply);
        else
            finishDraft(QDateTime::currentDateTime().toString(Qt::ISODate), QString());
        return;
    }
    if (fullText.trimmed().isEmpty()) {
        m_lastModelFailReason = Text::Conv::kConnEmptyReply;
    } else {
        m_lastModelOkAt = QDateTime::currentDateTime().toString(Qt::ISODate);
        m_lastModelFailReason.clear();
    }
    save();
    emit connCheckChanged();
}

void ConnProbe::onFailed(int requestId, const QString &message)
{
    if (requestId != m_connCheckRequestId)
        return;
    m_connCheckRequestId = 0;
    m_connChecking = false;
    if (m_probeIsDraft) {
        finishDraft(QString(), message);
        return;
    }
    m_lastModelFailReason = message;
    save();
    emit connCheckChanged();
}

} // namespace DeskMate
