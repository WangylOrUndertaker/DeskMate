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
    if (!m_lastModelFailReason.isEmpty()) {
        if (!m_lastModelOkAt.isEmpty())
            return Text::Conv::kLastFailWithOk
                .arg(m_lastModelFailReason, prettyTime(m_lastModelOkAt));
        return Text::Conv::kLastFail.arg(m_lastModelFailReason);
    }
    if (!m_lastModelOkAt.isEmpty())
        return Text::Conv::kLastOk.arg(prettyTime(m_lastModelOkAt));
    return Text::Conv::kNeverChecked;
}

void ConnProbe::check()
{
    if (m_connChecking)
        return;
    if (!m_configured || !m_configured()) {
        m_lastModelFailReason = QStringLiteral(
            "接口配置不完整：请在设置里填写接口地址、模型名与密钥");
        emit connCheckChanged();
        save();
        return;
    }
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
    m_connCheckRequestId = m_chat ? m_chat(probe) : 0;
    if (m_connCheckRequestId == 0) {
        m_connChecking = false;
        m_lastModelFailReason = Text::Conv::kProbeNotSent;
        emit connCheckChanged();
        save();
    }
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
    m_lastModelFailReason = message;
    save();
    emit connCheckChanged();
}

} // namespace DeskMate