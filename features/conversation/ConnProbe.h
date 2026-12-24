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
    using ChatWithConfigFn = std::function<int(const LlmConfig &, const QList<ChatMessage> &)>;
    using SavedConfigFn = std::function<LlmConfig()>;

    explicit ConnProbe(QObject *parent = nullptr);

    void setConfigured(ConfiguredFn f) { m_configured = std::move(f); }
    void setChat(ChatFn f) { m_chat = std::move(f); }
    void setChatWithConfig(ChatWithConfigFn f) { m_chatWithConfig = std::move(f); }
    void setSavedConfig(SavedConfigFn f) { m_savedConfig = std::move(f); }

    void load();
    void check();
    void checkWithConfig(const LlmConfig &config);
    void clearDraftResult();
    void syncDraftToSaved(const LlmConfig &config);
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
    void failIncomplete(bool draft);
    void finishDraft(const QString &okAt, const QString &failReason);
    int sendProbe(const std::function<int(const QList<ChatMessage> &)> &send);
    static QString connStatePath();
    ConfiguredFn m_configured;
    ChatFn m_chat;
    ChatWithConfigFn m_chatWithConfig;
    SavedConfigFn m_savedConfig;
    QString m_lastModelOkAt;
    QString m_lastModelFailReason;
    bool m_connChecking = false;
    int m_connCheckRequestId = 0;
    bool m_probeIsDraft = false;
    bool m_discardDraft = false;
    bool m_draftMode = false;
    QString m_draftOkAt;
    QString m_draftFailReason;
    LlmConfig m_draftConfig;
};

} // namespace DeskMate

#endif // CONNPROBE_H
