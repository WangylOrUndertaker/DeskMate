#ifndef CONNPROBE_H
#define CONNPROBE_H

#include <QObject>
#include <QString>
#include <functional>

#include "integration/ILlmClient.h"

namespace DeskMate {

class ConnProbe : public QObject
{
    Q_OBJECT
public:
    using ConfiguredFn = std::function<bool()>;
    using ChatFn = std::function<int(const QList<ChatMessage> &)>;

    explicit ConnProbe(QObject *parent = nullptr);

    void setConfigured(ConfiguredFn f) { m_configured = std::move(f); }
    void setChat(ChatFn f) { m_chat = std::move(f); }

    void load();
    void check();
    void restoreOnStartup();
    void onFinished(int requestId, const QString &fullText);
    void onFailed(int requestId, const QString &message);

    QString lastModelOkAt() const { return m_lastModelOkAt; }
    QString lastModelFailReason() const { return m_lastModelFailReason; }
    QString connCheckText() const;
    bool connChecking() const { return m_connChecking; }
    int requestId() const { return m_connCheckRequestId; }
    void clearRequest() { m_connCheckRequestId = 0; }

signals:
    void connCheckChanged();

private:
    void save();
    static QString connStatePath();
    ConfiguredFn m_configured;
    ChatFn m_chat;
    QString m_lastModelOkAt;
    QString m_lastModelFailReason;
    bool m_connChecking = false;
    int m_connCheckRequestId = 0;
};

} // namespace DeskMate

#endif // CONNPROBE_H