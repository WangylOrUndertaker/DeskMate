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
    QString word = sp < 0 ? body : body.left(sp);
    const QString argStr = sp < 0 ? QString() : body.mid(sp).trimmed();
    if (word.isEmpty())
        return false;
    QString name = m_bus->resolveCommand(word);
    // T-1015（G）：精确未命中 → 接通 slash-fuzzy（编辑距离≤2，只算命令通道）。
    // 命令是动作，模糊命中不直接执行，先确认一轮（「你是想 /读取文件 吗？」）。
    if (name.isEmpty() && m_intent) {
        const auto cands = m_intent->slashFuzzyCandidates(word);
        if (!cands.isEmpty() && cands.first().confidence >= 0.7) {
            const CapabilityBus::ToolSpec *spec = m_bus->findTool(cands.first().toolName);
            if (spec) {
                // T-1017：命令打错字但带了参数（/搜站 xxx）→ 按纠正后的命令直接执行，
                // 参数不丢、不再问一轮；无参数才给确认提示。
                if (!argStr.isEmpty()) {
                    const QJsonObject ex = m_bus->extractArgs(*spec, argStr);
                    const QJsonObject args = ex.value(QStringLiteral("args")).toObject();
                    const QString leftover = ex.value(QStringLiteral("leftover")).toString();
                    const bool directResult = spec->directResult;
                    if (m_append) m_append(QStringLiteral("user"), trimmed, QString());
                    if (m_save) m_save();
                    emit messagesChanged();
                    const int gen = ++m_localGen;
                    m_bus->invokeToolAsync(cands.first().toolName, args,
                        [this, gen, trimmed, directResult, leftover](const QJsonObject &result) {
                            if (gen != m_localGen)
                                return;
                            finishLocalTool(trimmed, result, directResult, leftover);
                        });
                    return true;
                }
                if (m_append) {
                    m_append(QStringLiteral("user"), trimmed, QString());
                    m_append(QStringLiteral("assistant"),
                             Text::Conv::kSlashFuzzyAsk.arg(word, spec->title),
                             QStringLiteral("plain"));
                }
                if (m_save) m_save();
                emit messagesChanged();
                return true;
            }
        }
        if (m_append) {
            m_append(QStringLiteral("user"), trimmed, QString());
            m_append(QStringLiteral("assistant"), Text::Conv::kNoSkill.arg(word), QStringLiteral("plain"));
        }
        if (m_save) m_save();
        emit messagesChanged();
        return true;
    }
    if (name.isEmpty())
        return false;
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
            m_intent->correct(m_lastLocalUtterance, m_lastLocalTool);
            if (m_lastLocalSource == QLatin1String("learned-pattern"))
                m_intent->correctPatternKey(IntentResolver::patternOf(
                    IntentResolver::normalize(m_lastLocalUtterance)), m_lastLocalTool);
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
                    m_lastLocalSource = source;
                    if (source != QLatin1String("learned") && source != QLatin1String("learned-pattern")) {
                        m_intent->learn(trimmed, toolName);
                        m_intent->learnPattern(trimmed, toolName);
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

// ---- T-1015（D）：有 AI 路径的本地承接/高置信直达 ----
// 有 AI 时同一句话也应享受承接与学习：显式纠正、再/换承接、学习表/高置信命中
// 直接本地执行（省一次模型调用，限流通道尤其值）；其余交模型。
bool LocalSkillRouter::tryAiAssist(const QString &text, bool allowLearned)
{
    if (!m_bus || !m_intent)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('/')))
        return false;
    static const QStringList correctWords = {
        QStringLiteral("不对"), QStringLiteral("不是这个"), QStringLiteral("错了"),
        QStringLiteral("不是我要的"), QStringLiteral("搞错了"),
    };
    for (const QString &w : correctWords) {
        if (trimmed.contains(w)) {
            m_intent->correct(m_lastLocalUtterance, m_lastLocalTool);
            if (m_lastLocalSource == QLatin1String("learned-pattern"))
                m_intent->correctPatternKey(IntentResolver::patternOf(
                    IntentResolver::normalize(m_lastLocalUtterance)), m_lastLocalTool);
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
    // 承接优先（再/换 复用上一轮，含模型工具执行回记的）；其次学习表命中。
    IntentResolver::IntentResult r = m_intent->resolveContextOnly(trimmed);
    if (r.toolName.isEmpty()) {
        if (!allowLearned)
            return false;
        r = m_intent->resolve(trimmed, true);
        if (r.blocked)
            return false;   // 否决仍由 m_suppressTools 走模型问答（Ph2 语义不变）
        const bool isLearned = r.source == QLatin1String("learned")
                || r.source == QLatin1String("learned-pattern");
        if (!isLearned)
            return false;   // 只有学习命中才本地直达；普通词面命中仍交模型判槽
    }
    if (r.toolName.isEmpty() || r.confidence < 0.8)
        return false;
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
                m_lastLocalSource = source;
                if (source != QLatin1String("learned") && source != QLatin1String("learned-pattern")) {
                    m_intent->learn(trimmed, toolName);
                    m_intent->learnPattern(trimmed, toolName);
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

void LocalSkillRouter::noteToolExecuted(const QString &userText, const QString &toolName,
                                        const QJsonObject &args)
{
    if (!m_intent || toolName.isEmpty())
        return;
    // 只回记承接上下文（再/换 复用），不整句学习——模型工具循环的 userText 是
    // 复杂诉求（如「请列出当前任务列表」），整句 learn 会把同句永远绑死在首个工具上，
    // 后续多轮/续问场景被本地直达劫持。学习只发生在本地路径执行成功与显式确认。
    m_intent->remember(toolName, args);
    m_lastLocalTool = toolName;
    if (!userText.isEmpty()) {
        m_lastLocalUtterance = userText;
        m_lastLocalSource = QStringLiteral("ai-tool");
    }
}

void LocalSkillRouter::resetIntentMemory()
{
    m_lastLocalTool.clear();
    m_lastLocalUtterance.clear();
    m_lastLocalSource.clear();
    if (m_intent)
        m_intent->forgetContext();
}

QString LocalSkillRouter::buildCandidateReply(const IntentResolver::IntentResult &r) const
{
    if (r.candidates.isEmpty())
        return Text::Conv::kLocalGuide;
    QString reply = Text::Conv::kCandidateHead;
    int n = 0;
    for (const IntentResolver::Candidate &c : r.candidates) {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(c.toolName);
        if (!spec)
            continue;
        QString example;
        for (const QString &e : spec->examples) {
            if (!e.trimmed().startsWith(QLatin1Char('/'))) { example = e; break; }
        }
        if (example.isEmpty() && !spec->examples.isEmpty())
            example = spec->examples.first();
        reply += QStringLiteral("\n· ") + spec->title;
        if (!example.isEmpty())
            reply += QStringLiteral("——直接说「") + example + QStringLiteral("」");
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