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

    // ---- T-1015（D）：有 AI 路径的本地承接/高置信直达 ----
    // 返回 true=已本地处理（调用方不再发模型）；false=交模型。
    // 只做三件事：显式纠正、上下文承接（再/换）、学习表/高置信命中直达。
    // allowLearned=false：只走纠正/承接，学习表直达不生效（供测试与保守场景）。
    bool tryAiAssist(const QString &text, bool allowLearned = true);
    // 清空承接/学习记忆（会话重置用；学习表落盘内容不动）。
    void resetIntentMemory();
    // 模型工具执行成功后回记（承接+学习+模式化），与本地路径同一套记忆。
    void noteToolExecuted(const QString &userText, const QString &toolName,
                          const QJsonObject &args);
    IntentResolver *intentResolver() const { return m_intent; }

signals:
    void messagesChanged();

private:
    void finishLocalTool(const QString &userText, const QJsonObject &result,
                         bool directResult, const QString &leftover);
    CapabilityBus *m_bus = nullptr;
    IntentResolver *m_intent = nullptr;
    QString m_lastLocalTool;
    QString m_lastLocalUtterance;
    QString m_lastLocalSource;
    int m_localGen = 0;
    AppendFn m_append;
    SaveFn m_save;
    SendFn m_send;
};

} // namespace DeskMate

#endif // LOCALSKILLROUTER_H