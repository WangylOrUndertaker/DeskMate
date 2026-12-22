#ifndef SESSIONSTORE_H
#define SESSIONSTORE_H

#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantList>
#include <QVariantMap>
#include <QList>
#include <QString>
#include <functional>

namespace DeskMate {

class SessionStore : public QObject
{
    Q_OBJECT
public:
    struct SessionMeta {
        QString id;
        QString title;
        QString createdAt;
        QString updatedAt;
        int count = 0;
    };

    using HistoryProvider = std::function<const QJsonArray &()>;
    using HistorySink = std::function<void(const QJsonArray &)>;

    explicit SessionStore(QObject *parent = nullptr);

    void setHistoryProvider(HistoryProvider p) { m_historyProvider = std::move(p); }
    void setHistorySink(HistorySink s) { m_historySink = std::move(s); }

    void load();
    void save();

    QVariantList sessionList() const;
    QString activeSessionId() const { return m_activeSessionId; }
    QString activeSessionTitle() const;
    int sessionCount() const { return m_sessions.size(); }

    QString newSession();
    bool switchSession(const QString &id);
    bool renameSession(const QString &id, const QString &title);
    bool deleteSession(const QString &id);
    QVariantList searchSessions(const QString &keyword) const;
    QVariantMap sessionState(int loadedCount, int loadedStart, int rowCount, int rowsInModel) const;

    void markDirty() { m_sessionDirty = true; }
    bool takeDirty();

    static QString sessionFilePath(const QString &id);
    static bool isSafeSessionId(const QString &id);
    static QString storagePath();

signals:
    void sessionsChanged();
    void activeSessionChanged();
    void historyReloaded(const QJsonArray &messages);

private:
    const QJsonArray &history() const;
    void setHistory(const QJsonArray &h);
    QString newSessionId() const;
    QString newSessionTitle() const;
    int metaIndex(const QString &id) const;
    QList<int> sortedMetaIndices() const;
    QJsonArray readSessionMessages(const QString &id) const;
    void saveSessionFile(const SessionMeta &meta, const QJsonArray &messages) const;
    void writeConfigFile();
    void saveIndex();
    void createDefaultSession();
    void migrateLegacyConversation(const QJsonObject &oldRoot);

    QList<SessionMeta> m_sessions;
    QString m_activeSessionId;
    bool m_sessionDirty = false;
    QJsonArray m_emptyHistory;
    HistoryProvider m_historyProvider;
    HistorySink m_historySink;

    static constexpr int kMaxMessages = 500;
};

} // namespace DeskMate

#endif // SESSIONSTORE_H