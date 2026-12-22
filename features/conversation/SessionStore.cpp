#include "SessionStore.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextBridge.h"
#include "platform/DataPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QUuid>
#include <QDateTime>
#include <algorithm>

namespace DeskMate {

SessionStore::SessionStore(QObject *parent)
    : QObject(parent)
{
}

const QJsonArray &SessionStore::history() const
{
    if (m_historyProvider)
        return m_historyProvider();
    return m_emptyHistory;
}

void SessionStore::setHistory(const QJsonArray &h)
{
    if (m_historySink)
        m_historySink(h);
}

QString SessionStore::storagePath()
{
    return DataPaths::conversationFile();
}

QString SessionStore::sessionFilePath(const QString &id)
{
    return DataPaths::conversationSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json");
}

bool SessionStore::isSafeSessionId(const QString &id)
{
    if (id.isEmpty() || id.size() > 64)
        return false;
    for (const QChar c : id) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')
            || (u >= '0' && u <= '9') || u == '-' || u == '_';
        if (!ok)
            return false;
    }
    return true;
}

QString SessionStore::newSessionId() const
{
    for (int n = 0; n < 8; ++n) {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (isSafeSessionId(id) && metaIndex(id) < 0)
            return id;
    }
    return QStringLiteral("s") + QString::number(QDateTime::currentMSecsSinceEpoch());
}

int SessionStore::metaIndex(const QString &id) const
{
    for (int i = 0; i < m_sessions.size(); ++i)
        if (m_sessions.at(i).id == id)
            return i;
    return -1;
}

QList<int> SessionStore::sortedMetaIndices() const
{
    QList<int> order;
    order.reserve(m_sessions.size());
    for (int i = 0; i < m_sessions.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        const QString ta = m_sessions.at(a).updatedAt;
        const QString tb = m_sessions.at(b).updatedAt;
        if (ta != tb)
            return ta > tb;
        return a < b;
    });
    return order;
}

QString SessionStore::newSessionTitle() const
{
    const QString base = TextBridge::t("#000505");
    bool used = false;
    for (const SessionMeta &m : m_sessions)
        if (m.title == base) { used = true; break; }
    if (!used)
        return base;
    for (int n = 2; n < 10000; ++n) {
        const QString cand = TextBridge::t("#000506").arg(n);
        bool taken = false;
        for (const SessionMeta &m : m_sessions)
            if (m.title == cand) { taken = true; break; }
        if (!taken)
            return cand;
    }
    return base;
}

QJsonArray SessionStore::readSessionMessages(const QString &id) const
{
    if (!isSafeSessionId(id))
        return QJsonArray();
    QFile f(sessionFilePath(id));
    if (!f.open(QIODevice::ReadOnly))
        return QJsonArray();
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return QJsonArray();
    QJsonArray msgs = doc.object().value(QStringLiteral("messages")).toArray();
    while (msgs.size() > kMaxMessages)
        msgs.removeAt(0);
    return msgs;
}

void SessionStore::saveSessionFile(const SessionMeta &meta, const QJsonArray &messages) const
{
    if (!isSafeSessionId(meta.id))
        return;
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("id"), meta.id);
    root.insert(QStringLiteral("createdAt"), meta.createdAt);
    root.insert(QStringLiteral("updatedAt"), meta.updatedAt);
    root.insert(QStringLiteral("messages"), messages);
    QDir().mkpath(DataPaths::conversationSessionsDir());
    QSaveFile out(sessionFilePath(meta.id));
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    out.commit();
}

void SessionStore::writeConfigFile()
{
    QJsonObject root;
    root.insert(QStringLiteral("sessionStorage"), QStringLiteral("conversations"));
    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile out(storagePath());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.commit();
}

void SessionStore::saveIndex()
{
    QJsonArray arr;
    for (const SessionMeta &m : m_sessions) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), m.id);
        o.insert(QStringLiteral("title"), m.title);
        o.insert(QStringLiteral("createdAt"), m.createdAt);
        o.insert(QStringLiteral("updatedAt"), m.updatedAt);
        o.insert(QStringLiteral("count"), m.count);
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("activeSessionId"), m_activeSessionId);
    root.insert(QStringLiteral("sessions"), arr);
    QDir().mkpath(DataPaths::conversationsDir());
    QSaveFile out(DataPaths::conversationsIndexFile());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.commit();
}

void SessionStore::createDefaultSession()
{
    SessionMeta m;
    m.id = QStringLiteral("default");
    m.title = TextBridge::t("#000496");
    m.createdAt = m.updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    m.count = 0;
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, QJsonArray());
    saveIndex();
}

void SessionStore::migrateLegacyConversation(const QJsonObject &oldRoot)
{
    const QString legacyPath = storagePath();
    const QString bakPath = legacyPath + QStringLiteral(".bak");
    if (QFile::exists(legacyPath) && !QFile::exists(bakPath))
        QFile::copy(legacyPath, bakPath);
    QJsonArray msgs = oldRoot.value(QStringLiteral("messages")).toArray();
    while (msgs.size() > kMaxMessages)
        msgs.removeAt(0);
    SessionMeta m;
    m.id = QStringLiteral("default");
    m.title = TextBridge::t("#000496");
    QString firstIso, lastIso;
    for (const QJsonValue &v : msgs) {
        const QString t = v.toObject().value(QStringLiteral("time")).toString();
        if (!t.isEmpty()) {
            if (firstIso.isEmpty())
                firstIso = t;
            lastIso = t;
        }
    }
    m.createdAt = firstIso.isEmpty() ? QDateTime::currentDateTime().toString(Qt::ISODate) : firstIso;
    m.updatedAt = lastIso.isEmpty() ? m.createdAt : lastIso;
    m.count = msgs.size();
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, msgs);
    saveIndex();
}

void SessionStore::load()
{
    m_sessions.clear();
    m_activeSessionId.clear();
    m_sessionDirty = false;

    QJsonObject legacyRoot;
    bool hasLegacy = false;
    {
        QFile f(storagePath());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject()) {
                legacyRoot = doc.object();
                hasLegacy = true;
            }
        }
    }

    bool hasIndex = false;
    QJsonObject idx;
    {
        QFile f(DataPaths::conversationsIndexFile());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject()) {
                idx = doc.object();
                hasIndex = true;
            }
        }
    }
    if (hasIndex) {
        const QJsonArray arr = idx.value(QStringLiteral("sessions")).toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            const QString id = o.value(QStringLiteral("id")).toString();
            if (!isSafeSessionId(id) || metaIndex(id) >= 0)
                continue;
            SessionMeta m;
            m.id = id;
            m.title = o.value(QStringLiteral("title")).toString().trimmed();
            if (m.title.isEmpty())
                m.title = TextBridge::t("#000505");
            m.createdAt = o.value(QStringLiteral("createdAt")).toString();
            m.updatedAt = o.value(QStringLiteral("updatedAt")).toString();
            if (m.updatedAt.isEmpty())
                m.updatedAt = m.createdAt;
            m.count = o.value(QStringLiteral("count")).toInt();
            m_sessions.append(m);
        }
    }

    if (m_sessions.isEmpty()) {
        const bool legacyHasMessages = hasLegacy
            && (legacyRoot.contains(QStringLiteral("messages"))
                || legacyRoot.contains(QStringLiteral("baseUrl")));
        if (!hasIndex && legacyHasMessages)
            migrateLegacyConversation(legacyRoot);
        else
            createDefaultSession();
    }

    QString active = idx.value(QStringLiteral("activeSessionId")).toString();
    if (metaIndex(active) < 0) {
        const QList<int> order = sortedMetaIndices();
        active = order.isEmpty() ? QString() : m_sessions.at(order.first()).id;
    }
    m_activeSessionId = active;
    setHistory(readSessionMessages(m_activeSessionId));
    emit historyReloaded(history());
    emit sessionsChanged();
    emit activeSessionChanged();
}

bool SessionStore::takeDirty()
{
    const bool d = m_sessionDirty;
    m_sessionDirty = false;
    return d;
}

void SessionStore::save()
{
    writeConfigFile();
    if (m_activeSessionId.isEmpty())
        return;
    const int i = metaIndex(m_activeSessionId);
    if (i < 0)
        return;
    bool metaChanged = false;
    if (m_sessionDirty) {
        m_sessions[i].updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
        m_sessionDirty = false;
        metaChanged = true;
    }
    if (m_sessions[i].count != history().size()) {
        m_sessions[i].count = history().size();
        metaChanged = true;
    }
    saveSessionFile(m_sessions.at(i), history());
    saveIndex();
    if (metaChanged)
        emit sessionsChanged();
}

QVariantList SessionStore::sessionList() const
{
    QVariantList out;
    const QList<int> order = sortedMetaIndices();
    out.reserve(order.size());
    for (int i : order) {
        const SessionMeta &m = m_sessions.at(i);
        QVariantMap item;
        item.insert(QStringLiteral("id"), m.id);
        item.insert(QStringLiteral("title"), m.title);
        item.insert(QStringLiteral("createdAt"), m.createdAt);
        item.insert(QStringLiteral("updatedAt"), m.updatedAt);
        item.insert(QStringLiteral("updatedLabel"), prettyTime(m.updatedAt));
        item.insert(QStringLiteral("count"), m.id == m_activeSessionId ? history().size() : m.count);
        item.insert(QStringLiteral("active"), m.id == m_activeSessionId);
        out.append(item);
    }
    return out;
}

QString SessionStore::activeSessionTitle() const
{
    const int i = metaIndex(m_activeSessionId);
    return i >= 0 ? m_sessions.at(i).title : QString();
}

QString SessionStore::newSession()
{
    save();
    SessionMeta m;
    m.id = newSessionId();
    m.title = newSessionTitle();
    m.createdAt = m.updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    m.count = 0;
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, QJsonArray());
    saveIndex();
    setHistory(QJsonArray());
    emit historyReloaded(history());
    emit activeSessionChanged();
    emit sessionsChanged();
    return m.id;
}

bool SessionStore::switchSession(const QString &id)
{
    if (!isSafeSessionId(id) || metaIndex(id) < 0)
        return false;
    if (id == m_activeSessionId)
        return true;
    save();
    m_activeSessionId = id;
    setHistory(readSessionMessages(id));
    emit historyReloaded(history());
    emit activeSessionChanged();
    emit sessionsChanged();
    return true;
}

bool SessionStore::renameSession(const QString &id, const QString &title)
{
    const int i = metaIndex(id);
    if (i < 0)
        return false;
    const QString t = title.trimmed();
    if (t.isEmpty() || t.size() > 80)
        return false;
    if (m_sessions[i].title == t)
        return true;
    m_sessions[i].title = t;
    saveIndex();
    emit sessionsChanged();
    if (id == m_activeSessionId)
        emit activeSessionChanged();
    return true;
}

bool SessionStore::deleteSession(const QString &id)
{
    const int i = metaIndex(id);
    if (i < 0)
        return false;
    const bool wasActive = (id == m_activeSessionId);
    m_sessions.removeAt(i);
    QFile::remove(sessionFilePath(id));
    if (m_sessions.isEmpty()) {
        createDefaultSession();
        setHistory(QJsonArray());
        emit historyReloaded(history());
        emit activeSessionChanged();
        emit sessionsChanged();
        return true;
    }
    if (wasActive) {
        const QList<int> order = sortedMetaIndices();
        m_activeSessionId = m_sessions.at(order.first()).id;
        setHistory(readSessionMessages(m_activeSessionId));
        emit historyReloaded(history());
        emit activeSessionChanged();
    }
    saveIndex();
    emit sessionsChanged();
    return true;
}

QVariantList SessionStore::searchSessions(const QString &keyword) const
{
    const QString kw = keyword.trimmed();
    QVariantList out;
    if (kw.isEmpty())
        return out;
    const QList<int> order = sortedMetaIndices();
    for (int idx : order) {
        const SessionMeta &m = m_sessions.at(idx);
        const bool titleMatch = m.title.contains(kw, Qt::CaseInsensitive);
        QString snippet;
        int matchCount = 0;
        int firstIndex = -1;
        QJsonArray msgs;
        const QJsonArray *scan = nullptr;
        if (m.id == m_activeSessionId) {
            scan = &history();
        } else {
            msgs = readSessionMessages(m.id);
            scan = &msgs;
        }
        for (int i = 0; i < scan->size(); ++i) {
            const QString content =
                scan->at(i).toObject().value(QStringLiteral("content")).toString();
            if (content.contains(kw, Qt::CaseInsensitive)) {
                if (firstIndex < 0) {
                    firstIndex = i;
                    snippet = searchSnippet(content, kw);
                }
                ++matchCount;
            }
        }
        if (!titleMatch && matchCount == 0)
            continue;
        QVariantMap item;
        item.insert(QStringLiteral("id"), m.id);
        item.insert(QStringLiteral("title"), m.title);
        item.insert(QStringLiteral("titleMatch"), titleMatch);
        item.insert(QStringLiteral("matchCount"), matchCount);
        item.insert(QStringLiteral("firstIndex"), firstIndex);
        item.insert(QStringLiteral("snippet"), snippet);
        item.insert(QStringLiteral("count"),
                    m.id == m_activeSessionId ? history().size() : m.count);
        item.insert(QStringLiteral("updatedAt"), m.updatedAt);
        item.insert(QStringLiteral("updatedLabel"), prettyTime(m.updatedAt));
        out.append(item);
    }
    return out;
}

QVariantMap SessionStore::sessionState(int loadedCount, int loadedStart, int rowCount, int rowsInModel) const
{
    QVariantMap out;
    out.insert(QStringLiteral("activeId"), m_activeSessionId);
    out.insert(QStringLiteral("activeTitle"), activeSessionTitle());
    out.insert(QStringLiteral("sessionCount"), m_sessions.size());
    out.insert(QStringLiteral("activeMessageCount"), history().size());
    out.insert(QStringLiteral("activeLoadedCount"), loadedCount);
    out.insert(QStringLiteral("activeLoadedStart"), loadedStart);
    out.insert(QStringLiteral("activeRowCount"), rowCount);
    out.insert(QStringLiteral("activeRowsInModel"), rowsInModel);
    out.insert(QStringLiteral("sessions"), sessionList());
    return out;
}

} // namespace DeskMate