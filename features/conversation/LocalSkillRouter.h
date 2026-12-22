#ifndef LOCALSKILLROUTER_H
#define LOCALSKILLROUTER_H

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <functional>

#include "core/CapabilityBus.h"
#include "core/IntentResolver.h"

namespace DeskMate {

class LocalSkillRouter : public QObject
{
    Q_OBJECT
public:
    using AppendFn = std::function<void(const QString &role, const QString &content, const QString &format)>;
    using SaveFn = std::function<void()>;
    using SendFn = std::function<bool(const QString &)>;

    explicit LocalSkillRouter(CapabilityBus *bus, QObject *parent = nullptr);
    ~LocalSkillRouter() override;

    void setBus(CapabilityBus *bus);
    void setAppend(AppendFn f) { m_append = std::move(f); }
    void setSave(SaveFn f) { m_save = std::move(f); }
    void setSend(SendFn f) { m_send = std::move(f); }

    QVariantList localSkills() const;
    bool runSlashCommand(const QString &text);
    bool tryLocalNaturalLanguage(const QString &text, bool hasAi);
    QString buildCandidateReply(const IntentResolver::IntentResult &r) const;
    QStringList availableCommands() const;
    void saveLearned();
    void loadLearned();
    bool isNegationOrQuery(const QString &text) const;
    int bumpLocalGen() { return ++m_localGen; }
    int localGen() const { return m_localGen; }

signals:
    void messagesChanged();

private:
    void finishLocalTool(const QString &userText, const QJsonObject &result,
                         bool directResult, const QString &leftover);
    CapabilityBus *m_bus = nullptr;
    IntentResolver *m_intent = nullptr;
    QString m_lastLocalTool;
    QString m_lastLocalUtterance;
    int m_localGen = 0;
    AppendFn m_append;
    SaveFn m_save;
    SendFn m_send;
};

} // namespace DeskMate

#endif // LOCALSKILLROUTER_H