#include "ConversationExtension.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"
#include <algorithm>

#include "platform/DataPaths.h"
#include "integration/ICredentialStore.h"
#include "integration/FeishuDateRange.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QUrl>

namespace DeskMate {

ConversationExtension::ConversationExtension(ILlmClient *llm, ICredentialStore *creds,
                                             CapabilityBus *bus, QObject *parent)
    : QObject(parent)
    , m_llm(llm)
    , m_creds(creds)
    , m_bus(bus)
{
    m_skills = new LocalSkillRouter(m_bus, this);
    m_probe = new ConnProbe(this);
    m_streamTimer = new QTimer(this);
    m_streamTimer->setSingleShot(true);
    m_streamTimer->setInterval(60);
    connect(m_streamTimer, &QTimer::timeout, this, [this]() { emit streamingChanged(); });

    m_sessions = new SessionStore(this);
    m_attach = new AttachmentIntake(this);
    m_toolLoop = new ToolLoopController(bus, this);
    m_facade = new MessageFacade(this);
    m_scroll = new ChatScrollController(this);
    wireUnits();
}

ConversationExtension::~ConversationExtension()
{
    setEnabled(false);
}

void ConversationExtension::wireUnits()
{
    m_sessions->setHistoryProvider([this]() -> const QJsonArray & { return m_history; });
    m_sessions->setHistorySink([this](const QJsonArray &h) { m_history = h; });
    connect(m_sessions, &SessionStore::sessionsChanged, this, &ConversationExtension::sessionsChanged);
    connect(m_sessions, &SessionStore::activeSessionChanged, this, &ConversationExtension::activeSessionChanged);
    connect(m_sessions, &SessionStore::historyReloaded, this, [this](const QJsonArray &h) {
        reloadHistory(h);
    });

    m_attach->setErrorSink([this](const QString &e) { setError(e); });

    m_skills->setAppend([this](const QString &role, const QString &content, const QString &format) {
        appendMessage(role, content, format);
    });
    m_skills->setSave([this]() { save(); });
    m_skills->setSend([this](const QString &t) { return sendMessage(t); });
    connect(m_skills, &LocalSkillRouter::messagesChanged, this, &ConversationExtension::messagesChanged);

    m_probe->setConfigured([this]() { return m_llm && m_llm->isConfigured(); });
    m_probe->setChat([this](const QList<ChatMessage> &ctx) { return m_llm ? m_llm->chat(ctx) : 0; });
    m_probe->setChatWithConfig([this](const LlmConfig &cfg, const QList<ChatMessage> &ctx) {
        return m_llm ? m_llm->chatWithConfig(cfg, ctx) : 0;
    });
    m_probe->setSavedConfig([this]() { return m_llm ? m_llm->config() : LlmConfig(); });
    connect(m_probe, &ConnProbe::connCheckChanged, this, &ConversationExtension::connCheckChanged);

    m_facade->setHistoryProvider([this]() -> const QJsonArray & { return m_history; });
    connect(m_facade, &MessageFacade::messagesChanged, this, &ConversationExtension::messagesChanged);
    connect(m_facade, &MessageFacade::visibleMessagesChanged, this, &ConversationExtension::visibleMessagesChanged);
    connect(m_facade, &MessageFacade::pageChanged, this, &ConversationExtension::pageChanged);

    m_toolLoop->setAppendMessage([this](const QString &role, const QString &content,
                                        const QStringList &images, const QString &format,
                                        const QString &reasoning, const QJsonArray &tools,
                                        const QJsonArray &steps) {
        appendMessageFull(role, content, images, format, QString(), reasoning, tools,
                          QJsonArray(), steps);
    });
    m_toolLoop->setSave([this]() { save(); });
    m_toolLoop->setBusy([this](bool b) { setBusy(b); });
    m_toolLoop->setError([this](const QString &e) { setError(e); });
    m_toolLoop->setToolsJson([this]() { return buildToolsJson(); });
    m_toolLoop->setChat([this](const QList<ChatMessage> &ctx, const QJsonArray &tools) {
        return m_llm ? m_llm->chat(ctx, tools) : 0;
    });
    m_toolLoop->setStreamingClear([this]() { m_streamingText.clear(); });
    // T-1015（D）：模型工具执行成功 → 回记承接/学习（有 AI 路径与本地同一套记忆）。
    m_toolLoop->setToolExecuted([this](const QString &name, const QJsonObject &args) {
        m_skills->noteToolExecuted(m_lastUserText, name, args);
    });
    connect(m_toolLoop, &ToolLoopController::toolLimitChanged, this, &ConversationExtension::toolLimitChanged);
    connect(m_toolLoop, &ToolLoopController::busyChanged, this, &ConversationExtension::busyChanged);
    connect(m_toolLoop, &ToolLoopController::messagesChanged, this, &ConversationExtension::messagesChanged);
    connect(m_toolLoop, &ToolLoopController::streamingChanged, this, &ConversationExtension::streamingChanged);
    connect(m_toolLoop, &ToolLoopController::errorChanged, this, &ConversationExtension::errorChanged);
    connect(m_toolLoop, &ToolLoopController::activeRequestChanged, this, [this](int id) { m_activeRequest = id; });

    connect(m_scroll, &ChatScrollController::highlightChanged, this, &ConversationExtension::highlightChanged);
    connect(m_scroll, &ChatScrollController::initialBottomDoneChanged, this, &ConversationExtension::initialBottomDoneChanged);
    connect(m_scroll, &ChatScrollController::loadingOlderChanged, this, &ConversationExtension::loadingOlderChanged);
}

void ConversationExtension::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void ConversationExtension::setError(const QString &e)
{
    m_lastError = e;
    emit errorChanged();
}

QString ConversationExtension::storagePath()
{
    return SessionStore::storagePath();
}

FeatureManifest ConversationExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("conversation");
    m.name = Text::Conv::kManifestName;
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void ConversationExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    load();
    m_probe->load();
    refreshApiKeyFlag();
    applyConfigToClient();
    connectLlm();
}

void ConversationExtension::connectLlm()
{
    if (!m_llm)
        return;
    disconnect(m_llm, nullptr, this, nullptr);
    connect(m_llm, &ILlmClient::deltaReceived, this, &ConversationExtension::onDelta);
    connect(m_llm, &ILlmClient::finished, this, &ConversationExtension::onFinished);
    connect(m_llm, &ILlmClient::failed, this, &ConversationExtension::onFailed);
    connect(m_llm, &ILlmClient::toolCallsReceived, this, &ConversationExtension::onToolCalls);
    connect(m_llm, &ILlmClient::reasoningReceived, this, &ConversationExtension::onReasoning);
    connect(m_llm, &ILlmClient::imageReceived, this,
            [this](int requestId, const QString &path) {
                if (requestId == m_activeRequest && !path.isEmpty())
                    m_pendingReplyImages.append(path);
            });
}

void ConversationExtension::setEnabled(bool enabled)
{
    m_enabled = enabled;
    if (!enabled)
        cancel();
}

void ConversationExtension::shutdown()
{
    setEnabled(false);
    if (m_llm)
        disconnect(m_llm, nullptr, this, nullptr);
    m_llm = nullptr;
    m_creds = nullptr;
    m_bus = nullptr;
    m_toolLoop->setBus(nullptr);
    m_skills->setBus(nullptr);
}

QVariantList ConversationExtension::localSkills() const
{
    return m_skills->localSkills();
}

bool ConversationExtension::runSlashCommand(const QString &text)
{
    return m_skills->runSlashCommand(text);
}

bool ConversationExtension::tryLocalNaturalLanguage(const QString &text)
{
    return m_skills->tryLocalNaturalLanguage(text, false);
}

QString ConversationExtension::buildCandidateReply(const IntentResolver::IntentResult &r) const
{
    return m_skills->buildCandidateReply(r);
}

QStringList ConversationExtension::availableCommands() const
{
    return m_skills->availableCommands();
}

void ConversationExtension::saveLearned()
{
    m_skills->saveLearned();
}

void ConversationExtension::refreshApiKeyFlag()
{
    m_apiKeySet = false;
    if (!m_creds)
        return;
    const auto key = m_creds->get(apiKeyCredKey());
    m_apiKeySet = key.has_value() && !key->isEmpty();
}

void ConversationExtension::applyConfigToClient()
{
    if (!m_llm || !m_creds)
        return;
    refreshApiKeyFlag();
    LlmConfig cfg;
    if (customReady()) {
        cfg.baseUrl = m_baseUrlCache;
        cfg.model = m_modelCache;
        cfg.apiKey = *m_creds->get(apiKeyCredKey());
    }
    m_llm->setConfig(cfg);
    m_probe->syncDraftToSaved(cfg);
    emit configChanged();
}

void ConversationExtension::saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey)
{
    const QString keyToStore = apiKey.trimmed();
    if (m_creds && !keyToStore.isEmpty())
        m_creds->set(apiKeyCredKey(), keyToStore);
    m_baseUrlCache = baseUrl.trimmed();
    m_modelCache = model.trimmed();
    save();
    applyConfigToClient();
}

void ConversationExtension::clearApiKey()
{
    if (m_creds)
        m_creds->remove(apiKeyCredKey());
    m_probe->clearDraftResult();
    applyConfigToClient();
}

QString ConversationExtension::lastModelOkAt() const { return m_probe->lastModelOkAt(); }
QString ConversationExtension::lastModelFailReason() const { return m_probe->lastModelFailReason(); }
QString ConversationExtension::connCheckText() const { return m_probe->connCheckText(); }
bool ConversationExtension::connChecking() const { return m_probe->connChecking(); }

void ConversationExtension::checkModelConnection()
{
    m_probe->check();
}

void ConversationExtension::checkModelConnectionWithConfig(const QString &baseUrl,
                                                           const QString &model,
                                                           const QString &apiKey)
{
    LlmConfig cfg{baseUrl.trimmed(), apiKey.trimmed(), model.trimmed()};
    if (cfg.apiKey.isEmpty() && m_creds) {
        if (const auto saved = m_creds->get(apiKeyCredKey()))
            cfg.apiKey = *saved;
    }
    m_probe->checkWithConfig(cfg);
}

void ConversationExtension::resetDraftConnCheck() { m_probe->clearDraftResult(); }

void ConversationExtension::restoreModelConnectionOnStartup()
{
    if (!customReady())
        return;
    m_probe->restoreOnStartup();
}

void ConversationExtension::reloadHistory(const QJsonArray &messages)
{
    m_history = messages;
    m_facade->resetWindow();
    m_facade->rebuildAllRows();
    m_facade->resetModelToWindow();
    m_facade->clearHtmlCache();
    m_streamingText.clear();
    m_pendingReplyImages.clear();
    clearTurnMeta();
    resetToolLoop();
    m_lastContext.clear();
    m_suppressTools = false;
    m_lastUserText.clear();
    m_skills->resetIntentMemory();
    m_skills->loadLearned();
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    emit streamingChanged();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::load()
{
    m_history = QJsonArray();
    m_baseUrlCache.clear();
    m_modelCache.clear();
    QJsonObject legacyRoot;
    {
        QFile f(storagePath());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject())
                legacyRoot = doc.object();
        }
    }
    m_baseUrlCache = legacyRoot.value(QStringLiteral("baseUrl")).toString();
    m_modelCache = legacyRoot.value(QStringLiteral("model")).toString();
    m_sessions->load();
}

void ConversationExtension::save()
{
    QJsonObject root;
    root.insert(QStringLiteral("baseUrl"), m_baseUrlCache);
    root.insert(QStringLiteral("model"), m_modelCache);
    root.insert(QStringLiteral("sessionStorage"), QStringLiteral("conversations"));
    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile out(storagePath());
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        out.commit();
    }
    m_sessions->save();
}

QVariantList ConversationExtension::sessionList() const
{
    return m_sessions->sessionList();
}

QString ConversationExtension::activeSessionId() const
{
    return m_sessions->activeSessionId();
}

QString ConversationExtension::activeSessionTitle() const
{
    return m_sessions->activeSessionTitle();
}

QString ConversationExtension::newSession()
{
    if (m_busy)
        cancel();
    const QString id = m_sessions->newSession();
    resetToolLoop();
    clearTurnMeta();
    return id;
}

bool ConversationExtension::switchSession(const QString &id)
{
    if (m_busy)
        cancel();
    return m_sessions->switchSession(id);
}

bool ConversationExtension::renameSession(const QString &id, const QString &title)
{
    return m_sessions->renameSession(id, title);
}

bool ConversationExtension::deleteSession(const QString &id)
{
    const bool wasActive = (id == m_sessions->activeSessionId());
    if (wasActive && m_busy)
        cancel();
    return m_sessions->deleteSession(id);
}

QVariantList ConversationExtension::searchSessions(const QString &keyword) const
{
    return m_sessions->searchSessions(keyword);
}

QVariantMap ConversationExtension::sessionState() const
{
    return m_sessions->sessionState(loadedCount(), loadedStart(),
                                    m_facade->messages().size(),
                                    m_facade->model() ? m_facade->model()->count() : 0);
}

QString ConversationExtension::apiBaseUrl() const { return m_baseUrlCache; }
QString ConversationExtension::apiModel() const { return m_modelCache; }
bool ConversationExtension::apiKeySet() const { return m_apiKeySet; }
bool ConversationExtension::configured() const { return m_enabled && m_llm && m_llm->isConfigured(); }
QJsonArray ConversationExtension::messagesJson() const { return m_history; }
QVariantList ConversationExtension::messages() const { return m_facade->messages(); }
QVariantList ConversationExtension::visibleMessages() const { return m_facade->visibleMessages(); }
QObject *ConversationExtension::messageModel() const { return m_facade->model(); }
int ConversationExtension::loadedStart() const { return m_facade->loadedStart(); }
int ConversationExtension::loadedCount() const { return m_facade->loadedCount(); }
int ConversationExtension::totalCount() const { return m_facade->totalCount(); }
bool ConversationExtension::hasMoreOlder() const { return m_facade->hasMoreOlder(); }
bool ConversationExtension::toolLimitReached() const { return m_toolLoop->toolLimitReached(); }

bool ConversationExtension::supportsImages() const { return true; }
QString ConversationExtension::saveClipboardImage() { return m_attach->saveClipboardImage(); }
bool ConversationExtension::clipboardHasImage() const { return m_attach->clipboardHasImage(); }
void ConversationExtension::copyTextToClipboard(const QString &text) { m_attach->copyTextToClipboard(text); }
QVariantList ConversationExtension::classifyPaths(const QStringList &paths) const { return m_attach->classifyPaths(paths); }

bool ConversationExtension::copyMessageToClipboard(int index)
{
    if (index < 0 || index >= m_history.size())
        return false;
    const QString content =
        m_history.at(index).toObject().value(QStringLiteral("content")).toString();
    if (content.isEmpty())
        return false;
    m_attach->copyTextToClipboard(content);
    return true;
}

void ConversationExtension::openPanel()
{
    ++m_panelRequestCount;
    emit panelRequested();
}

bool ConversationExtension::sendMessage(const QString &text)
{
    return sendMessageWithImages(text, QStringList());
}

bool ConversationExtension::sendMessageWithImages(const QString &text, const QStringList &imagePaths)
{
    return sendMessageWithAttachments(text, imagePaths, QStringList());
}

bool ConversationExtension::sendMessageWithAttachments(const QString &text,
                                                       const QStringList &imagePaths,
                                                       const QStringList &filePaths)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty())
        return false;
    if (m_busy)
        return false;
    if (trimmed.startsWith(QLatin1Char('/')) && runSlashCommand(trimmed))
        return true;
    if (!trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty() && m_bus
        && (!m_llm || !m_llm->isConfigured())) {
        if (tryLocalNaturalLanguage(trimmed))
            return true;
    }
    if (!trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty()
        && m_llm && m_llm->isConfigured()) {
        // T-1015（D）：限流冷却窗口内直接降级提示，不发请求（REQ-004 验收7）。
        if (m_rateLimitUntil.isValid()
            && QDateTime::currentDateTime() < m_rateLimitUntil) {
            const int waitSec = qMax(1, int(QDateTime::currentDateTime().secsTo(m_rateLimitUntil)));
            appendMessage(QStringLiteral("user"), trimmed);
            appendMessage(QStringLiteral("assistant"),
                          Text::Conv::kRateLimitHold.arg(waitSec), QStringLiteral("plain"));
            save();
            emit messagesChanged();
            return true;
        }
        // T-1015（D）：有 AI 也先走本地承接/学习直达（再/换、学过的表述省一次模型调用）。
        if (m_skills->tryAiAssist(trimmed))
            return true;
        m_suppressTools = m_skills->isNegationOrQuery(trimmed);
        m_lastUserText = trimmed;
    }
    QStringList validImages;
    if (!m_attach->validateImages(imagePaths, &validImages))
        return false;
    QJsonArray attachFiles;
    if (!m_attach->validateAttachments(filePaths, &attachFiles))
        return false;
    if (!m_enabled || !m_llm || !m_llm->isConfigured()) {
        setError(Text::Conv::kNotConfigured);
        return false;
    }
    setError(QString());
    QString userText = trimmed;
    if (userText.isEmpty()) {
        userText = !validImages.isEmpty() ? Text::Conv::kImgPlaceholder
                                          : Text::Conv::kAttachPlaceholder;
    }
    appendMessageFull(QStringLiteral("user"), userText, validImages, QString(),
                      QString(), QString(), QJsonArray(), attachFiles);
    save();
    QList<ChatMessage> context = buildContext();
    if (m_feishuBridge) {
        startFeishuBridgeAsync(trimmed, context);
        return true;
    }
    return dispatchChat(context);
}

bool ConversationExtension::dispatchChat(const QList<ChatMessage> &context)
{
    m_streamingText.clear();
    setBusy(true);
    emit streamingChanged();
    resetToolLoop();
    m_toolLoop->setContext(context);
    clearTurnMeta();
    m_lastContext = context;
    m_activeRequest = m_llm->chat(context, buildToolsJson());
    if (m_activeRequest == 0) {
        setBusy(false);
        setError(Text::Conv::kSendNotSent);
        return false;
    }
    return true;
}

void ConversationExtension::startFeishuBridgeAsync(const QString &trimmed,
                                                   const QList<ChatMessage> &context)
{
    const int gen = m_toolLoop->bumpFeishuBridgeGen();
    FeishuBridge bridge = m_feishuBridge;
    QMetaObject::invokeMethod(m_bus->toolWorkerContext(), [this, bridge, trimmed, context, gen]() {
        QString dataText;
        QString feishuErr;
        const QString cap = bridge(trimmed, &dataText, &feishuErr);
        QMetaObject::invokeMethod(this, [this, gen, cap, dataText, feishuErr, context]() {
            if (gen != m_toolLoop->feishuBridgeGen())
                return;
            QList<ChatMessage> ctx = context;
            if (!cap.isEmpty()) {
                if (feishuErr == feishuDateClarification()) {
                    appendMessage(QStringLiteral("assistant"), feishuErr, QStringList(), QStringLiteral("plain"));
                    save();
                    emit streamingChanged();
                    emit messagesChanged();
                    return;
                }
                QString feishuCtx;
                if (cap == QLatin1String("status")) {
                    feishuCtx = Text::Conv::kFeishuStatusCtx.arg(dataText);
                } else if (feishuErr.isEmpty()) {
                    feishuCtx = Text::Conv::kFeishuDataCtx.arg(cap, dataText);
                } else {
                    feishuCtx = Text::Conv::kFeishuErrCtx.arg(cap, feishuErr);
                }
                // T-1021（D-131）：飞书上下文**并入首条 system**，不再追加到上下文末尾。
                // 严格服务端（vLLM/Qwen3）只接受恰好一条、位于最开头的 system：
                // 末尾 system → 400「System message must be at the beginning.」；
                // 两条 system 开头也同样 400，所以必须合并成一条。
                ctx = appendSystemContext(ctx, feishuCtx);
            }
            dispatchChat(ctx);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

QJsonArray ConversationExtension::buildToolsJson() const
{
    QJsonArray tools;
    if (!m_bus)
        return tools;
    if (m_suppressTools)
        return tools;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        QJsonObject fn;
        fn.insert(QStringLiteral("name"), t.name);
        fn.insert(QStringLiteral("description"), t.description);
        fn.insert(QStringLiteral("parameters"), t.paramsJson);
        QJsonObject tool;
        tool.insert(QStringLiteral("type"), QStringLiteral("function"));
        tool.insert(QStringLiteral("function"), fn);
        tools.append(tool);
    }
    return tools;
}

QList<ChatMessage> ConversationExtension::buildContext() const
{
    QList<ChatMessage> context;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = Text::Conv::kSystemPrompt;
    {
        const QDateTime now = QDateTime::currentDateTime();
        static const QStringList kWeekdays = {
            QStringLiteral("周一"), QStringLiteral("周二"), QStringLiteral("周三"),
            QStringLiteral("周四"), QStringLiteral("周五"), QStringLiteral("周六"),
            QStringLiteral("周日"),
        };
        sys.content += QLatin1Char('\n')
            + Text::Conv::kTimeCtx.arg(
                  now.toString(QStringLiteral("yyyy-MM-dd hh:mm")),
                  kWeekdays.at(now.date().dayOfWeek() - 1));
    }
    if (m_feishuBridge)
        sys.content += Text::Conv::kFeishuPrompt;
    if (m_capCtx) {
        const QString cap = m_capCtx();
        if (!cap.isEmpty())
            sys.content += QLatin1Char('\n') + Text::Conv::kCapabilityCtx.arg(cap);
    }
    context.append(sys);
    const int maxContext = 20;
    const int start = qMax(0, m_history.size() - maxContext);
    for (int i = start; i < m_history.size(); ++i) {
        const QJsonObject o = m_history.at(i).toObject();
        ChatMessage m;
        m.role = o.value(QStringLiteral("role")).toString();
        m.content = o.value(QStringLiteral("content")).toString();
        if (m.role == QLatin1String("user")) {
            const QJsonArray imgs = o.value(QStringLiteral("images")).toArray();
            for (const QJsonValue &v : imgs) {
                const QString p = v.toString();
                if (!p.isEmpty())
                    m.imagePaths.append(p);
            }
            const QString attachCtx =
                attachmentContextFor(o.value(QStringLiteral("files")).toArray(), kMaxAttachTextBytes);
            if (!attachCtx.isEmpty())
                m.content += QLatin1Char('\n') + attachCtx;
        }
        if ((m.role == QLatin1String("user") || m.role == QLatin1String("assistant"))
            && (!m.content.isEmpty() || m.hasImages()))
            context.append(m);
    }
    return context;
}

void ConversationExtension::cancel()
{
    const int cancelId = m_activeRequest;
    m_activeRequest = 0;
    if (cancelId > 0 && m_llm)
        m_llm->cancel();
    m_toolLoop->cancel();
    if (!m_streamingText.isEmpty()) {
        // T-1022（D-132）：取消时同样把思考标签拆开——content 只留正文、思考进 reasoning。
        // T-1024（D-134）：本轮流式里的思考先封口成步骤（带用时），再随 steps 一并落盘。
        m_toolLoop->sealStreamingThink(m_streamingText, false);
        const ThinkFinal tf = finalizeAssistantOutput(m_streamingText, m_toolLoop->pendingReasoning());
        appendMessageFull(QStringLiteral("assistant"), tf.content, m_pendingReplyImages,
                          QStringLiteral("markdown"), QString(), tf.reasoning,
                          m_toolLoop->pendingToolSteps(), QJsonArray(), m_toolLoop->pendingSteps());
        save();
    }
    clearTurnMeta();
    if (m_streamTimer)
        m_streamTimer->stop();
    m_streamingText.clear();
    m_pendingReplyImages.clear();
    setBusy(false);
    emit streamingChanged();
}

void ConversationExtension::onDelta(int requestId, const QString &text)
{
    if (requestId == m_probe->requestId())
        return;
    if (requestId != m_activeRequest)
        return;
    m_streamingText += text;
    // T-1024（D-134）：思考步计时从首个思考增量开始（<think> 标签或正文尚未出现即视为思考阶段）。
    m_toolLoop->beginThinkIfIdle();
    if (m_streamTimer) {
        if (!m_streamTimer->isActive())
            m_streamTimer->start();
    } else {
        emit streamingChanged();
    }
}

void ConversationExtension::onFinished(int requestId, const QString &fullText)
{
    if (requestId == m_probe->requestId()) {
        m_probe->onFinished(requestId, fullText);
        return;
    }
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    setBusy(false);
    if (fullText.trimmed().isEmpty()) {
        m_pendingReplyImages.clear();
        resetToolLoop();
        clearTurnMeta();
        setError(Text::Conv::kEmptyReply);
        emit streamingChanged();
        return;
    }
    // T-1022（D-132）：`<think>` 标签输出的服务（vLLM/Qwen3 未开 reasoning 解析）——思考进
    // reasoning 折叠卡片，content 只写正文；无标签时原样（思考字段链路老样子）。
    // T-1024（D-134）：最后一轮的思考封口为时间线最后一步（带用时），随 steps 落盘；
    // 无标签时把 reasoning 链路的 live 缓冲封口。
    m_toolLoop->sealStreamingThink(fullText, false);
    const ThinkFinal tf = finalizeAssistantOutput(fullText, m_toolLoop->pendingReasoning());
    appendMessageFull(QStringLiteral("assistant"), tf.content, m_pendingReplyImages,
                      QStringLiteral("markdown"), QString(), tf.reasoning,
                      m_toolLoop->pendingToolSteps(), QJsonArray(), m_toolLoop->pendingSteps());
    m_pendingReplyImages.clear();
    clearTurnMeta();
    if (m_streamTimer)
        m_streamTimer->stop();
    resetToolLoop();
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    save();
    emit streamingChanged();
}

void ConversationExtension::onToolCalls(int requestId, const QList<ToolCall> &calls)
{
    // T-1022（D-132）：带 `<think>` 标签的服务在工具调用轮次里，思考也在 content/streamingText 中；
    // 工具循环会清空 streamingText，先把它并入 pendingReasoning，否则这一轮思考会丢失。
    // T-1024（D-134）：这一轮思考同时封口为时间线的一步（带用时），工具步接在它后面——
    // 不再「变少」：已完成的思考留在步骤列表里，不再随 streamingText 一起被清掉。
    if (requestId == m_activeRequest)
        m_toolLoop->sealStreamingThink(m_streamingText, true);
    else
        m_toolLoop->sealLiveThink(true);
    m_toolLoop->onToolCalls(requestId, calls, m_activeRequest);
}

void ConversationExtension::onReasoning(int requestId, const QString &text)
{
    if (requestId == m_probe->requestId())
        return;
    if (requestId != m_activeRequest)
        return;
    m_toolLoop->appendReasoning(text);
}

void ConversationExtension::onFailed(int requestId, const QString &message)
{
    if (requestId == m_probe->requestId()) {
        m_probe->onFailed(requestId, message);
        return;
    }
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    if (m_streamTimer)
        m_streamTimer->stop();
    m_pendingReplyImages.clear();
    clearTurnMeta();
    resetToolLoop();
    setBusy(false);
    setError(message);
    // T-1015（D）：限流错误 → 记冷却窗口，窗口内新消息降级提示不发请求。
    // 判据与 llmFriendlyError 同源：402/FREE_LIMIT 文案含「频率限制」；
    // 秒数从「请等 N 秒」解析，无秒数按 60（与 llmRetryAfterSeconds 默认一致）。
    if (message.contains(QStringLiteral("频率限制"))) {
        int waitSec = 60;
        static const QRegularExpression waitRe(QStringLiteral("请等\\s*(\\d+)\\s*秒"));
        const auto m = waitRe.match(message);
        if (m.hasMatch())
            waitSec = m.captured(1).toInt();
        m_rateLimitUntil = QDateTime::currentDateTime().addSecs(waitSec);
    }
    emit streamingChanged();
}

bool ConversationExtension::continueToolLoop()
{
    return m_toolLoop->continueToolLoop();
}

void ConversationExtension::stopToolLoop()
{
    m_toolLoop->stopToolLoop();
}

void ConversationExtension::resetToolLoop()
{
    m_toolLoop->reset();
}

void ConversationExtension::appendMessage(const QString &role, const QString &content,
                                          const QString &format)
{
    appendMessageFull(role, content, QStringList(), format, QString(), QString(), QJsonArray());
}

void ConversationExtension::appendMessage(const QString &role, const QString &content,
                                          const QStringList &imagePaths, const QString &format)
{
    appendMessageFull(role, content, imagePaths, format, QString(), QString(), QJsonArray());
}

void ConversationExtension::appendMessageFull(const QString &role, const QString &content,
                                              const QStringList &imagePaths, const QString &format,
                                              const QString &isoTime, const QString &reasoning,
                                              const QJsonArray &tools, const QJsonArray &files,
                                              const QJsonArray &steps)
{
    QJsonObject o;
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("content"), content);
    o.insert(QStringLiteral("format"), MessageFacade::normalizeFormat(role, format));
    if (!imagePaths.isEmpty()) {
        QJsonArray arr;
        for (const QString &p : imagePaths)
            arr.append(p);
        o.insert(QStringLiteral("images"), arr);
    }
    if (!files.isEmpty())
        o.insert(QStringLiteral("files"), files);
    o.insert(QStringLiteral("time"), isoTime.isEmpty()
        ? QDateTime::currentDateTime().toString(Qt::ISODate) : isoTime);
    if (!reasoning.isEmpty())
        o.insert(QStringLiteral("reasoning"), reasoning);
    if (!tools.isEmpty())
        o.insert(QStringLiteral("tools"), tools);
    // T-1024（D-134）：步骤时间线落盘（可选字段；旧读取方忽略未知字段，旧消息无此字段走兜底）。
    if (!steps.isEmpty())
        o.insert(QStringLiteral("steps"), steps);
    m_history.append(o);
    while (m_history.size() > MessageFacade::kMaxMessages)
        m_history.removeAt(0);
    m_sessions->markDirty();
    m_facade->appendRow(o);
}

int ConversationExtension::injectMessageForTest(const QString &role, const QString &content)
{
    const int before = m_history.size();
    appendMessage(role, content);
    return before;
}

void ConversationExtension::truncateHistoryForTest(int length)
{
    while (m_history.size() > length)
        m_history.removeAt(m_history.size() - 1);
    m_sessions->markDirty();
    m_facade->rebuildAllRows();
    m_facade->resetModelToWindow();
    save();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::injectErrorForTest(const QString &msg)
{
    setError(msg);
}

void ConversationExtension::simulateFinishedForTest(const QString &fullText)
{
    m_activeRequest = 999999;
    setBusy(true);
    onFinished(999999, fullText);
}

// T-1022（D-132）：模拟流式中间态（思考标签未闭合的中间态也要能测）。
// 直接写 m_streamingText 并置 busy：QML 的 streamingThinking/streamingAnswer 据此绑定。
void ConversationExtension::simulateStreamingForTest(const QString &text)
{
    m_activeRequest = 999999;
    setBusy(true);
    m_streamingText = text;
    emit streamingChanged();
}

bool ConversationExtension::openExternalLink(const QString &url)
{
    const QString u = url.trimmed();
    if (!isSafeExternalUrl(u)) {
        qWarning().noquote() << "[DeskMate][conversation] 拒绝打开非 http(s) 链接：" << u.left(80);
        return false;
    }
    return QDesktopServices::openUrl(QUrl(u));
}

int ConversationExtension::injectMessageWithFormatForTest(const QString &role, const QString &content,
                                                          const QString &format)
{
    const int before = m_history.size();
    appendMessage(role, content, QStringList(), format);
    return before;
}

int ConversationExtension::injectMessageWithTimeForTest(const QString &role, const QString &content,
                                                        const QString &isoTime)
{
    const int before = m_history.size();
    appendMessageFull(role, content, QStringList(), QString(), isoTime, QString(), QJsonArray());
    return before;
}

void ConversationExtension::simulateToolStepForTest(const QString &name, const QString &args,
                                                    const QString &result, bool ok, int ms)
{
    QJsonObject step;
    step.insert(QStringLiteral("name"), name);
    step.insert(QStringLiteral("args"), clipSummary(args, 200));
    step.insert(QStringLiteral("result"), clipSummary(result, 300));
    step.insert(QStringLiteral("ok"), ok);
    // T-1024（D-134）：同步进有序时间线（带用时 ms）。
    m_toolLoop->appendToolStep(step, ms);
}

void ConversationExtension::injectToolLimitForTest(bool reached)
{
    m_toolLoop->injectToolLimitForTest(reached);
}

void ConversationExtension::setLlmForTest(ILlmClient *llm)
{
    if (m_llm)
        disconnect(m_llm, nullptr, this, nullptr);
    m_llm = llm;
    if (m_llm) {
        connectLlm();
        m_lastError.clear();
        setBusy(false);
        m_activeRequest = 0;
        m_suppressTools = false;
        m_rateLimitUntil = QDateTime();
        m_lastUserText.clear();
        m_skills->resetIntentMemory();
        m_skills->loadLearned();
    }
}

QVariantMap ConversationExtension::searchMessages(const QString &keyword, const QString &fromDate,
                                                  const QString &toDate) const
{
    return m_facade->searchMessages(keyword, fromDate, toDate);
}

int ConversationExtension::revealMessage(int index)
{
    return m_facade->revealMessage(index);
}

int ConversationExtension::loadOlder(int count)
{
    return m_facade->loadOlder(count);
}

void ConversationExtension::clearHistory()
{
    cancel();
    m_history = QJsonArray();
    m_sessions->markDirty();
    m_facade->clearAll();
    clearTurnMeta();
    resetToolLoop();
    save();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::revealFromSearch(int msgIndex)
{
    const int row = m_facade->revealMessage(msgIndex);
    if (row < 0)
        return;
    m_scroll->revealFromSearch(msgIndex, row);
}

void ConversationExtension::wireScroll(QObject *bridge)
{
    m_scroll->setBridge(bridge);
}

} // namespace DeskMate