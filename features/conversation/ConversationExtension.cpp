#include "ConversationExtension.h"

#include "integration/ICredentialStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QUuid>

namespace SpiritPet {

ConversationExtension::ConversationExtension(ILlmClient *llm, ICredentialStore *creds, QObject *parent)
    : QObject(parent)
    , m_llm(llm)
    , m_creds(creds)
{
}

ConversationExtension::~ConversationExtension()
{
    // shutdown() 已由 ExtensionManager 在内核对象销毁前调用；此处指针已为空，安全
    setEnabled(false);
}

QString ConversationExtension::storagePath()
{
    return QDir::homePath() + QStringLiteral("/.workbuddy/pet-conversation.json");
}

FeatureManifest ConversationExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("conversation");
    m.name = QStringLiteral("AI 对话");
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
    applyConfigToClient();
    if (m_llm) {
        connect(m_llm, &ILlmClient::deltaReceived, this, &ConversationExtension::onDelta);
        connect(m_llm, &ILlmClient::finished, this, &ConversationExtension::onFinished);
        connect(m_llm, &ILlmClient::failed, this, &ConversationExtension::onFailed);
    }
    if (m_creds) {
        const auto key = m_creds->get(apiKeyCredKey());
        m_apiKeySet = key.has_value() && !key->isEmpty();
    }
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
}

void ConversationExtension::setMoodTrigger(MoodTrigger trigger)
{
    m_moodTrigger = std::move(trigger);
}

// ---- 配置 ----

void ConversationExtension::applyConfigToClient()
{
    if (!m_llm || !m_creds)
        return;
    LlmConfig cfg;
    cfg.baseUrl = apiBaseUrl();
    cfg.model = apiModel();
    const auto key = m_creds->get(apiKeyCredKey());
    cfg.apiKey = key.value_or(QString());
    m_apiKeySet = !cfg.apiKey.isEmpty();
    m_llm->setConfig(cfg);
    emit configChanged();
}

void ConversationExtension::saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey)
{
    if (m_creds && !apiKey.isEmpty())
        m_creds->set(apiKeyCredKey(), apiKey.trimmed());
    // baseUrl / model 存在扩展自己的设置节点里（不侵入 SettingsStore 的接口面；
    // 它们随对话历史一起持久化，语义上属于本扩展的私有状态）
    QJsonObject root;
    {
        QFile f(storagePath());
        if (f.open(QIODevice::ReadOnly))
            root = QJsonDocument::fromJson(f.readAll()).object();
    }
    root.insert(QStringLiteral("baseUrl"), baseUrl.trimmed());
    root.insert(QStringLiteral("model"), model.trimmed());
    root.insert(QStringLiteral("messages"), m_history);
    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile out(storagePath());
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        out.commit();
    }
    applyConfigToClient();
}

void ConversationExtension::clearApiKey()
{
    if (m_creds)
        m_creds->remove(apiKeyCredKey());
    applyConfigToClient();
}

void ConversationExtension::load()
{
    m_history = QJsonArray();
    m_baseUrlCache.clear();
    m_modelCache.clear();

    QFile f(storagePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return;
    const QJsonObject root = doc.object();
    m_baseUrlCache = root.value(QStringLiteral("baseUrl")).toString();
    m_modelCache = root.value(QStringLiteral("model")).toString();
    m_history = root.value(QStringLiteral("messages")).toArray();
}

void ConversationExtension::save()
{
    QJsonObject root;
    root.insert(QStringLiteral("baseUrl"), m_baseUrlCache);
    root.insert(QStringLiteral("model"), m_modelCache);
    root.insert(QStringLiteral("messages"), m_history);
    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile out(storagePath());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.commit();
}

QString ConversationExtension::apiBaseUrl() const
{
    return m_baseUrlCache;
}

QString ConversationExtension::apiModel() const
{
    return m_modelCache;
}

bool ConversationExtension::apiKeySet() const
{
    return m_apiKeySet;
}

bool ConversationExtension::configured() const
{
    return m_enabled && m_llm && m_llm->isConfigured();
}

QJsonArray ConversationExtension::messages() const
{
    return m_history;
}

// ---- 对话 ----

void ConversationExtension::openPanel()
{
    ++m_panelRequestCount;
    emit panelRequested();
}

bool ConversationExtension::sendMessage(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || m_busy)
        return false;
    if (!m_enabled || !m_llm || !m_llm->isConfigured()) {
        m_lastError = QStringLiteral("尚未配置 AI 接口：请在设置里填写接口地址、密钥与模型名");
        emit errorChanged();
        return false;
    }

    m_lastError.clear();
    emit errorChanged();

    appendMessage(QStringLiteral("user"), trimmed);
    save();

    // 上下文：system 提示 + 最近 kContextMessages 条历史
    QList<ChatMessage> context;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = QStringLiteral("你是灵宠，一只住在用户桌面上的办公助手。回答简洁、友好，用中文。");
    context.append(sys);
    const int maxContext = 20;
    const int start = qMax(0, m_history.size() - maxContext);
    for (int i = start; i < m_history.size(); ++i) {
        const QJsonObject o = m_history.at(i).toObject();
        ChatMessage m;
        m.role = o.value(QStringLiteral("role")).toString();
        m.content = o.value(QStringLiteral("content")).toString();
        if ((m.role == QLatin1String("user") || m.role == QLatin1String("assistant")) && !m.content.isEmpty())
            context.append(m);
    }

    m_streamingText.clear();
    m_busy = true;
    emit busyChanged();
    emit streamingChanged();

    m_activeRequest = m_llm->chat(context);
    if (m_activeRequest == 0) {
        m_busy = false;
        emit busyChanged();
        m_lastError = QStringLiteral("请求未能发出，请检查接口配置");
        emit errorChanged();
        return false;
    }
    return true;
}

void ConversationExtension::cancel()
{
    if (m_activeRequest > 0 && m_llm)
        m_llm->cancel();
    m_activeRequest = 0;
    if (!m_streamingText.isEmpty()) {
        // 已生成的部分内容落为一条 assistant 消息，不丢弃
        appendMessage(QStringLiteral("assistant"), m_streamingText);
        save();
    }
    m_streamingText.clear();
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    emit streamingChanged();
}

void ConversationExtension::onDelta(int requestId, const QString &text)
{
    if (requestId != m_activeRequest)
        return;
    m_streamingText += text;
    emit streamingChanged();
}

void ConversationExtension::onFinished(int requestId, const QString &fullText)
{
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    m_busy = false;
    appendMessage(QStringLiteral("assistant"), fullText);
    save();
    emit busyChanged();
    emit streamingChanged();

    // 情绪联动：按回复内容触发宠物动画
    if (m_moodTrigger) {
        const QString mood = detectMood(fullText);
        if (!mood.isEmpty())
            m_moodTrigger(mood);
    }
}

void ConversationExtension::onFailed(int requestId, const QString &message)
{
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    m_busy = false;
    m_lastError = message;
    emit busyChanged();
    emit streamingChanged();
    emit errorChanged();
    if (m_moodTrigger)
        m_moodTrigger(QStringLiteral("confused"));
}

void ConversationExtension::appendMessage(const QString &role, const QString &content)
{
    QJsonObject o;
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("content"), content);
    m_history.append(o);
    while (m_history.size() > kMaxMessages)
        m_history.removeAt(0);
    emit messagesChanged();
}

void ConversationExtension::clearHistory()
{
    cancel();
    m_history = QJsonArray();
    save();
    emit messagesChanged();
}

QString ConversationExtension::detectMood(const QString &reply) const
{
    // 极简情绪判定：关键词表。只是让宠物"有反应"，不是严谨的情感分析。
    static const QStringList negative = {
        QStringLiteral("抱歉"), QStringLiteral("对不起"), QStringLiteral("无法"), QStringLiteral("不能"),
        QStringLiteral("失败"), QStringLiteral("错误"), QStringLiteral("遗憾"), QStringLiteral("不好意思"),
    };
    static const QStringList positive = {
        QStringLiteral("好的"), QStringLiteral("没问题"), QStringLiteral("完成"), QStringLiteral("恭喜"),
        QStringLiteral("太棒"), QStringLiteral("高兴"), QStringLiteral("欢迎"), QStringLiteral("可以"),
    };
    for (const QString &k : negative)
        if (reply.contains(k))
            return QStringLiteral("confused");
    for (const QString &k : positive)
        if (reply.contains(k))
            return QStringLiteral("happy");
    return QString();
}

} // namespace SpiritPet
