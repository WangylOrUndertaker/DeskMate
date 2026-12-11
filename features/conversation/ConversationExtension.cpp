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
    refreshApiKeyFlag();
    applyConfigToClient();
    if (m_llm) {
        connect(m_llm, &ILlmClient::deltaReceived, this, &ConversationExtension::onDelta);
        connect(m_llm, &ILlmClient::finished, this, &ConversationExtension::onFinished);
        connect(m_llm, &ILlmClient::failed, this, &ConversationExtension::onFailed);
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
    refreshApiKeyFlag();   // 每次都从凭据管理器重读，避免内存标志与实际不一致

    // 通道选择（T-209 / T-210）：默认始终走内置免费通道；只有用户在设置里主动打开
    // "使用自定义接口"开关、并且自定义配置完整（地址 + 模型 + 密钥）时，才改走自定义接口。
    // 开关关闭时即使本地存有自定义配置也不会使用——"是否使用"只由开关决定。
    LlmConfig cfg;
    const bool useCustom = m_customEnabled && customReady();
    if (useCustom) {
        cfg.baseUrl = m_baseUrlCache;
        cfg.model = m_modelCache;
        cfg.apiKey = *m_creds->get(apiKeyCredKey());
        m_usingDefault = false;
    } else {
        cfg.baseUrl = defaultBaseUrl();
        cfg.model = defaultModel();
        cfg.authOptional = true;     // 免密钥端点：isComplete() 不要求 apiKey
        m_usingDefault = true;
    }
    m_llm->setConfig(cfg);
    emit configChanged();
}

void ConversationExtension::setCustomEnabledRaw(bool enabled)
{
    if (m_customEnabled == enabled)
        return;
    m_customEnabled = enabled;
    save();
}

void ConversationExtension::setCustomEnabled(bool enabled)
{
    setCustomEnabledRaw(enabled);
    applyConfigToClient();
}

// 从文件导入自定义接口配置。只读取、不启用：导入后配置停在"待保存"状态，
// 用户点"保存"才写入，再打开开关才会真正使用。
bool ConversationExtension::importCustomConfig(const QString &path)
{
    m_importError.clear();
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        m_importError = QStringLiteral("没有选择文件");
        emit importResult();
        return false;
    }
    QFile f(trimmed);
    if (!f.open(QIODevice::ReadOnly)) {
        m_importError = QStringLiteral("文件打不开，请确认它还存在、并且没有被其他程序占用");
        emit importResult();
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        m_importError = QStringLiteral("文件内容不是有效的配置（需要 JSON 格式）");
        emit importResult();
        return false;
    }
    const QJsonObject root = doc.object();
    const QString baseUrl = root.value(QStringLiteral("baseUrl")).toString().trimmed();
    const QString model = root.value(QStringLiteral("model")).toString().trimmed();
    const QString apiKey = root.value(QStringLiteral("apiKey")).toString().trimmed();
    if (baseUrl.isEmpty() || model.isEmpty() || apiKey.isEmpty()) {
        m_importError = QStringLiteral("配置不完整：接口地址、模型名称、API Key 三项都必须有");
        emit importResult();
        return false;
    }
    m_baseUrlCache = baseUrl;
    m_modelCache = model;
    m_apiKeySet = true;
    m_customDirty = true;
    m_pendingApiKey = apiKey;
    emit configChanged();
    emit importResult();
    return true;
}

void ConversationExtension::saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey)
{
    // 密钥来源优先级：本次传入的 > 导入所得尚未保存的 > 保持凭据管理器里的原值。
    // 导入流程不经过输入框，如果这里直接清掉待保存的密钥，"导入后点保存"就会丢掉密钥。
    QString keyToStore = apiKey.trimmed();
    if (keyToStore.isEmpty() && m_customDirty)
        keyToStore = m_pendingApiKey;
    if (m_creds && !keyToStore.isEmpty())
        m_creds->set(apiKeyCredKey(), keyToStore);
    // baseUrl / model 存在扩展自己的设置节点里（不侵入 SettingsStore 的接口面；
    // 它们随对话历史一起持久化，语义上属于本扩展的私有状态）
    // 必须同时更新内存缓存：只写文件不更新缓存，会导致"文件是对的、运行时却读到旧值/空值"
    // （曾出现设置页保存后 baseUrl/model 在内存中变空、界面显示走默认通道的回归）。
    m_baseUrlCache = baseUrl.trimmed();
    m_modelCache = model.trimmed();
    m_customDirty = false;
    m_pendingApiKey.clear();
    save();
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
    m_customEnabled = false;

    QFile f(storagePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return;
    const QJsonObject root = doc.object();
    m_baseUrlCache = root.value(QStringLiteral("baseUrl")).toString();
    m_modelCache = root.value(QStringLiteral("model")).toString();
    m_customEnabled = root.value(customEnabledKey()).toBool(false);
    m_history = root.value(QStringLiteral("messages")).toArray();
}

void ConversationExtension::save()
{
    QJsonObject root;
    root.insert(QStringLiteral("baseUrl"), m_baseUrlCache);
    root.insert(QStringLiteral("model"), m_modelCache);
    root.insert(customEnabledKey(), m_customEnabled);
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

QJsonArray ConversationExtension::messagesJson() const
{
    return m_history;
}

// QJsonArray 不能直接作为 ListView 的 model（Qt 会把它当作单个对象），
// 必须转成 QVariantList —— 每个元素是 QVariantMap，QML 里用 modelData.role 访问。
QVariantList ConversationExtension::messages() const
{
    QVariantList list;
    list.reserve(m_history.size());
    for (const QJsonValue &v : m_history) {
        const QJsonObject o = v.toObject();
        QVariantMap item;
        item.insert(QStringLiteral("role"), o.value(QStringLiteral("role")).toString());
        item.insert(QStringLiteral("content"), o.value(QStringLiteral("content")).toString());
        list.append(item);
    }
    return list;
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

    // 飞书查询（REQ-232）：这句话若在问飞书数据，先取数，把**原始数据**作为
    // 额外上下文交给模型组织答案。产品不提供任何工时口径——用户没交代算法时，
    // 模型必须先问，不得自行假设（写进提示，避免它套用通用规则算错还显得很确定）。
    if (m_feishuBridge) {
        QString dataText;
        QString feishuErr;
        const QString cap = m_feishuBridge(trimmed, &dataText, &feishuErr);
        if (!cap.isEmpty()) {
            ChatMessage ctxMsg;
            ctxMsg.role = QStringLiteral("system");
            if (feishuErr.isEmpty()) {
                ctxMsg.content = QStringLiteral(
                    "以下是刚从飞书取回的真实数据（能力：%1），请据此回答用户。\n"
                    "注意：数据只有原始打卡/记录，不含任何计算结果。\n"
                    "如果用户问工时、加班时长这类需要计算的指标，而用户没有说明计算规则"
                    "（例如午休扣多久、周均怎么算），你必须先问清规则再算，"
                    "绝不能自行假设一套规则并给出看起来很确定的数字。\n"
                    "数据：%2").arg(cap, dataText);
            } else {
                // 取数失败（未连接 / 缺权限）：把可操作的原因交给模型转述，
                // 而不是让模型编一个"没有数据"的答案。
                ctxMsg.content = QStringLiteral(
                    "用户想查询飞书数据（能力：%1），但取数失败，原因如下：\n%2\n"
                    "请如实告诉用户这个原因，并给出其中的修复方式（连接或授权），"
                    "不要编造数据，也不要说\"没有数据\"。").arg(cap, feishuErr);
            }
            context.append(ctxMsg);
        }
    }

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

    m_lastContext = context;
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
    save();
    emit messagesChanged();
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
