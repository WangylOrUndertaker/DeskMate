#include "ConversationExtension.h"

#include "integration/ICredentialStore.h"
#include "integration/FeishuDateRange.h"   // T-943：飞书缺日期反问文案（程序直接回复）

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QUuid>
#include <QRegularExpression>
// T-253：粘贴发图需要读剪贴板与转码图片
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QMimeData>
#include <QUrl>

// 2026-12-14：原先这里还有 <windows.h> / <commdlg.h>，只为 pickImageFile() 的
// GetOpenFileNameW 服务。该函数删除后本文件不再调用任何 Win32 API，一并移除。

namespace DeskMate {

namespace {
// 把 ISO 时间转成用户看得懂的相对说法（T-243）。
// 为什么不用绝对时间：用户关心的是"刚才/今天/三天前"，而不是精确到秒的时间戳。
QString prettyTime(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    if (!t.isValid())
        return iso;
    const qint64 secs = t.secsTo(QDateTime::currentDateTime());
    if (secs < 0)
        return t.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    if (secs < 60)
        return QStringLiteral("刚刚");
    if (secs < 3600)
        return QStringLiteral("%1 分钟前").arg(secs / 60);
    if (secs < 86400)
        return QStringLiteral("%1 小时前").arg(secs / 3600);
    if (secs < 86400 * 30)
        return QStringLiteral("%1 天前").arg(secs / 86400);
    return t.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}
} // namespace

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
    loadConnState();
    refreshApiKeyFlag();
    applyConfigToClient();
    if (m_llm) {
        connect(m_llm, &ILlmClient::deltaReceived, this, &ConversationExtension::onDelta);
        connect(m_llm, &ILlmClient::finished, this, &ConversationExtension::onFinished);
        connect(m_llm, &ILlmClient::failed, this, &ConversationExtension::onFailed);
        // T-255：模型回复里带的图片（多模态数组形式）。先攒着，finished 时随消息一起落盘——
        // 边流式边追加消息会让气泡闪烁，且半张图配半句话的中间态没有意义。
        connect(m_llm, &ILlmClient::imageReceived, this,
                [this](int requestId, const QString &path) {
                    if (requestId == m_activeRequest && !path.isEmpty())
                        m_pendingReplyImages.append(path);
                });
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

QString ConversationExtension::invokeTodoBridgeForTest(const QString &text, bool *handledOut)
{
    // 走的是与 sendMessage 内部完全相同的 m_todoBridge 对象。
    // 这一点是这条断言的全部价值：如果这里另写一份逻辑，
    // 那它验的只是"我抄的这一份能跑"，接不接得上根本测不出来。
    if (handledOut) *handledOut = false;
    if (!m_todoBridge)
        return QString();
    const TodoBridgeResult r = m_todoBridge(text);
    if (handledOut) *handledOut = r.handled;
    // created 用前缀编码进返回串，避免再加一个 out 参数——
    // 断言只需要区分"建了"和"只问了"，两者 reply 文案本来就不同。
    return r.created ? QStringLiteral("[created]") + r.reply : r.reply;
}

QString ConversationExtension::invokeTaskQueryBridgeForTest(const QString &text, bool *handledOut)
{
    // T-946：走对话里同一份 m_taskQueryBridge（与 sendMessage 内部一致）。
    if (handledOut) *handledOut = false;
    if (!m_taskQueryBridge)
        return QString();
    const TodoBridgeResult r = m_taskQueryBridge(text);
    if (handledOut) *handledOut = r.handled;
    return r.reply;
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

// T-237（用户 2026-12-11）："拖入密钥这个功能砍掉，只需要手动输入就行"。
// importCustomConfig() 已删除。原先支持"拖 JSON 文件 / 粘贴路径"导入三项配置，
// 但用户只要手动输入，这条路径属于多余界面与代码，留着还会让人以为有第三种配置方式。


void ConversationExtension::saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey)
{
    // T-237：导入流程已删除，密钥只有"手动输入"一个来源。
    // 传入空表示"保持凭据管理器里的原值不变"（设置页的密钥框留空即此语义）。
    const QString keyToStore = apiKey.trimmed();
    if (m_creds && !keyToStore.isEmpty())
        m_creds->set(apiKeyCredKey(), keyToStore);
    // baseUrl / model 存在扩展自己的设置节点里（不侵入 SettingsStore 的接口面；
    // 它们随对话历史一起持久化，语义上属于本扩展的私有状态）
    // 必须同时更新内存缓存：只写文件不更新缓存，会导致"文件是对的、运行时却读到旧值/空值"
    // （曾出现设置页保存后 baseUrl/model 在内存中变空、界面显示走默认通道的回归）。
    m_baseUrlCache = baseUrl.trimmed();
    m_modelCache = model.trimmed();
    save();
    applyConfigToClient();
}

void ConversationExtension::clearApiKey()
{
    if (m_creds)
        m_creds->remove(apiKeyCredKey());
    applyConfigToClient();
}

// ---- 模型连通性自检（T-243）----

QString ConversationExtension::connStatePath()
{
    return QDir::homePath() + QStringLiteral("/.workbuddy/pet-conn-state.json");
}

void ConversationExtension::loadConnState()
{
    QFile f(connStatePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_lastModelOkAt = o.value(QStringLiteral("lastModelOkAt")).toString();
    m_lastModelFailReason = o.value(QStringLiteral("lastModelFailReason")).toString();
}

void ConversationExtension::saveConnState()
{
    QJsonObject o;
    o.insert(QStringLiteral("lastModelOkAt"), m_lastModelOkAt);
    o.insert(QStringLiteral("lastModelFailReason"), m_lastModelFailReason);
    QDir().mkpath(QFileInfo(connStatePath()).absolutePath());
    QSaveFile out(connStatePath());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    out.commit();
}

QString ConversationExtension::connCheckText() const
{
    if (m_connChecking)
        return QStringLiteral("正在检查…");
    if (!m_lastModelFailReason.isEmpty()) {
        // 有失败原因时，如果同时也成功过，把时间一起给出来——用户才能判断
        // 是"一直没好过"还是"好过但现在坏了"。
        if (!m_lastModelOkAt.isEmpty())
            return QStringLiteral("上次失败：%1（此前成功过：%2）")
                .arg(m_lastModelFailReason, prettyTime(m_lastModelOkAt));
        return QStringLiteral("上次失败：%1").arg(m_lastModelFailReason);
    }
    if (!m_lastModelOkAt.isEmpty())
        return QStringLiteral("上次连接成功：%1").arg(prettyTime(m_lastModelOkAt));
    return QStringLiteral("还没检查过");
}

void ConversationExtension::checkModelConnection()
{
    if (m_connChecking)
        return;
    if (!m_llm || !m_llm->isConfigured()) {
        m_lastModelFailReason = QStringLiteral(
            "接口配置不完整：请在设置里填写接口地址、模型名与密钥");
        emit connCheckChanged();
        saveConnState();
        return;
    }

    m_connChecking = true;
    emit connCheckChanged();

    // 最小请求：只让它回一个字。目的是"验证链路通不通"，不是拿回答。
    QList<ChatMessage> probe;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = QStringLiteral("这是一次连通性检查，请只回复一个字：好");
    probe.append(sys);
    ChatMessage user;
    user.role = QStringLiteral("user");
    user.content = QStringLiteral("在吗");
    probe.append(user);

    m_connCheckRequestId = m_llm->chat(probe);
    if (m_connCheckRequestId == 0) {
        m_connChecking = false;
        m_lastModelFailReason = QStringLiteral("请求未能发出，请检查接口地址");
        emit connCheckChanged();
        saveConnState();
    }
}

void ConversationExtension::restoreModelConnectionOnStartup()
{
    // 走内置免费通道时直接返回（T-249）。
    //
    // 为什么用 `m_usingDefault` 而不是 `m_llm->isConfigured()`（这里踩过一次）：
    // 内置通道的 `LlmConfig.authOptional = true`，`isComplete()` 对它是**恒真**的，
    // 于是 `isConfigured()` 对"从没配置过任何人"的首次安装用户也返回 true ——
    // 拿它当"配过没有"的判据等于没判：保护形同虚设，启动时照样真发一次请求，
    // 失败还会把"模型连接失败"落盘，用户开机第一眼看到红字。
    //
    // `m_usingDefault` 才真正回答"用户自己配过并且正在用吗"：它只在
    // `m_customEnabled && customReady()`（地址+模型+密钥齐全且开关打开）时才是 false，
    // 见 applyConfigToClient()。免费通道是内置的、不是用户配的，它通不通属于
    // "用户点开设置页主动查"或"发消息时才知道"的事，不该在开机时替用户判断。
    if (!m_llm || m_usingDefault)
        return;

    // 用户自己配了 → 真发一次最小请求确认还通不通。
    // 走 checkModelConnection() 而不是另写一套：它已经把"配置齐 ≠ 能用"
    // 这件事处理好了（密钥过期/地址错/模型名不存在都只有真请求才知道），
    // 重复实现只会让两处慢慢分叉。
    checkModelConnection();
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
        // T-240：把图片路径交给 QML 渲染缩略图。
        // QML 侧用 file:// 前缀交给 Image 直接读本地文件，不需要额外接口。
        QStringList imgs;
        const QJsonArray arr = o.value(QStringLiteral("images")).toArray();
        for (const QJsonValue &iv : arr) {
            const QString p = iv.toString();
            if (!p.isEmpty())
                imgs.append(p);
        }
        item.insert(QStringLiteral("images"), imgs);
        list.append(item);
    }
    return list;
}

bool ConversationExtension::supportsImages() const
{
    // T-240：免费通道实测不支持图片输入（服务端明确返回
    // "This model does not support image input"），所以按通道判定。
    // 自定义通道不做进一步探测：不同厂商的多模态能力差异大，且探测一次要多花一次请求；
    // 这里只保证"免费通道一定说不支持"，自定义通道交给服务端如实报错。
    return !usingDefault();
}

QString ConversationExtension::saveClipboardImage()
{
    // T-253：粘贴发图。用户原话："减少按钮，比如发送图片按钮完全不需要，通过粘贴就行"。
    //
    // 只做一件事：把剪贴板里的 QImage 落成临时 PNG，返回路径。
    // **不做通道能力判断**——那是 sendMessageWithImages() 的职责，且必须留在发送时判，
    // 否则用户在免费通道下粘贴、等到发送才被告知不支持，图已经进了待发列表，
    // 体验上像"发出去失败了"。QML 侧在调用本方法前先查 supportsImages() 更好，
    // 但真正的拦截仍由发送路径兜住（判据只有一处，不重复实现）。
    //
    // 走 QImage 而不是直接取 mimeData 的 url 列表：截图（QQ/微信/Snipping Tool）
    // 放进剪贴板的是位图数据，没有文件路径；从资源管理器复制的图片才有 URL。
    // 两种都要支持，所以先试 URL（保真、不重编码），再退回位图。
    const QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return QString();

    const QMimeData *mime = clip->mimeData();
    if (!mime)
        return QString();

    // 路径 1：剪贴板里是文件（资源管理器 Ctrl+C 复制了一张图）
    if (mime->hasUrls()) {
        for (const QUrl &u : mime->urls()) {
            if (!u.isLocalFile())
                continue;
            const QString local = u.toLocalFile();
            QFileInfo fi(local);
            if (!fi.exists() || !fi.isFile())
                continue;
            const QString suffix = fi.suffix().toLower();
            static const QStringList kImageSuffix = {
                QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")
            };
            if (!kImageSuffix.contains(suffix))
                continue;
            if (fi.size() > kMaxImageBytes) {
                m_lastError = QStringLiteral("图片太大（%1 MB），请使用 %2 MB 以内的图片")
                                  .arg(fi.size() / 1024 / 1024)
                                  .arg(kMaxImageBytes / 1024 / 1024);
                emit errorChanged();
                return QString();
            }
            // 直接用原路径，不复制——省一次落盘，且用户机器上不留垃圾
            return fi.absoluteFilePath();
        }
    }

    // 路径 2：剪贴板里是位图（截图工具）。落成临时 PNG，由程序负责清理。
    if (!clip->mimeData()->hasImage())
        return QString();

    const QImage img = clip->image();
    if (img.isNull())
        return QString();

    // 超大截图先限制到合理边长再算体积：4K 截图直接转 PNG 常常 15MB+，
    // 而多数模型对长边超过 2048 的图也会自己缩，传原图纯属浪费往返时间。
    QImage scaled = img;
    const int kMaxSide = 2048;
    if (img.width() > kMaxSide || img.height() > kMaxSide)
        scaled = img.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    // 临时目录：与对话图片同源，便于统一清理（QDir::temp 下固定子目录）
    QDir tmpDir(QDir::temp().filePath(QStringLiteral("DeskMate")));
    if (!tmpDir.exists() && !tmpDir.mkpath(QStringLiteral("."))) {
        m_lastError = QStringLiteral("无法创建临时目录，粘贴图片失败");
        emit errorChanged();
        return QString();
    }

    const QString path = tmpDir.filePath(
        QStringLiteral("paste-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));

    QImageWriter writer(path, "png");
    if (!writer.write(scaled)) {
        m_lastError = QStringLiteral("粘贴的图片保存失败：%1").arg(writer.errorString());
        emit errorChanged();
        return QString();
    }

    const QFileInfo out(path);
    if (out.size() > kMaxImageBytes) {
        QFile::remove(path);
        m_lastError = QStringLiteral("粘贴的图片太大（%1 MB），请使用 %2 MB 以内的图片")
                          .arg(out.size() / 1024 / 1024)
                          .arg(kMaxImageBytes / 1024 / 1024);
        emit errorChanged();
        return QString();
    }

    m_lastError.clear();
    emit errorChanged();
    return path;
}

// T-967：剪贴板里是否有可用图片——只判断，不落盘、不碰 lastError。
//
// 判据与 saveClipboardImage() 的入参判断保持一致（URL 列表里的图片文件 / 位图），
// 但**不校验体积**：这里的用途是"决定 Ctrl+V 该走贴图还是走文字"，
// 体积超限该由 saveClipboardImage() 报错，不该让 QML 误以为"没图"而把
// 一张超大截图当文字粘进输入框。
bool ConversationExtension::clipboardHasImage() const
{
    const QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return false;
    const QMimeData *mime = clip->mimeData();
    if (!mime)
        return false;

    if (mime->hasImage())
        return true;

    if (mime->hasUrls()) {
        static const QStringList kImageSuffix = {
            QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
            QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")
        };
        for (const QUrl &u : mime->urls()) {
            if (!u.isLocalFile())
                continue;
            const QFileInfo fi(u.toLocalFile());
            if (fi.exists() && fi.isFile() && kImageSuffix.contains(fi.suffix().toLower()))
                return true;
        }
    }
    return false;
}

// T-967：写文本到系统剪贴板。QML 侧不能直接碰剪贴板（铁律 4 / R8）。
void ConversationExtension::copyTextToClipboard(const QString &text)
{
    if (text.isEmpty())
        return;
    if (QClipboard *clip = QGuiApplication::clipboard())
        clip->setText(text, QClipboard::Clipboard);
}

// T-967：复制第 index 条消息全文。
//
// 直接读 m_history 而不是复用 messages()：后者每次构造整个 QVariantList，
// 只为取一条太浪费，且它的 images 过滤逻辑与"复制文本"无关。
bool ConversationExtension::copyMessageToClipboard(int index)
{
    if (index < 0 || index >= m_history.size())
        return false;
    const QString content =
        m_history.at(index).toObject().value(QStringLiteral("content")).toString();
    if (content.isEmpty())
        return false;
    if (QClipboard *clip = QGuiApplication::clipboard())
        clip->setText(content, QClipboard::Clipboard);
    return true;
}

// ---- 对话 ----

void ConversationExtension::openPanel()
{
    ++m_panelRequestCount;
    emit panelRequested();
}

bool ConversationExtension::sendMessage(const QString &text)
{
    return sendMessageWithImages(text, QStringList());
}

// T-240：带图片发送。
//
// 关键设计取舍——**发图前先判断通道能力，不要等模型报错**：
// 实测内置免费通道（text.pollinations.ai）对图片输入返回
//   {"error":{"message":"This model does not support image input"}}
// 如果放任请求发出去，用户会看到一句英文报错、且已经消耗一次往返。
// 所以这里在发送前拦截，给出明确中文原因和可操作建议（换成支持图片的接口）。
// 这不是"假装支持"，而是如实告知能力边界——产品不能承诺做不到的事。
bool ConversationExtension::sendMessageWithImages(const QString &text, const QStringList &imagePaths)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() && imagePaths.isEmpty())
        return false;
    if (m_busy)
        return false;

    // 待办（T-276 / D-56）：**放在 AI 配置检查之前**，这是有意的。
    //
    // 用户原话：「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做」，
    // 以及最初那句「我让他设置提醒，这个功能很不智能，是不是目前只使用 ai 交互很笨」。
    // 建待办是**纯本地词表匹配 + 本地存储**，不需要任何 AI 服务。
    // 如果放在 isConfigured() 之后，用户没配接口时连"提醒我明天九点交周报"都用不了——
    // 而这恰恰是最基础、最应该离线可用的功能。
    //
    // 处理结果**直接显示给用户**，不交给模型转述：
    // 这是"做了什么"（已建成/需要你补充），不是"知道什么"。
    // 让模型转述就有编造空间，而用户最痛的失败正是"它说已经设好了，到点没反应"。
    // 任务查询桥（T-946）：放在待办桥之前——「我有什么任务」不含待办动作词，
    // 但要先于模型拦截（否则模型拿不到任务数据会编造）。程序直接列真实任务。
    if (m_taskQueryBridge && !trimmed.isEmpty()) {
        const TodoBridgeResult tq = m_taskQueryBridge(trimmed);
        if (tq.handled) {
            appendMessage(QStringLiteral("user"), trimmed, QStringList());
            appendMessage(QStringLiteral("assistant"), tq.reply, QStringList());
            save();
            emit streamingChanged();
            emit messagesChanged();
            return true;
        }
    }

    if (m_todoBridge && !trimmed.isEmpty()) {
        const TodoBridgeResult r = m_todoBridge(trimmed);
        if (r.handled) {
            // 用户这句话 + 系统处理结果都进历史，保持对话连续性
            // （用户后面问"刚才那个是什么时候"时，模型才看得到上下文）。
            appendMessage(QStringLiteral("user"), trimmed, QStringList());
            appendMessage(QStringLiteral("assistant"), r.reply, QStringList());
            save();
            // 用系统消息的方式也会让 QML 刷新；这里复用一个不存在的请求 id，
            // 让流式状态整体走"已完成"路径，避免界面停在"正在输入"。
            emit streamingChanged();
            emit messagesChanged();
            return true;
        }
    }

    // 顺序有讲究（T-240 真机验证发现）：**先判通道能力，再判文件本身**。
    // 反过来时，免费通道下若图片路径有问题，用户看到的是"图片不存在"，
    // 而他真正需要知道的是"这个通道根本不支持图片"——先修哪一头完全不同。
    // 免费通道实测返回 "This model does not support image input"。
    if (!imagePaths.isEmpty() && usingDefault()) {
        m_lastError = QStringLiteral(
            "当前用的是内置免费通道，它不支持图片输入。"
            "要发图片请在设置里改成支持图片的接口（例如你自己的多模态模型地址）。");
        emit errorChanged();
        return false;
    }

    // 只保留真实存在且体积合理的图片，避免发出一堆读不到/超大的路径
    QStringList validImages;
    for (const QString &p : imagePaths) {
        QFileInfo fi(p);
        if (!fi.exists() || !fi.isFile()) {
            // T-240 真机验证发现的问题：原先"读不到就跳过"，结果用户以为发了图，
            // 实际模型只收到文字——这种"静默降级"比直接报错更糟。
            // 现在明确拒绝并说是哪张路径有问题。
            m_lastError = QStringLiteral("图片不存在或无法读取：%1").arg(p);
            emit errorChanged();
            return false;
        }
        if (fi.size() > kMaxImageBytes) {
            m_lastError = QStringLiteral("图片太大（%1 MB），请选择 %2 MB 以内的图片")
                              .arg(fi.size() / 1024 / 1024)
                              .arg(kMaxImageBytes / 1024 / 1024);
            emit errorChanged();
            return false;
        }
        validImages.append(fi.absoluteFilePath());
    }

    if (!m_enabled || !m_llm || !m_llm->isConfigured()) {
        m_lastError = QStringLiteral("尚未配置 AI 接口：请在设置里填写接口地址、密钥与模型名");
        emit errorChanged();
        return false;
    }

    m_lastError.clear();
    emit errorChanged();

    // 只有图片没有文字时给一句占位文本：多数模型要求 content 非空
    const QString userText = trimmed.isEmpty() ? QStringLiteral("看看这张图片") : trimmed;
    appendMessage(QStringLiteral("user"), userText, validImages);
    save();

    // 上下文：system 提示 + 最近 kContextMessages 条历史
    QList<ChatMessage> context;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = QStringLiteral("你是 DeskMate，一个常驻用户桌面的办公助手。回答简洁、友好，用中文。");
    // T-243：明确告诉模型"你这边接了飞书"。不写这句时，用户问"飞书连上了吗"，
    // 模型按自己的通用知识回答"我是一个语言模型，没有接入飞书的能力"——
    // 这句话是它编的，但用户会当成官方答复。能力边界必须由程序告知，不能让模型猜。
    if (m_feishuBridge)
        sys.content += QStringLiteral(
            "你已接入飞书（可查考勤打卡、待办、日历），"
            "相关数据或状态会作为上下文提供给你。"
            "不要声称自己不能接入飞书或让用户去别的 App 操作。");
    context.append(sys);

    // 飞书查询（REQ-232）：这句话若在问飞书数据，先取数，把**原始数据**作为
    // 额外上下文交给模型组织答案。产品不提供任何工时口径——用户没交代算法时，
    // 模型必须先问，不得自行假设（写进提示，避免它套用通用规则算错还显得很确定）。
    if (m_feishuBridge) {
        QString dataText;
        QString feishuErr;
        const QString cap = m_feishuBridge(trimmed, &dataText, &feishuErr);
        if (!cap.isEmpty()) {
            // T-943 / D-79：缺日期反问是**程序给出的确定事实**（"想查哪几天？"），
            // 不是取数失败、也不是要模型组织的答案——直接回复用户，不走模型。
            // 与待办桥同一原则：程序能确定的事不让模型转述（防编造/防慢/防离线不可用）。
            if (feishuErr == feishuDateClarification()) {
                appendMessage(QStringLiteral("user"), trimmed, validImages);
                appendMessage(QStringLiteral("assistant"), feishuErr, QStringList());
                save();
                emit streamingChanged();
                emit messagesChanged();
                return true;
            }
            ChatMessage ctxMsg;
            ctxMsg.role = QStringLiteral("system");
            if (cap == QLatin1String("status")) {
                // 连接状态询问（T-243）：这段是程序给出的**确定事实**，不是模型推测。
                // 必须明确告诉模型"这是真实状态、照实转述"，否则它容易拿自己的
                // 通用知识覆盖掉（用户实测就遇到过模型回"我本身不支持接入飞书"）。
                ctxMsg.content = QStringLiteral(
                    "用户在问飞书连接状态。以下是程序刚查到的**真实状态**，"
                    "请照实转述给用户，不要加入你自己的推测，"
                    "也不要说自己\"没有接入飞书的能力\"——DeskMate确实有飞书能力，"
                    "状态如下：\n%1").arg(dataText);
            } else if (feishuErr.isEmpty()) {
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
        // T-240：历史里的图片也要带上，否则用户"接着刚才那张图再问"时模型看不见图。
        // 只带 user 消息的图；assistant 不会产图。
        if (m.role == QLatin1String("user")) {
            const QJsonArray imgs = o.value(QStringLiteral("images")).toArray();
            for (const QJsonValue &v : imgs) {
                const QString p = v.toString();
                if (!p.isEmpty())
                    m.imagePaths.append(p);
            }
        }
        if ((m.role == QLatin1String("user") || m.role == QLatin1String("assistant"))
            && (!m.content.isEmpty() || m.hasImages()))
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
        appendMessage(QStringLiteral("assistant"), m_streamingText, m_pendingReplyImages);
        save();
    }
    m_streamingText.clear();
    m_pendingReplyImages.clear();   // T-255：取消后必须清，否则图会挂到下一轮回复上
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    emit streamingChanged();
}

void ConversationExtension::onDelta(int requestId, const QString &text)
{
    if (requestId == m_connCheckRequestId)
        return;   // 自检请求的流式增量不进对话气泡
    if (requestId != m_activeRequest)
        return;
    m_streamingText += text;
    emit streamingChanged();
}

void ConversationExtension::onFinished(int requestId, const QString &fullText)
{
    // 自检请求：只记结果，不写进对话历史、不触发宠物情绪。
    if (requestId == m_connCheckRequestId) {
        m_connCheckRequestId = 0;
        m_connChecking = false;
        if (fullText.trimmed().isEmpty()) {
            // 链路通了但一个字都没回：多半是被服务端限流或模型拒答，
            // 不能因此说"连接成功"——用户拿去对话一样是空的。
            m_lastModelFailReason = QStringLiteral("接口能连通，但模型没有返回内容");
        } else {
            m_lastModelOkAt = QDateTime::currentDateTime().toString(Qt::ISODate);
            m_lastModelFailReason.clear();
        }
        saveConnState();
        emit connCheckChanged();
        return;
    }

    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    m_busy = false;
    // T-924：**空回复不入库**。
    //   历史 bug：这里无条件 appendMessage，而客户端在"只收到 reasoning 没有 content"
    //   时会正常 emit finished(id, "")，于是历史里多出一条 content="" 的 assistant。
    //   界面渲染出来是个空气泡，用户以为"对面没回"；更要命的是下一轮请求会把
    //   这条空 assistant 当上下文发出去（见 buildContext 的过滤只判 isEmpty 才跳，
    //   但历史文件里已经存脏了）。客户端侧虽已改成对空正文报 failed，
    //   这里再加一道闸：任何来源的空回复都不写进历史。
    if (fullText.trimmed().isEmpty()) {
        m_pendingReplyImages.clear();
        m_lastError = QStringLiteral("模型没有返回内容，请稍后重试或换个模型");
        emit busyChanged();
        emit streamingChanged();
        emit errorChanged();
        return;
    }
    // T-255：把这一轮收到的图片挂到 assistant 消息上。
    // 用成员列表而不是从 fullText 里挖——图片是流式过程中由 imageReceived 单独收下的，
    // 落盘时机与文字无关（图可能先到）。
    appendMessage(QStringLiteral("assistant"), fullText, m_pendingReplyImages);
    m_pendingReplyImages.clear();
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
    if (requestId == m_connCheckRequestId) {
        m_connCheckRequestId = 0;
        m_connChecking = false;
        m_lastModelFailReason = message;
        saveConnState();
        emit connCheckChanged();
        return;
    }
    if (requestId != m_activeRequest)
        return;
    m_activeRequest = 0;

    m_streamingText.clear();
    // T-255：失败时图片也不该留下——这条回复根本没成，图挂上去等于凭空多一张来源不明的图
    m_pendingReplyImages.clear();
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

QString ConversationExtension::renderMessageBody(const QString &raw) const
{
    // 见头文件里的安全契约。三个步骤的顺序不可调换：
    //   转义 → 换行 → 链接。若先插 <a> 再转义，标签自己会被转义成文字；
    //   若先转义再换行没问题，但换行必须在链接之前，否则 URL 里若含 \n 会被误插 <br>。
    QString s = raw;

    // 1) 转义（& 必须第一个，否则会把后面 &lt; 的 & 再转一次）
    s.replace(QLatin1Char('&'), QLatin1String("&amp;"));
    s.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    s.replace(QLatin1Char('>'), QLatin1String("&gt;"));

    // 2) 换行 → <br>。StyledText 是富文本排版，裸 \n 会被当普通空白折叠。
    s.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    s.replace(QLatin1Char('\n'), QLatin1String("<br>"));

    // 3) 链接。只认 http(s)：模型被诱导输出 file:///C:/... 时不能变成可点链接，
    //    否则等于给模型一个"让用户点开本地文件"的能力。
    static const QRegularExpression urlRe(
        QStringLiteral("\\b(https?://[^\\s<>\"'&]+)"));
    QString out;
    out.reserve(s.size() + 32);
    int last = 0;
    auto it = urlRe.globalMatch(s);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += s.mid(last, m.capturedStart() - last);
        QString url = m.captured(1);
        // 句末标点不吞进链接："看这里 https://x.com。" 的句号留作正文。
        // **必须包含中文标点**：模型用中文回答，句末是"。"而不是"."，
        // 只剥 ASCII 会把句号粘进 href，链接直接打不开（E23 负向验证抓到的）。
        while (!url.isEmpty()
               && QStringLiteral(".,;:!?)]}。，；：！？、）】》\"'").contains(url.back()))
            url.chop(1);
        out += QStringLiteral("<a href=\"%1\">%1</a>").arg(url);
        // 被切掉的标点原样补回
        out += m.captured(1).mid(url.size());
        last = m.capturedEnd();
    }
    out += s.mid(last);
    return out;
}

void ConversationExtension::appendMessage(const QString &role, const QString &content)
{
    appendMessage(role, content, QStringList());
}

void ConversationExtension::appendMessage(const QString &role, const QString &content,
                                          const QStringList &imagePaths)
{
    QJsonObject o;
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("content"), content);
    if (!imagePaths.isEmpty()) {
        // 只存路径不存 base64：图片可能几 MB，存进来会让对话历史文件膨胀、
        // 且每次请求都重新序列化。渲染时按路径直接读缩略图。
        QJsonArray arr;
        for (const QString &p : imagePaths)
            arr.append(p);
        o.insert(QStringLiteral("images"), arr);
    }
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

} // namespace DeskMate
