#ifndef MESSAGEFACADE_H
#define MESSAGEFACADE_H

#include <QObject>
#include <QJsonArray>
#include <QVariantList>
#include <QVariantMap>
#include <QHash>
#include <QString>
#include <functional>

#include "features/conversation/ConversationMessageModel.h"

namespace DeskMate {

class MessageFacade : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxMessages = 500;
    static constexpr int kInitialWindow = 30;
    static constexpr int kPageSize = 25;

    using HistoryProvider = std::function<const QJsonArray &()>;

    explicit MessageFacade(QObject *parent = nullptr);

    void setHistoryProvider(HistoryProvider p) { m_historyProvider = std::move(p); }

    ConversationMessageModel *model() const { return m_model; }
    QVariantList messages() const;
    QVariantList visibleMessages() const;
    int loadedStart() const;
    int loadedCount() const;
    int totalCount() const;
    bool hasMoreOlder() const;

    void rebuildAllRows();
    void resetModelToWindow();
    void resetWindow() { m_loadedCount = kInitialWindow; }
    void appendRow(const QJsonObject &o);
    void clearAll();
    int loadOlder(int count);
    int revealMessage(int index);

    QVariantMap makeRow(const QJsonObject &o, QDate *prevDate) const;
    QVariantList buildMessageList(int from, int to) const;
    QVariantMap searchMessages(const QString &keyword, const QString &fromDate,
                               const QString &toDate) const;

    QString renderMessageHtml(const QString &content, const QString &format,
                              const QVariantMap &theme) const;
    QString renderStreamingHtml(const QString &text, const QVariantMap &theme) const;
    QString renderMessageBody(const QString &raw) const;
    void clearHtmlCache();

    static QString normalizeFormat(const QString &role, const QString &format);

signals:
    void messagesChanged();
    void visibleMessagesChanged();
    void pageChanged();

private:
    const QJsonArray &history() const;
    const QJsonArray m_empty;
    HistoryProvider m_historyProvider;
    QVariantList m_allRows;
    ConversationMessageModel *m_model = nullptr;
    int m_loadedCount = kInitialWindow;
    mutable QHash<QString, QString> m_htmlCache;
};

} // namespace DeskMate

#endif // MESSAGEFACADE_H