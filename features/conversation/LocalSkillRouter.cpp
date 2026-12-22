#include "LocalSkillRouter.h"
#include "interfaces/TextCatalog.h"
#include "platform/DataPaths.h"

#include <QRegularExpression>

namespace DeskMate {

LocalSkillRouter::LocalSkillRouter(CapabilityBus *bus, QObject *parent)
    : QObject(parent), m_bus(bus)
{
    if (m_bus) {
        m_intent = new IntentResolver(m_bus);
        m_intent->loadLearned(DataPaths::intentLearnFile());
    }
}

LocalSkillRouter::~LocalSkillRouter()
{
    delete m_intent;
    m_intent = nullptr;
}

void LocalSkillRouter::setBus(CapabilityBus *bus)
{
    m_bus = bus;
}

QVariantList LocalSkillRouter::localSkills() const
{
    return m_bus ? m_bus->localToolList() : QVariantList();
}

bool LocalSkillRouter::runSlashCommand(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (!trimmed.startsWith(QLatin1Char('/')) || !m_bus)
        return false;
    const QString body = trimmed.mid(1).trimmed();
    const int sp = body.indexOf(QRegularExpression(QStringLiteral("\\s")));
    const QString word = sp < 0 ? body : body.left(sp);
    const QString argStr = sp < 0 ? QString() : body.mid(sp).trimmed();
    if (word.isEmpty())
        return false;
    const QString name = m_bus->resolveCommand(word);
    if (name.isEmpty()) {
        if (m_append) {
            m_append(QStringLiteral("user"), trimmed, QString());
            m_append(QStringLiteral("assistant"), Text::Conv::kNoSkill.arg(word), QStringLiteral("plain"));
        }
        if (m_save) m_save();
        emit messagesChanged();
        return true;
    }
    const CapabilityBus::ToolSpec *spec = m_bus->findTool(name);
    if (!spec)
        return false;
    const QJsonObject ex = m_bus->extractArgs(*spec, argStr);
    const QJsonObject args = ex.value(QStringLiteral("args")).toObject();
    const QString leftover = ex.value(QStringLiteral("leftover")).toString();
    const bool directResult = spec->directResult;
    if (m_append) m_append(QStringLiteral("user"), trimmed, QString());
    if (m_save) m_save();
    emit messagesChanged();
    const int gen = ++m_localGen;
    m_bus->invokeToolAsync(name, args,
        [this, gen, trimmed, directResult, leftover](const QJsonObject &result) {
            if (gen != m_localGen)
                return;
            finishLocalTool(trimmed, result, directResult, leftover);
        });
    return true;
}

void LocalSkillRouter::finishLocalTool(const QString &userText, const QJsonObject &result,
                                       bool directResult, const QString &leftover)
{
    Q_UNUSED(userText)
    if (!result.value(QStringLiteral("ok")).toBool()) {
        if (m_append)
            m_append(QStringLiteral("assistant"),
                     Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString()),
                     QStringLiteral("plain"));
        if (m_save) m_save();
        emit messagesChanged();
        return;
    }
    const QString resultText = result.value(QStringLiteral("result")).toString();
    if (!leftover.isEmpty() && !directResult && m_send) {
        if (m_append) m_append(QStringLiteral("assistant"), resultText, QStringLiteral("plain"));
        if (m_save) m_save();
        emit messagesChanged();
        m_send(leftover);
        return;
    }
    if (m_append) {
        m_append(QStringLiteral("assistant"), resultText, QStringLiteral("plain"));
        if (!leftover.isEmpty())
            m_append(QStringLiteral("assistant"), Text::Conv::kLeftoverHint.arg(leftover),
                     QStringLiteral("plain"));
    }
    if (m_save) m_save();
    emit messagesChanged();
}

bool LocalSkillRouter::tryLocalNaturalLanguage(const QString &text, bool hasAi)
{
    if (!m_bus || !m_intent)
        return false;
    const QString trimmed = text.trimmed();
    static const QStringList correctWords = {
        QStringLiteral("不对"), QStringLiteral("不是这个"), QStringLiteral("错了"),
        QStringLiteral("不是我要的"), QStringLiteral("搞错了"),
    };
    for (const QString &w : correctWords) {
        if (trimmed.contains(w)) {
            m_intent->correct(trimmed, m_lastLocalTool);
            saveLearned();
            if (m_append) {
                m_append(QStringLiteral("user"), trimmed, QString());
                m_append(QStringLiteral("assistant"), Text::Conv::kCorrected, QStringLiteral("plain"));
            }
            if (m_save) m_save();
            emit messagesChanged();
            return true;
        }
    }
    const IntentResolver::IntentResult r = m_intent->resolve(trimmed, hasAi);
    if (r.blocked) {
        if (m_append) {
            m_append(QStringLiteral("user"), trimmed, QString());
            m_append(QStringLiteral("assistant"), Text::Conv::kBlocked.arg(r.blockReason), QStringLiteral("plain"));
        }
        if (m_save) m_save();
        emit messagesChanged();
        return true;
    }
    if (!r.toolName.isEmpty() && r.confidence >= 0.8) {
        if (m_append) m_append(QStringLiteral("user"), trimmed, QString());
        if (m_save) m_save();
        emit messagesChanged();
        const QString toolName = r.toolName;
        const QJsonObject toolArgs = r.args;
        const QString source = r.source;
        const int gen = ++m_localGen;
        m_bus->invokeToolAsync(toolName, toolArgs,
            [this, gen, trimmed, toolName, toolArgs, source](const QJsonObject &result) {
                if (gen != m_localGen)
                    return;
                if (result.value(QStringLiteral("ok")).toBool()) {
                    if (m_append)
                        m_append(QStringLiteral("assistant"),
                                 result.value(QStringLiteral("result")).toString(), QStringLiteral("plain"));
                    m_intent->remember(toolName, toolArgs);
                    m_lastLocalTool = toolName;
                    m_lastLocalUtterance = trimmed;
                    if (source != QLatin1String("learned")) {
                        m_intent->learn(trimmed, toolName);
                        saveLearned();
                    }
                } else {
                    if (m_append)
                        m_append(QStringLiteral("assistant"),
                                 Text::Conv::kExecFailed.arg(
                                     result.value(QStringLiteral("error")).toString()),
                                 QStringLiteral("plain"));
                }
                if (m_save) m_save();
                emit messagesChanged();
            });
        return true;
    }
    if (m_append) {
        m_append(QStringLiteral("user"), trimmed, QString());
        m_append(QStringLiteral("assistant"), buildCandidateReply(r), QStringLiteral("plain"));
    }
    if (m_save) m_save();
    emit messagesChanged();
    return true;
}

QString LocalSkillRouter::buildCandidateReply(const IntentResolver::IntentResult &r) const
{
    if (r.candidates.isEmpty())
        return Text::Conv::kLocalGuide.arg(availableCommands().join(QStringLiteral("、")));
    QString reply = Text::Conv::kCandidateHead;
    int n = 0;
    for (const IntentResolver::Candidate &c : r.candidates) {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(c.toolName);
        if (!spec)
            continue;
        reply += QStringLiteral("\n· /") + spec->title;
        if (!spec->examples.isEmpty())
            reply += QStringLiteral("（例：") + spec->examples.first() + QStringLiteral("）");
        if (++n >= 3)
            break;
    }
    reply += QStringLiteral("\n") + Text::Conv::kCandidateTail;
    return reply;
}

QStringList LocalSkillRouter::availableCommands() const
{
    QStringList cmds;
    if (m_bus)
        for (const CapabilityBus::ToolSpec &t : m_bus->tools())
            if (t.localCallable)
                cmds << QStringLiteral("/") + t.title;
    return cmds;
}

void LocalSkillRouter::saveLearned()
{
    if (m_intent)
        m_intent->saveLearned(DataPaths::intentLearnFile());
}

void LocalSkillRouter::loadLearned()
{
    if (m_intent)
        m_intent->loadLearned(DataPaths::intentLearnFile());
}

bool LocalSkillRouter::isNegationOrQuery(const QString &text) const
{
    QString reason;
    return IntentResolver::isNegationOrQuery(text, &reason);
}

} // namespace DeskMate