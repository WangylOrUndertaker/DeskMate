#include "ConversationExtension.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"   // T-999：日期分隔（今天/昨天）走文案表
#include <QCryptographicHash>
#include <algorithm>

#include "platform/DataPaths.h"   // D-111：运行时文件一律进保存根
#include "integration/ICredentialStore.h"
#include "integration/FeishuDateRange.h"   // T-943：飞书缺日期反问文案（程序直接回复）
#include "features/todo/TodoIntent.h"      // D-92：/提醒 本地解析（与待办页同一解析器）

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QRegularExpression>
// T-996（D-113）：外链点击走系统浏览器（先过 isSafeExternalUrl 白名单）
#include <QDesktopServices>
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
        return Text::Conv::kJustNow;
    if (secs < 3600)
        return Text::Conv::kMinutesAgo.arg(secs / 60);
    if (secs < 86400)
        return Text::Conv::kHoursAgo.arg(secs / 3600);
    if (secs < 86400 * 30)
        return Text::Conv::kDaysAgo.arg(secs / 86400);
    return t.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

// T-999（D-116）：日期分隔行文案——今天/昨天走文案表，其余按日期格式化。
QString dateGroupLabel(const QDate &d)
{
    const QDate today = QDate::currentDate();
    if (d == today)
        return TextBridge::t("#000442");   // 今天
    if (d == today.addDays(-1))
        return TextBridge::t("#000460");   // 昨天
    if (d.year() == today.year())
        return d.toString(QStringLiteral("M月d日"));
    return d.toString(QStringLiteral("yyyy年M月d日"));
}

// T-1000（D-119）：消息时间角标——与日期分隔行同一规则（今天只给时间；昨天带「昨天」；
// 同年更早「M月d日 HH:mm」；跨年「yyyy年M月d日 HH:mm」）。
QString timeBadgeLabel(const QDateTime &local)
{
    const QDate today = QDate::currentDate();
    const QDate d = local.date();
    const QString hm = local.toString(QStringLiteral("HH:mm"));
    if (d == today)
        return hm;
    if (d == today.addDays(-1))
        return TextBridge::t("#000460") + QLatin1Char(' ') + hm;
    if (d.year() == today.year())
        return d.toString(QStringLiteral("M月d日")) + QLatin1Char(' ') + hm;
    return d.toString(QStringLiteral("yyyy年M月d日")) + QLatin1Char(' ') + hm;
}

// T-1000（D-119）：拖入/粘贴附件分类（纯按扩展名 + 存在性，不读内容）。
// kind: image | text | folder | doc | binary | missing；error 非空表示该项不可加入待发。
const QStringList &imageExts()
{
    static const QStringList k = {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                  QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")};
    return k;
}
const QStringList &docExts()
{
    static const QStringList k = {QStringLiteral("docx"), QStringLiteral("doc"), QStringLiteral("xlsx"),
                                  QStringLiteral("xls"), QStringLiteral("pptx"), QStringLiteral("ppt"),
                                  QStringLiteral("pdf")};
    return k;
}
const QStringList &binaryExts()
{
    static const QStringList k = {QStringLiteral("zip"), QStringLiteral("rar"), QStringLiteral("7z"),
                                  QStringLiteral("gz"), QStringLiteral("tar"), QStringLiteral("exe"),
                                  QStringLiteral("dll"), QStringLiteral("msi"), QStringLiteral("bin"),
                                  QStringLiteral("mp3"), QStringLiteral("mp4"), QStringLiteral("avi"),
                                  QStringLiteral("mov"), QStringLiteral("wav"), QStringLiteral("psd")};
    return k;
}

// 文本判定：扩展名在文本/代码白名单内，或未知扩展名的小文件按文本探测（无 NUL 视为文本）。
bool looksLikeTextExt(const QString &ext)
{
    static const QStringList k = {
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("json"),
        QStringLiteral("jsonl"), QStringLiteral("csv"), QStringLiteral("tsv"), QStringLiteral("xml"),
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("css"), QStringLiteral("js"),
        QStringLiteral("ts"), QStringLiteral("jsx"), QStringLiteral("tsx"), QStringLiteral("vue"),
        QStringLiteral("py"), QStringLiteral("java"), QStringLiteral("kt"), QStringLiteral("c"),
        QStringLiteral("h"), QStringLiteral("cpp"), QStringLiteral("cc"), QStringLiteral("cxx"),
        QStringLiteral("hpp"), QStringLiteral("cs"), QStringLiteral("go"), QStringLiteral("rs"),
        QStringLiteral("rb"), QStringLiteral("php"), QStringLiteral("swift"), QStringLiteral("sh"),
        QStringLiteral("bat"), QStringLiteral("ps1"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("toml"), QStringLiteral("ini"), QStringLiteral("cfg"), QStringLiteral("properties"),
        QStringLiteral("sql"), QStringLiteral("log"), QStringLiteral("env"), QStringLiteral("gitignore"),
    };
    return k.contains(ext);
}

// 拖放/粘贴传入的路径归一：file:// URL 转本地路径，再去多余分隔符。
QString normalizeLocalPath(const QString &raw)
{
    const QString s = raw.trimmed();
    if (s.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        const QString local = QUrl(s).toLocalFile();
        if (!local.isEmpty())
            return QDir::cleanPath(local);
    }
    return QDir::cleanPath(s);
}

// 附件分类（元数据）。errors 收不可用原因（缺失/超大）；调用方按是否加入待发决定是否报错。
QJsonObject classifyOnePath(const QString &rawPath, bool *isImage, QString *errorOut)
{
    if (isImage) *isImage = false;
    if (errorOut) errorOut->clear();
    const QString path = normalizeLocalPath(rawPath);
    QJsonObject meta;
    meta.insert(QStringLiteral("path"), path);
    const QFileInfo fi(path);
    const QString name = fi.fileName().isEmpty() ? path : fi.fileName();
    meta.insert(QStringLiteral("name"), name);
    if (!fi.exists() || (!fi.isFile() && !fi.isDir())) {
        meta.insert(QStringLiteral("kind"), QStringLiteral("missing"));
        meta.insert(QStringLiteral("isDir"), false);
        meta.insert(QStringLiteral("size"), 0);
        if (errorOut) *errorOut = Text::Conv::kAttachMissing.arg(path);
        return meta;
    }
    if (fi.isDir()) {
        meta.insert(QStringLiteral("kind"), QStringLiteral("folder"));
        meta.insert(QStringLiteral("isDir"), true);
        meta.insert(QStringLiteral("size"), 0);
        return meta;
    }
    const qint64 size = fi.size();
    const QString ext = fi.suffix().toLower();
    meta.insert(QStringLiteral("size"), size);
    meta.insert(QStringLiteral("isDir"), false);
    if (imageExts().contains(ext)) {
        if (size > 10 * 1024 * 1024) {
            meta.insert(QStringLiteral("kind"), QStringLiteral("image"));
            if (errorOut)
                *errorOut = Text::Conv::kImgTooLarge.arg(size / 1024 / 1024).arg(10);
            return meta;
        }
        if (isImage) *isImage = true;
        meta.insert(QStringLiteral("kind"), QStringLiteral("image"));
        return meta;
    }
    if (docExts().contains(ext)) {
        meta.insert(QStringLiteral("kind"), QStringLiteral("doc"));
        return meta;
    }
    if (binaryExts().contains(ext)) {
        meta.insert(QStringLiteral("kind"), QStringLiteral("binary"));
        return meta;
    }
    if (looksLikeTextExt(ext)) {
        meta.insert(QStringLiteral("kind"), QStringLiteral("text"));
        return meta;
    }
    QFile f(path);
    bool binary = false;
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray probe = f.read(4096);
        f.close();
        binary = probe.contains('\0');
    }
    meta.insert(QStringLiteral("kind"), binary ? QStringLiteral("binary") : QStringLiteral("text"));
    return meta;
}

// 去尾部半个 UTF-8 字符（64KB 截断落在汉字中间时避免乱码）。
int utf8PrefixLen(const QByteArray &raw)
{
    const int n = raw.size();
    for (int back = 1; back <= 3 && back <= n; ++back) {
        const unsigned char b = static_cast<unsigned char>(raw.at(n - back));
        if (b < 0x80)
            return n;
        if ((b & 0xC0) == 0x80)
            continue;
        int expect = 2;
        if ((b & 0xF0) == 0xE0)
            expect = 3;
        else if ((b & 0xF8) == 0xF0)
            expect = 4;
        else if ((b & 0xC0) != 0xC0)
            return n;
        return (back < expect) ? (n - back) : n;
    }
    return n;
}

// T-1000（D-119）：附件注入上下文文本——文本类嵌内容（64KB 软上限 + 续读提示），
// 文件夹/文档/二进制/缺失只给路径与如实说明。返回空串表示无可注入内容（不追加）。
QString attachmentContextFor(const QJsonArray &files)
{
    if (files.isEmpty())
        return QString();
    QStringList blocks;
    for (const QJsonValue &v : files) {
        const QJsonObject o = v.toObject();
        const QString path = o.value(QStringLiteral("path")).toString();
        const QString name = o.value(QStringLiteral("name")).toString();
        const QString kind = o.value(QStringLiteral("kind")).toString();
        if (path.isEmpty())
            continue;
        if (kind == QLatin1String("folder")) {
            blocks << Text::Conv::kAttachFolder.arg(name, path);
        } else if (kind == QLatin1String("doc")) {
            blocks << Text::Conv::kAttachDoc.arg(name, path);
        } else if (kind == QLatin1String("text")) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) {
                blocks << Text::Conv::kAttachTextMissing.arg(name, path);
                continue;
            }
            const qint64 total = f.size();
            QByteArray raw = f.read(ConversationExtension::kMaxAttachTextBytes);
            f.close();
            if (raw.contains('\0')) {
                blocks << Text::Conv::kAttachTextBinary.arg(name, path);
                continue;
            }
            QString head = Text::Conv::kAttachTextHeader.arg(name, path);
            if (total > raw.size()) {
                const int whole = utf8PrefixLen(raw);
                if (whole > 0 && whole < raw.size())
                    raw.truncate(whole);
                head += QString::fromUtf8(raw);
                head += Text::Conv::kAttachTextTruncated
                            .arg(total / 1024)
                            .arg(raw.size() / 1024)
                            .arg(raw.size());
            } else {
                head += QString::fromUtf8(raw);
            }
            blocks << head;
        } else if (kind == QLatin1String("binary")) {
            blocks << Text::Conv::kAttachTextBinary.arg(name, path);
        } else {
            blocks << Text::Conv::kAttachTextMissing.arg(name, path);
        }
    }
    if (blocks.isEmpty())
        return QString();
    return Text::Conv::kAttachIntro + QLatin1Char('\n') + blocks.join(QLatin1Char('\n'));
}

// T-999：折叠卡片里展示的参数/结果摘要——截断到可读长度，避免把整篇文件塞进历史 JSON。
QString clipSummary(const QString &s, int maxLen)
{
    const QString t = s.trimmed();
    if (t.size() <= maxLen)
        return t;
    return t.left(maxLen) + QStringLiteral("…");
}

// T-916（D-117）：页内搜索的结果摘要——去掉换行，关键词前后各留一段上下文，总长可控。
QString searchSnippet(const QString &content, const QString &keyword)
{
    QString flat = content;
    flat.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    flat = flat.trimmed();
    const int maxLen = 72;
    if (flat.size() <= maxLen)
        return flat;
    int pos = -1;
    if (!keyword.isEmpty())
        pos = flat.indexOf(keyword, 0, Qt::CaseInsensitive);
    int from = pos < 0 ? 0 : qMax(0, pos - maxLen / 3);
    if (from + maxLen > flat.size())
        from = qMax(0, flat.size() - maxLen);
    QString out = flat.mid(from, maxLen);
    if (from > 0)
        out = QStringLiteral("…") + out;
    if (from + maxLen < flat.size())
        out += QStringLiteral("…");
    return out;
}
} // namespace

ConversationExtension::ConversationExtension(ILlmClient *llm, ICredentialStore *creds,
                                             CapabilityBus *bus, QObject *parent)
    : QObject(parent)
    , m_llm(llm)
    , m_creds(creds)
    , m_bus(bus)
{
    // D-95：意图匹配编排器（Ph1-Ph4）。bus 为空时不建（测试替身场景）。
    if (m_bus) {
        m_intent = new IntentResolver(m_bus);
        m_intent->loadLearned(DataPaths::intentLearnFile());   // D-111
    }
    // T-999（D-116）：流式渲染节流定时器（合并 streamingChanged，避免每个 token 重算 HTML）。
    m_streamTimer = new QTimer(this);
    m_streamTimer->setSingleShot(true);
    m_streamTimer->setInterval(60);
    connect(m_streamTimer, &QTimer::timeout, this, [this]() { emit streamingChanged(); });
    // T-999（D-116）：可见窗口增量模型（QML Repeater 的数据源）。
    // 构造即建好，保证 QML 首次绑定 messageModel 时非空（CONSTANT 属性不会变更通知）。
    m_model = new ConversationMessageModel(this);
}

ConversationExtension::~ConversationExtension()
{
    // shutdown() 已由 ExtensionManager 在内核对象销毁前调用；此处指针已为空，安全
    setEnabled(false);
    delete m_intent;   // D-95：IntentResolver 自有对象（非内核），随扩展销毁
    m_intent = nullptr;
}

QString ConversationExtension::storagePath()
{
    return DataPaths::conversationFile();   // D-111：保存根下 conversation.json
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
    loadConnState();
    refreshApiKeyFlag();
    applyConfigToClient();
    connectLlm();
}

// T-916（D-117）：把当前 m_llm 的五条信号接到本扩展（initialize 与测试替身交换共用）。
void ConversationExtension::connectLlm()
{
    if (!m_llm)
        return;
    disconnect(m_llm, nullptr, this, nullptr);
    connect(m_llm, &ILlmClient::deltaReceived, this, &ConversationExtension::onDelta);
    connect(m_llm, &ILlmClient::finished, this, &ConversationExtension::onFinished);
    connect(m_llm, &ILlmClient::failed, this, &ConversationExtension::onFailed);
    // D-92：模型调用工具 → 执行 → 回传续问
    connect(m_llm, &ILlmClient::toolCallsReceived, this, &ConversationExtension::onToolCalls);
    // T-999（D-116）：模型思考过程增量（reasoning / reasoning_content）→ 折叠卡片
    connect(m_llm, &ILlmClient::reasoningReceived, this, &ConversationExtension::onReasoning);
    // T-255：模型回复里带的图片（多模态数组形式）。先攒着，finished 时随消息一起落盘——
    // 边流式边追加消息会让气泡闪烁，且半张图配半句话的中间态没有意义。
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
    m_bus = nullptr;   // D-92：解除对内核对象引用（铁律 12）
}

// ---- /技能菜单（D-92）----

QVariantList ConversationExtension::localSkills() const
{
    return m_bus ? m_bus->localToolList() : QVariantList();
}

bool ConversationExtension::runSlashCommand(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (!trimmed.startsWith(QLatin1Char('/')) || !m_bus)
        return false;

    // D-93 ① 命令识别：/命令 + 别名表（不再只认 title）。
    const QString body = trimmed.mid(1).trimmed();
    const int sp = body.indexOf(QRegularExpression(QStringLiteral("\\s")));
    const QString word = sp < 0 ? body : body.left(sp);
    const QString argStr = sp < 0 ? QString() : body.mid(sp).trimmed();
    if (word.isEmpty())
        return false;

    const QString name = m_bus->resolveCommand(word);
    if (name.isEmpty()) {
        appendMessage(QStringLiteral("user"), trimmed);
        appendMessage(QStringLiteral("assistant"), Text::Conv::kNoSkill.arg(word), QStringLiteral("plain"));
        save();
        emit messagesChanged();
        return true;
    }
    const CapabilityBus::ToolSpec *spec = m_bus->findTool(name);
    if (!spec)
        return false;

    // D-93 ② 参数提取：按 kind 抓取（path 正则/nl 剩余），不整串吞。
    const QJsonObject ex = m_bus->extractArgs(*spec, argStr);
    const QJsonObject args = ex.value(QStringLiteral("args")).toObject();
    const QString leftover = ex.value(QStringLiteral("leftover")).toString();
    const bool directResult = spec->directResult;

    // D-110：先记用户消息（即时可见），工具投 worker 异步执行，结果回 GUI 直呈/续问。
    // 原来同步 invokeTool 会把 GUI 钉死（/读网页 等网络技能卡 15s）。
    appendMessage(QStringLiteral("user"), trimmed);
    save();
    emit messagesChanged();
    const int gen = ++m_localToolGen;
    m_bus->invokeToolAsync(name, args,
        [this, gen, trimmed, directResult, leftover](const QJsonObject &result) {
            if (gen != m_localToolGen)
                return;   // 已被 cancel/清历史作废
            finishLocalTool(trimmed, result, directResult, leftover);
        });
    return true;
}

// D-110：本地工具（/技能、自然语言命中）异步收尾。result 已由 worker 算好回到 GUI。
void ConversationExtension::finishLocalTool(const QString &userText, const QJsonObject &result,
                                            bool directResult, const QString &leftover)
{
    Q_UNUSED(userText)   // 用户消息已在发起时记录
    if (!result.value(QStringLiteral("ok")).toBool()) {
        appendMessage(QStringLiteral("assistant"),
                      Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString()),
                      QStringLiteral("plain"));
        save();
        emit messagesChanged();
        return;
    }

    const QString resultText = result.value(QStringLiteral("result")).toString();

    // D-93 ③ 问句路由：提取后剩余自然语言（"这个文件是什么"）不丢弃。
    // 有 AI 且为取数工具 → 工具结果+问句交模型续答；否则直呈结果（附问句提示）。
    if (!leftover.isEmpty() && !directResult && m_llm && m_llm->isConfigured()) {
        appendMessage(QStringLiteral("assistant"), resultText, QStringLiteral("plain"));
        save();
        emit messagesChanged();
        // 复用发送管线：问句进历史，工具结果已在上下文（assistant 消息）。
        sendMessage(leftover);
        return;
    }

    appendMessage(QStringLiteral("assistant"), resultText, QStringLiteral("plain"));
    if (!leftover.isEmpty())
        appendMessage(QStringLiteral("assistant"), Text::Conv::kLeftoverHint.arg(leftover),
                      QStringLiteral("plain"));
    save();
    emit messagesChanged();
}

// D-95：无 / 自然语言 + 无 AI 的意图路由（IntentResolver，Ph1+Ph4）。
// 替代 D-93 的 contains(别名)：同义/模糊/bigram 理解相似表述，否定/询问否决，
// 上下文承接，候选兜底，学习表越用越准。
bool ConversationExtension::tryLocalNaturalLanguage(const QString &text)
{
    if (!m_bus || !m_intent)
        return false;
    const QString trimmed = text.trimmed();

    // Ph4 显式纠正："不对/不是这个/错了"→ 撤销上轮学习，不执行。
    static const QStringList correctWords = {
        QStringLiteral("不对"), QStringLiteral("不是这个"), QStringLiteral("错了"),
        QStringLiteral("不是我要的"), QStringLiteral("搞错了"),
    };
    for (const QString &w : correctWords) {
        if (trimmed.contains(w)) {
            // 纠正上一轮意图（若有）
            const QJsonObject last = m_intent->exportLearned();   // 仅用于触发，实际纠正用 remember 的上轮
            m_intent->correct(trimmed, m_lastLocalTool);
            saveLearned();
            appendMessage(QStringLiteral("user"), trimmed);
            appendMessage(QStringLiteral("assistant"), Text::Conv::kCorrected, QStringLiteral("plain"));
            save();
            emit messagesChanged();
            return true;
        }
    }

    const IntentResolver::IntentResult r = m_intent->resolve(trimmed, /*hasAi=*/false);

    // 被否定/询问否决 → 澄清，不执行（治 P2 误匹配）。
    if (r.blocked) {
        appendMessage(QStringLiteral("user"), trimmed);
        appendMessage(QStringLiteral("assistant"),
                      Text::Conv::kBlocked.arg(r.blockReason), QStringLiteral("plain"));
        save();
        emit messagesChanged();
        return true;
    }

    // 高置信命中 → 执行 + 记忆（上下文+学习）。
    if (!r.toolName.isEmpty() && r.confidence >= 0.8) {
        // D-110：先记用户消息，工具投 worker 异步执行（网络技能不再卡 GUI）。
        appendMessage(QStringLiteral("user"), trimmed);
        save();
        emit messagesChanged();
        const QString toolName = r.toolName;
        const QJsonObject toolArgs = r.args;
        const QString source = r.source;
        const int gen = ++m_localToolGen;
        m_bus->invokeToolAsync(toolName, toolArgs,
            [this, gen, trimmed, toolName, toolArgs, source](const QJsonObject &result) {
                if (gen != m_localToolGen)
                    return;   // 已被 cancel/清历史作废
                if (result.value(QStringLiteral("ok")).toBool()) {
                    appendMessage(QStringLiteral("assistant"),
                                  result.value(QStringLiteral("result")).toString(), QStringLiteral("plain"));
                    m_intent->remember(toolName, toolArgs);
                    m_lastLocalTool = toolName;
                    m_lastLocalUtterance = trimmed;
                    // 学习：自然语言（非 learned 来源）命中即记正映射，下次同表述直接命中。
                    if (source != QLatin1String("learned")) {
                        m_intent->learn(trimmed, toolName);
                        saveLearned();
                    }
                } else {
                    appendMessage(QStringLiteral("assistant"),
                                  Text::Conv::kExecFailed.arg(
                                      result.value(QStringLiteral("error")).toString()),
                                  QStringLiteral("plain"));
                }
                save();
                emit messagesChanged();
            });
        return true;
    }

    // 中/低置信或未命中 → 候选推荐（top1-3 + 真实示例），不瞎执行。
    appendMessage(QStringLiteral("user"), trimmed);
    appendMessage(QStringLiteral("assistant"), buildCandidateReply(r), QStringLiteral("plain"));
    save();
    emit messagesChanged();
    return true;
}

// D-95：候选兜底回复——给最接近的技能 + 真实示例，让用户知道"该怎么说"。
QString ConversationExtension::buildCandidateReply(const IntentResolver::IntentResult &r) const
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

QStringList ConversationExtension::availableCommands() const
{
    QStringList cmds;
    if (m_bus)
        for (const CapabilityBus::ToolSpec &t : m_bus->tools())
            if (t.localCallable)
                cmds << QStringLiteral("/") + t.title;
    return cmds;
}

void ConversationExtension::saveLearned()
{
    if (m_intent)
        m_intent->saveLearned(DataPaths::intentLearnFile());   // D-111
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

    // D-92：免费通道已删除。只有用户配置的付费接口；配置不全时给空配置，
    // isConfigured()=false → 发送路径给引导文案，/技能菜单不受影响。
    LlmConfig cfg;
    if (customReady()) {
        cfg.baseUrl = m_baseUrlCache;
        cfg.model = m_modelCache;
        cfg.apiKey = *m_creds->get(apiKeyCredKey());
    }
    m_llm->setConfig(cfg);
    emit configChanged();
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
    return DataPaths::connStateFile();   // D-111：保存根下 conn-state.json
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
        return Text::Conv::kChecking;
    if (!m_lastModelFailReason.isEmpty()) {
        // 有失败原因时，如果同时也成功过，把时间一起给出来——用户才能判断
        // 是"一直没好过"还是"好过但现在坏了"。
        if (!m_lastModelOkAt.isEmpty())
            return Text::Conv::kLastFailWithOk
                .arg(m_lastModelFailReason, prettyTime(m_lastModelOkAt));
        return Text::Conv::kLastFail.arg(m_lastModelFailReason);
    }
    if (!m_lastModelOkAt.isEmpty())
        return Text::Conv::kLastOk.arg(prettyTime(m_lastModelOkAt));
    return Text::Conv::kNeverChecked;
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
    sys.content = Text::Conv::kProbeSys;
    probe.append(sys);
    ChatMessage user;
    user.role = QStringLiteral("user");
    user.content = Text::Conv::kProbeUser;
    probe.append(user);

    m_connCheckRequestId = m_llm->chat(probe);
    if (m_connCheckRequestId == 0) {
        m_connChecking = false;
        m_lastModelFailReason = Text::Conv::kProbeNotSent;
        emit connCheckChanged();
        saveConnState();
    }
}

void ConversationExtension::restoreModelConnectionOnStartup()
{
    // D-92：免费通道已删，判据改为 customReady()——地址+模型+密钥齐全才算
    // "用户自己配过"。没配过就不在开机时发请求、不落红字（首次安装体验）。
    if (!m_llm || !customReady())
        return;

    // 用户自己配了 → 真发一次最小请求确认还通不通。
    // 走 checkModelConnection() 而不是另写一套：它已经把"配置齐 ≠ 能用"
    // 这件事处理好了（密钥过期/地址错/模型名不存在都只有真请求才知道），
    // 重复实现只会让两处慢慢分叉。
    checkModelConnection();
}

QString ConversationExtension::sessionFilePath(const QString &id)
{
    return DataPaths::conversationSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json");
}

bool ConversationExtension::isSafeSessionId(const QString &id)
{
    if (id.isEmpty() || id.size() > 64)
        return false;
    for (const QChar c : id) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')
            || (u >= '0' && u <= '9') || u == '-' || u == '_';
        if (!ok)
            return false;
    }
    return true;
}

QString ConversationExtension::newSessionId() const
{
    for (int n = 0; n < 8; ++n) {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (isSafeSessionId(id) && metaIndex(id) < 0)
            return id;
    }
    return QStringLiteral("s") + QString::number(QDateTime::currentMSecsSinceEpoch());
}

int ConversationExtension::metaIndex(const QString &id) const
{
    for (int i = 0; i < m_sessions.size(); ++i)
        if (m_sessions.at(i).id == id)
            return i;
    return -1;
}

QList<int> ConversationExtension::sortedMetaIndices() const
{
    QList<int> order;
    order.reserve(m_sessions.size());
    for (int i = 0; i < m_sessions.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        const QString ta = m_sessions.at(a).updatedAt;
        const QString tb = m_sessions.at(b).updatedAt;
        if (ta != tb)
            return ta > tb;
        return a < b;
    });
    return order;
}

QString ConversationExtension::newSessionTitle() const
{
    const QString base = TextBridge::t("#000505");
    bool used = false;
    for (const SessionMeta &m : m_sessions)
        if (m.title == base) { used = true; break; }
    if (!used)
        return base;
    for (int n = 2; n < 10000; ++n) {
        const QString cand = TextBridge::t("#000506").arg(n);
        bool taken = false;
        for (const SessionMeta &m : m_sessions)
            if (m.title == cand) { taken = true; break; }
        if (!taken)
            return cand;
    }
    return base;
}

QJsonArray ConversationExtension::readSessionMessages(const QString &id) const
{
    if (!isSafeSessionId(id))
        return QJsonArray();
    QFile f(sessionFilePath(id));
    if (!f.open(QIODevice::ReadOnly))
        return QJsonArray();
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return QJsonArray();
    QJsonArray msgs = doc.object().value(QStringLiteral("messages")).toArray();
    while (msgs.size() > kMaxMessages)
        msgs.removeAt(0);
    return msgs;
}

void ConversationExtension::saveSessionFile(const SessionMeta &meta, const QJsonArray &messages) const
{
    if (!isSafeSessionId(meta.id))
        return;
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("id"), meta.id);
    root.insert(QStringLiteral("createdAt"), meta.createdAt);
    root.insert(QStringLiteral("updatedAt"), meta.updatedAt);
    root.insert(QStringLiteral("messages"), messages);
    QDir().mkpath(DataPaths::conversationSessionsDir());
    QSaveFile out(sessionFilePath(meta.id));
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    out.commit();
}

void ConversationExtension::writeConfigFile()
{
    QJsonObject root;
    root.insert(QStringLiteral("baseUrl"), m_baseUrlCache);
    root.insert(QStringLiteral("model"), m_modelCache);
    root.insert(QStringLiteral("sessionStorage"), QStringLiteral("conversations"));
    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile out(storagePath());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.commit();
}

void ConversationExtension::saveIndex()
{
    QJsonArray arr;
    for (const SessionMeta &m : m_sessions) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), m.id);
        o.insert(QStringLiteral("title"), m.title);
        o.insert(QStringLiteral("createdAt"), m.createdAt);
        o.insert(QStringLiteral("updatedAt"), m.updatedAt);
        o.insert(QStringLiteral("count"), m.count);
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("activeSessionId"), m_activeSessionId);
    root.insert(QStringLiteral("sessions"), arr);
    QDir().mkpath(DataPaths::conversationsDir());
    QSaveFile out(DataPaths::conversationsIndexFile());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.commit();
}

void ConversationExtension::setActiveHistory(const QJsonArray &messages)
{
    QJsonArray h = messages;
    while (h.size() > kMaxMessages)
        h.removeAt(0);
    m_history = h;
    m_loadedCount = kInitialWindow;
    rebuildAllRows();
    resetModelToWindow();
    m_htmlCache.clear();
}

void ConversationExtension::resetSessionTransientState()
{
    if (m_streamTimer)
        m_streamTimer->stop();
    m_streamingText.clear();
    m_pendingReplyImages.clear();
    clearTurnMeta();
    resetToolLoop();
    m_lastContext.clear();
    m_suppressTools = false;
    m_htmlCache.clear();
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    emit streamingChanged();
}

void ConversationExtension::createDefaultSession()
{
    SessionMeta m;
    m.id = QStringLiteral("default");
    m.title = TextBridge::t("#000496");
    m.createdAt = m.updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    m.count = 0;
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, QJsonArray());
    saveIndex();
}

void ConversationExtension::migrateLegacyConversation(const QJsonObject &oldRoot)
{
    const QString legacyPath = storagePath();
    const QString bakPath = legacyPath + QStringLiteral(".bak");
    if (QFile::exists(legacyPath) && !QFile::exists(bakPath))
        QFile::copy(legacyPath, bakPath);
    QJsonArray msgs = oldRoot.value(QStringLiteral("messages")).toArray();
    while (msgs.size() > kMaxMessages)
        msgs.removeAt(0);
    SessionMeta m;
    m.id = QStringLiteral("default");
    m.title = TextBridge::t("#000496");
    QString firstIso, lastIso;
    for (const QJsonValue &v : msgs) {
        const QString t = v.toObject().value(QStringLiteral("time")).toString();
        if (!t.isEmpty()) {
            if (firstIso.isEmpty())
                firstIso = t;
            lastIso = t;
        }
    }
    m.createdAt = firstIso.isEmpty() ? QDateTime::currentDateTime().toString(Qt::ISODate) : firstIso;
    m.updatedAt = lastIso.isEmpty() ? m.createdAt : lastIso;
    m.count = msgs.size();
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, msgs);
    saveIndex();
}

void ConversationExtension::load()
{
    m_history = QJsonArray();
    m_baseUrlCache.clear();
    m_modelCache.clear();
    m_sessions.clear();
    m_activeSessionId.clear();
    m_sessionDirty = false;

    QJsonObject legacyRoot;
    bool hasLegacy = false;
    {
        QFile f(storagePath());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject()) {
                legacyRoot = doc.object();
                hasLegacy = true;
            }
        }
    }
    m_baseUrlCache = legacyRoot.value(QStringLiteral("baseUrl")).toString();
    m_modelCache = legacyRoot.value(QStringLiteral("model")).toString();

    bool hasIndex = false;
    QJsonObject idx;
    {
        QFile f(DataPaths::conversationsIndexFile());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject()) {
                idx = doc.object();
                hasIndex = true;
            }
        }
    }
    if (hasIndex) {
        const QJsonArray arr = idx.value(QStringLiteral("sessions")).toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            const QString id = o.value(QStringLiteral("id")).toString();
            if (!isSafeSessionId(id) || metaIndex(id) >= 0)
                continue;
            SessionMeta m;
            m.id = id;
            m.title = o.value(QStringLiteral("title")).toString().trimmed();
            if (m.title.isEmpty())
                m.title = TextBridge::t("#000505");
            m.createdAt = o.value(QStringLiteral("createdAt")).toString();
            m.updatedAt = o.value(QStringLiteral("updatedAt")).toString();
            if (m.updatedAt.isEmpty())
                m.updatedAt = m.createdAt;
            m.count = o.value(QStringLiteral("count")).toInt();
            m_sessions.append(m);
        }
    }

    if (m_sessions.isEmpty()) {
        const bool legacyHasMessages = hasLegacy
            && (legacyRoot.contains(QStringLiteral("messages"))
                || legacyRoot.contains(QStringLiteral("baseUrl")));
        if (!hasIndex && legacyHasMessages)
            migrateLegacyConversation(legacyRoot);
        else
            createDefaultSession();
    }

    QString active = idx.value(QStringLiteral("activeSessionId")).toString();
    if (metaIndex(active) < 0) {
        const QList<int> order = sortedMetaIndices();
        active = order.isEmpty() ? QString() : m_sessions.at(order.first()).id;
    }
    m_activeSessionId = active;
    m_loadedCount = kInitialWindow;
    setActiveHistory(readSessionMessages(m_activeSessionId));
    emit sessionsChanged();
    emit activeSessionChanged();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::save()
{
    writeConfigFile();
    if (m_activeSessionId.isEmpty())
        return;
    const int i = metaIndex(m_activeSessionId);
    if (i < 0)
        return;
    bool metaChanged = false;
    if (m_sessionDirty) {
        m_sessions[i].updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
        m_sessionDirty = false;
        metaChanged = true;
    }
    if (m_sessions[i].count != m_history.size()) {
        m_sessions[i].count = m_history.size();
        metaChanged = true;
    }
    saveSessionFile(m_sessions.at(i), m_history);
    saveIndex();
    if (metaChanged)
        emit sessionsChanged();
}

QVariantList ConversationExtension::sessionList() const
{
    QVariantList out;
    const QList<int> order = sortedMetaIndices();
    out.reserve(order.size());
    for (int i : order) {
        const SessionMeta &m = m_sessions.at(i);
        QVariantMap item;
        item.insert(QStringLiteral("id"), m.id);
        item.insert(QStringLiteral("title"), m.title);
        item.insert(QStringLiteral("createdAt"), m.createdAt);
        item.insert(QStringLiteral("updatedAt"), m.updatedAt);
        item.insert(QStringLiteral("updatedLabel"), prettyTime(m.updatedAt));
        item.insert(QStringLiteral("count"), m.id == m_activeSessionId ? m_history.size() : m.count);
        item.insert(QStringLiteral("active"), m.id == m_activeSessionId);
        out.append(item);
    }
    return out;
}

QString ConversationExtension::activeSessionTitle() const
{
    const int i = metaIndex(m_activeSessionId);
    return i >= 0 ? m_sessions.at(i).title : QString();
}

QString ConversationExtension::newSession()
{
    if (m_busy)
        cancel();
    save();
    SessionMeta m;
    m.id = newSessionId();
    m.title = newSessionTitle();
    m.createdAt = m.updatedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    m.count = 0;
    m_sessions.append(m);
    m_activeSessionId = m.id;
    saveSessionFile(m, QJsonArray());
    saveIndex();
    setActiveHistory(QJsonArray());
    resetSessionTransientState();
    emit activeSessionChanged();
    emit sessionsChanged();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
    return m.id;
}

bool ConversationExtension::switchSession(const QString &id)
{
    if (!isSafeSessionId(id) || metaIndex(id) < 0)
        return false;
    if (id == m_activeSessionId)
        return true;
    if (m_busy)
        cancel();
    save();
    m_activeSessionId = id;
    setActiveHistory(readSessionMessages(id));
    resetSessionTransientState();
    emit activeSessionChanged();
    emit sessionsChanged();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
    return true;
}

bool ConversationExtension::renameSession(const QString &id, const QString &title)
{
    const int i = metaIndex(id);
    if (i < 0)
        return false;
    const QString t = title.trimmed();
    if (t.isEmpty() || t.size() > 80)
        return false;
    if (m_sessions[i].title == t)
        return true;
    m_sessions[i].title = t;
    saveIndex();
    emit sessionsChanged();
    if (id == m_activeSessionId)
        emit activeSessionChanged();
    return true;
}

bool ConversationExtension::deleteSession(const QString &id)
{
    const int i = metaIndex(id);
    if (i < 0)
        return false;
    const bool wasActive = (id == m_activeSessionId);
    if (wasActive && m_busy)
        cancel();
    m_sessions.removeAt(i);
    QFile::remove(sessionFilePath(id));
    if (m_sessions.isEmpty()) {
        createDefaultSession();
        setActiveHistory(QJsonArray());
        resetSessionTransientState();
        emit activeSessionChanged();
        emit sessionsChanged();
        emit messagesChanged();
        emit visibleMessagesChanged();
        emit pageChanged();
        return true;
    }
    if (wasActive) {
        const QList<int> order = sortedMetaIndices();
        m_activeSessionId = m_sessions.at(order.first()).id;
        setActiveHistory(readSessionMessages(m_activeSessionId));
        resetSessionTransientState();
    }
    saveIndex();
    if (wasActive) {
        emit activeSessionChanged();
        emit messagesChanged();
        emit visibleMessagesChanged();
        emit pageChanged();
    }
    emit sessionsChanged();
    return true;
}

QVariantList ConversationExtension::searchSessions(const QString &keyword) const
{
    const QString kw = keyword.trimmed();
    QVariantList out;
    if (kw.isEmpty())
        return out;
    const QList<int> order = sortedMetaIndices();
    for (int idx : order) {
        const SessionMeta &m = m_sessions.at(idx);
        const bool titleMatch = m.title.contains(kw, Qt::CaseInsensitive);
        QString snippet;
        int matchCount = 0;
        int firstIndex = -1;
        QJsonArray msgs;
        const QJsonArray *scan = nullptr;
        if (m.id == m_activeSessionId) {
            scan = &m_history;
        } else {
            msgs = readSessionMessages(m.id);
            scan = &msgs;
        }
        for (int i = 0; i < scan->size(); ++i) {
            const QString content =
                scan->at(i).toObject().value(QStringLiteral("content")).toString();
            if (content.contains(kw, Qt::CaseInsensitive)) {
                if (firstIndex < 0) {
                    firstIndex = i;
                    snippet = searchSnippet(content, kw);
                }
                ++matchCount;
            }
        }
        if (!titleMatch && matchCount == 0)
            continue;
        QVariantMap item;
        item.insert(QStringLiteral("id"), m.id);
        item.insert(QStringLiteral("title"), m.title);
        item.insert(QStringLiteral("titleMatch"), titleMatch);
        item.insert(QStringLiteral("matchCount"), matchCount);
        item.insert(QStringLiteral("firstIndex"), firstIndex);
        item.insert(QStringLiteral("snippet"), snippet);
        item.insert(QStringLiteral("count"),
                    m.id == m_activeSessionId ? m_history.size() : m.count);
        item.insert(QStringLiteral("updatedAt"), m.updatedAt);
        item.insert(QStringLiteral("updatedLabel"), prettyTime(m.updatedAt));
        out.append(item);
    }
    return out;
}

QVariantMap ConversationExtension::sessionState() const
{
    QVariantMap out;
    out.insert(QStringLiteral("activeId"), m_activeSessionId);
    out.insert(QStringLiteral("activeTitle"), activeSessionTitle());
    out.insert(QStringLiteral("sessionCount"), m_sessions.size());
    out.insert(QStringLiteral("activeMessageCount"), m_history.size());
    out.insert(QStringLiteral("activeLoadedCount"), loadedCount());
    out.insert(QStringLiteral("activeLoadedStart"), loadedStart());
    out.insert(QStringLiteral("activeRowCount"), m_allRows.size());
    out.insert(QStringLiteral("activeRowsInModel"), m_model ? m_model->count() : 0);
    out.insert(QStringLiteral("sessions"), sessionList());
    return out;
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
    // T-999：全量行缓存由 rebuildAllRows()/appendMessageFull 维护，直接返回（含日期分隔）。
    return m_allRows;
}

QVariantList ConversationExtension::visibleMessages() const
{
    // T-999：可见窗口 = 全量行缓存的尾部切片（窗口大小由模型行数派生）。
    return m_allRows.mid(qBound(0, loadedStart(), m_allRows.size()));
}

QVariantList ConversationExtension::buildMessageList(int from, int to) const
{
    QVariantList list;
    const int lo = qBound(0, from, m_history.size());
    const int hi = qBound(lo, to, m_history.size());
    list.reserve(hi - lo);
    QDate prevDate;
    for (int i = lo; i < hi; ++i)
        list.append(makeRow(m_history.at(i).toObject(), &prevDate));
    return list;
}

QVariantMap ConversationExtension::makeRow(const QJsonObject &o, QDate *prevDate) const
{
    const QString role = o.value(QStringLiteral("role")).toString();
    QVariantMap item;
    item.insert(QStringLiteral("role"), role);
    item.insert(QStringLiteral("content"), o.value(QStringLiteral("content")).toString());
    // T-996（D-113）：format 字段——缺省按角色补默认（旧历史没有该字段），
    // 未知值回退 plain；渲染结果不落盘，QML 用 format+content 现算。
    item.insert(QStringLiteral("format"),
                normalizeFormat(role, o.value(QStringLiteral("format")).toString()));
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
    // T-1000（D-119）：附件路径引用（不落文本内容），QML 气泡渲染路径引用 chip。
    item.insert(QStringLiteral("files"), o.value(QStringLiteral("files")).toArray().toVariantList());

    // ---- T-999（D-116）：时间与日期分隔 ----
    // time 为 ISO 字符串（旧历史没有该字段 → 空串，QML 不显示时间也不插日期分隔）；
    // timeLabel 是展示用时间角标（T-1000/D-119：今天 HH:mm、昨天 昨天 HH:mm、
    // 同年 M月d日 HH:mm、跨年 yyyy年M月d日 HH:mm，与日期分隔行同一规则）；
    // dateLabel 非空表示这条是该日期的第一条（渲染日期分隔行：今天/昨天/日期）。
    // 用 C++ 格式化而不是 QML 的 new Date() 解析 ISO——QML 对带时区的 ISO 串解析
    // 在各 Qt 版本上行为不一致。
    const QString iso = o.value(QStringLiteral("time")).toString();
    QString timeLabel, dateLabel, dateText;
    if (!iso.isEmpty()) {
        const QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
        if (dt.isValid()) {
            const QDateTime local = dt.toLocalTime();
            timeLabel = timeBadgeLabel(local);
            const QDate d = local.date();
            dateText = dateGroupLabel(d);
            if (prevDate && d != *prevDate) {
                dateLabel = dateText;
                *prevDate = d;
            }
        }
    }
    item.insert(QStringLiteral("time"), iso);
    item.insert(QStringLiteral("timeLabel"), timeLabel);
    item.insert(QStringLiteral("dateLabel"), dateLabel);
    // T-999：dateText 是该条所属日期组文案（始终有值）——分页窗口的首行即使不是
    // 全量历史里的「该日第一条」（dateLabel 为空），QML 也用它在窗口顶部兜底画分隔行。
    item.insert(QStringLiteral("dateText"), dateText);

    // ---- T-999（D-116）：思考过程与工具调用步骤（折叠卡片）----
    item.insert(QStringLiteral("reasoning"), o.value(QStringLiteral("reasoning")).toString());
    item.insert(QStringLiteral("tools"), o.value(QStringLiteral("tools")).toArray().toVariantList());
    return item;
}

void ConversationExtension::rebuildAllRows()
{
    // T-999：日期分隔依赖"上一条的日期"，所以全量行缓存必须从 0 连续构建——
    // 分页窗口切到任意起点，取到的 dateLabel 都与全量历史一致（不会因窗口起点误插分隔）。
    m_allRows = QVariantList();
    m_allRows.reserve(m_history.size());
    QDate prevDate;
    for (int i = 0; i < m_history.size(); ++i)
        m_allRows.append(makeRow(m_history.at(i).toObject(), &prevDate));
}

void ConversationExtension::resetModelToWindow()
{
    if (!m_model)
        return;
    const int start = qBound(0, m_history.size() - m_loadedCount, m_history.size());
    m_model->resetRows(m_allRows.mid(start));
}

bool ConversationExtension::supportsImages() const
{
    // D-92：免费通道已删（它实测不支持图片）。现在只有用户配置的付费接口，
    // 是否支持图片由服务端如实报错——不做探测（不同厂商多模态能力差异大）。
    return true;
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
                m_lastError = Text::Conv::kImgTooLargeUse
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

    // D-111：贴图落保存根 images/（不再用系统 temp——运行时文件一律进保存路径）。
    QDir tmpDir(DataPaths::imagesDir());
    if (!tmpDir.exists() && !tmpDir.mkpath(QStringLiteral("."))) {
        m_lastError = Text::Conv::kImgTmpDirFail;
        emit errorChanged();
        return QString();
    }

    const QString path = tmpDir.filePath(
        QStringLiteral("paste-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));

    QImageWriter writer(path, "png");
    if (!writer.write(scaled)) {
        m_lastError = Text::Conv::kImgSaveFail.arg(writer.errorString());
        emit errorChanged();
        return QString();
    }

    const QFileInfo out(path);
    if (out.size() > kMaxImageBytes) {
        QFile::remove(path);
        m_lastError = Text::Conv::kImgPasteTooLarge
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

// D-92：发送管线重构。
//   ① /技能命令优先（无 AI 也能用，与 AI 路径共用注册表 handler）；
//   ② 免费通道已删——未配置给付费接口引导，不再静默走公共端点；
//   ③ 待办/任务查询不再是硬编码桥：create_todo/list_tasks 经工具注册表
//      由模型 function calling 调用（选项①）；本地解析保留给 /提醒 与待办页。
bool ConversationExtension::sendMessageWithImages(const QString &text, const QStringList &imagePaths)
{
    return sendMessageWithAttachments(text, imagePaths, QStringList());
}

// T-1000（D-119）：带附件发送。imagePaths 走原多模态通路；filePaths 为拖入/粘贴的
// 文件/文件夹路径——文本/代码类嵌内容进上下文（64KB 软上限），文件夹与文档只给路径引用。
// 落盘只记录 files 元数据（path/name/kind/size/isDir），不落文本内容（历史保持轻量）。
bool ConversationExtension::sendMessageWithAttachments(const QString &text,
                                                       const QStringList &imagePaths,
                                                       const QStringList &filePaths)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty())
        return false;
    if (m_busy)
        return false;

    // /技能命令：本地执行，结果直呈（不进模型）。
    if (trimmed.startsWith(QLatin1Char('/')) && runSlashCommand(trimmed))
        return true;

    // D-93 ④ 无 / 自然语言 + 无 AI：意图命中→本地执行；不命中→候选兜底（不瞎猜）。
    // 有 AI 时不走这里（交 function calling 语义理解，最智能）。
    if (!trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty() && m_bus
        && (!m_llm || !m_llm->isConfigured())) {
        if (tryLocalNaturalLanguage(trimmed))
            return true;
    }

    // D-95 Ph2：有 AI 时，纯文本自然语言先过 IntentResolver 否决权——
    // 否定/询问句（"我不想读文件""读文件是什么意思"）不送模型去执行工具，
    // 避免模型误判调用。规则否决先于语义，治 P2 误匹配。
    // 注意：只否决"明确否定/询问"，其余仍交模型语义理解（不拦截正常请求）。
    if (!trimmed.isEmpty() && imagePaths.isEmpty() && filePaths.isEmpty() && m_intent
        && m_llm && m_llm->isConfigured()) {
        QString blockReason;
        if (IntentResolver::isNegationOrQuery(trimmed, &blockReason)) {
            // 否决：作为普通对话交模型回答（不触发工具），而非本地执行。
            // 这里不拦截发送——模型会把它当问答处理；但移除工具声明本轮，
            // 防止模型对否定句仍调工具。用 m_suppressTools 标记本轮。
            m_suppressTools = true;
        } else {
            m_suppressTools = false;
        }
    }

    // 只保留真实存在且体积合理的图片，避免发出一堆读不到/超大的路径
    if (imagePaths.size() > kMaxImageCount) {
        m_lastError = Text::Conv::kImgTooMany.arg(kMaxImageCount);
        emit errorChanged();
        return false;
    }
    QStringList validImages;
    for (const QString &p : imagePaths) {
        QFileInfo fi(p);
        if (!fi.exists() || !fi.isFile()) {
            // T-240 真机验证发现的问题：原先"读不到就跳过"，结果用户以为发了图，
            // 实际模型只收到文字——这种"静默降级"比直接报错更糟。
            // 现在明确拒绝并说是哪张路径有问题。
            m_lastError = Text::Conv::kImgMissing.arg(p);
            emit errorChanged();
            return false;
        }
        if (fi.size() > kMaxImageBytes) {
            m_lastError = Text::Conv::kImgTooLarge
                              .arg(fi.size() / 1024 / 1024)
                              .arg(kMaxImageBytes / 1024 / 1024);
            emit errorChanged();
            return false;
        }
        validImages.append(fi.absoluteFilePath());
    }

    // T-1000（D-119）：附件路径分类与校验（最多 kMaxAttachFiles 个，去重）。
    // 缺失的路径明确拒绝并指出是哪一项，不静默丢弃。
    QJsonArray attachFiles;
    if (!filePaths.isEmpty()) {
        QStringList uniq;
        for (const QString &p : filePaths) {
            const QString c = normalizeLocalPath(p);
            if (!c.isEmpty() && !uniq.contains(c))
                uniq.append(c);
        }
        if (uniq.size() > kMaxAttachFiles) {
            m_lastError = Text::Conv::kAttachTooMany.arg(kMaxAttachFiles);
            emit errorChanged();
            return false;
        }
        QStringList errs;
        attachFiles = classifyFileMeta(uniq, &errs);
        if (!errs.isEmpty()) {
            m_lastError = errs.first();
            emit errorChanged();
            return false;
        }
    }

    if (!m_enabled || !m_llm || !m_llm->isConfigured()) {
        // D-92：未配置引导（用户拍板"含未配置引导"）。/技能仍可用。
        m_lastError = Text::Conv::kNotConfigured;
        emit errorChanged();
        return false;
    }

    m_lastError.clear();
    emit errorChanged();

    // 只有附件/图片没有文字时给一句占位文本：多数模型要求 content 非空
    QString userText = trimmed;
    if (userText.isEmpty()) {
        if (!validImages.isEmpty())
            userText = Text::Conv::kImgPlaceholder;
        else
            userText = Text::Conv::kAttachPlaceholder;
    }
    appendMessageFull(QStringLiteral("user"), userText, validImages, QString(),
                      QString(), QString(), QJsonArray(), attachFiles);
    save();

    // D-92：上下文 = system 提示 + 最近历史（工具能力由 tools 声明告知模型，
    // 不再在提示词里逐个硬编码能力——新增插件不改这里）。
    QList<ChatMessage> context = buildContext();

    // 飞书查询（REQ-232，D-92 登记例外保留旧桥）：这句话若在问飞书数据，
    // 先取数，把**原始数据**作为额外上下文交给模型组织答案。
    // D-110：飞书桥内部是同步网络调用（最长 25s），改投 worker 异步执行，
    // 结果回 GUI 拼上下文再续问——GUI 不再被钉死。
    if (m_feishuBridge) {
        startFeishuBridgeAsync(trimmed, context);
        return true;   // 续问在异步回调里发起；发送已被接受
    }

    return dispatchChat(context);
}

// T-1000（D-119）：拖入/粘贴路径分类——QML 待发区据此分流到图片或附件。
// 同批去重；每项含 {path,name,kind,size,isDir,error}；error 非空表示该项不可用（缺失/超限）。
QVariantList ConversationExtension::classifyPaths(const QStringList &paths) const
{
    QVariantList out;
    QStringList seen;
    for (const QString &raw : paths) {
        const QString path = normalizeLocalPath(raw);
        if (path.isEmpty() || seen.contains(path))
            continue;
        seen.append(path);
        bool isImg = false;
        QString err;
        QJsonObject meta = classifyOnePath(path, &isImg, &err);
        meta.insert(QStringLiteral("error"), err);
        out.append(meta.toVariantMap());
    }
    return out;
}

// T-1000（D-119）：落盘用附件元数据（去掉 error 字段）；errorsOut 收不可用原因。
QJsonArray ConversationExtension::classifyFileMeta(const QStringList &paths, QStringList *errorsOut) const
{
    QJsonArray arr;
    for (const QString &raw : paths) {
        const QString path = normalizeLocalPath(raw);
        if (path.isEmpty())
            continue;
        bool isImg = false;
        QString err;
        QJsonObject meta = classifyOnePath(path, &isImg, &err);
        if (isImg)
            continue;   // 图片走 images 通路，不进 files
        if (!err.isEmpty()) {
            if (errorsOut)
                errorsOut->append(err);
            continue;
        }
        arr.append(meta);
    }
    return arr;
}

// D-110：发送管线收尾（原 sendMessage 尾部）。上下文备好 → 置 busy → 续问模型。
bool ConversationExtension::dispatchChat(const QList<ChatMessage> &context)
{
    m_streamingText.clear();
    m_busy = true;
    emit busyChanged();
    emit streamingChanged();

    // D-92：工具循环状态初始化（本轮上下文随 tool 结果增长）
    // T-916（D-117）：新一轮发送先清上一轮的工具循环/暂停态（用户没点继续/停止直接发新消息）。
    resetToolLoop();
    m_toolContext = context;
    clearTurnMeta();   // T-999：新一轮开始，清上一轮（若残留）的思考/工具元数据

    m_lastContext = context;
    m_activeRequest = m_llm->chat(context, buildToolsJson());
    if (m_activeRequest == 0) {
        m_busy = false;
        emit busyChanged();
        m_lastError = Text::Conv::kSendNotSent;
        emit errorChanged();
        return false;
    }
    return true;
}

// D-110：飞书桥异步取数。worker 线程跑 m_feishuBridge（同步网络），结果回 GUI。
void ConversationExtension::startFeishuBridgeAsync(const QString &trimmed,
                                                   const QList<ChatMessage> &context)
{
    const int gen = ++m_feishuBridgeGen;
    FeishuBridge bridge = m_feishuBridge;   // 拷贝：worker 用，不碰 GUI 成员
    // 投 bus 的工具 worker 线程执行（复用同一 worker，避免另起线程）。
    // ⚠ 上下文必须是归属 worker 线程的对象（toolWorkerContext）而非 m_bus 本身——
    // bus 对象活在 GUI 线程，投给它等于在 GUI 跑（同步阻塞依旧）。
    QMetaObject::invokeMethod(m_bus->toolWorkerContext(), [this, bridge, trimmed, context, gen]() {
        QString dataText;
        QString feishuErr;
        const QString cap = bridge(trimmed, &dataText, &feishuErr);
        // 回 GUI 线程拼上下文 + 续问
        QMetaObject::invokeMethod(this, [this, gen, cap, dataText, feishuErr, context]() {
            if (gen != m_feishuBridgeGen)
                return;   // 已被 cancel 作废
            QList<ChatMessage> ctx = context;
            if (!cap.isEmpty()) {
                // T-943 / D-79：缺日期反问是程序给出的确定事实，直接回复不走模型。
                if (feishuErr == feishuDateClarification()) {
                    appendMessage(QStringLiteral("assistant"), feishuErr, QStringList(), QStringLiteral("plain"));
                    save();
                    emit streamingChanged();
                    emit messagesChanged();
                    return;
                }
                ChatMessage ctxMsg;
                ctxMsg.role = QStringLiteral("system");
                if (cap == QLatin1String("status")) {
                    ctxMsg.content = Text::Conv::kFeishuStatusCtx.arg(dataText);
                } else if (feishuErr.isEmpty()) {
                    ctxMsg.content = Text::Conv::kFeishuDataCtx.arg(cap, dataText);
                } else {
                    ctxMsg.content = Text::Conv::kFeishuErrCtx.arg(cap, feishuErr);
                }
                ctx.append(ctxMsg);
            }
            dispatchChat(ctx);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

// D-92：把注册表工具声明转成 OpenAI function calling 的 tools 数组。
QJsonArray ConversationExtension::buildToolsJson() const
{
    QJsonArray tools;
    if (!m_bus)
        return tools;
    // D-95 Ph2：本轮被否决（否定/询问）→ 不声明工具，模型只问答不执行。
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

// D-92：system 提示 + 最近历史。工具能力由 tools 声明告知模型，
// 不再在提示词里逐个硬编码能力（新增插件不改这里）。
QList<ChatMessage> ConversationExtension::buildContext() const
{
    QList<ChatMessage> context;
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = Text::Conv::kSystemPrompt;
    // D-101：注入当前本地时间——"今天/本月/上周"这类相对时间必须以本机为准，
    // 否则模型拿训练截止或 UTC 猜，日期类回答会系统性偏一天。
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
    // D-108：注入程序现算的已配能力清单（令牌域/模板/白名单/规则目录/飞书/保存目录）。
    // 截图实证根因：模型从未见过真实配置，于是声称「没有令牌/没有检索权限」。
    // 只注入元数据，不注入令牌值（R7）。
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
        // T-240：历史里的图片也要带上，否则用户"接着刚才那张图再问"时模型看不见图。
        if (m.role == QLatin1String("user")) {
            const QJsonArray imgs = o.value(QStringLiteral("images")).toArray();
            for (const QJsonValue &v : imgs) {
                const QString p = v.toString();
                if (!p.isEmpty())
                    m.imagePaths.append(p);
            }
            // T-1000（D-119）：附件内容现读现拼进上下文（不落盘历史 JSON）。
            // 历史里的附件与发送同一套规则；读不到/不存在按附件文案如实标注。
            const QString attachCtx =
                attachmentContextFor(o.value(QStringLiteral("files")).toArray());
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
    // D-110：中断异步工具批——清队列+置 inactive，worker 迟到结果按 batchReq 失配丢弃。
    // worker 里正在跑的那条网络请求无法立即中止（IHttpClient 同步语义），但它完成后
    // 回调发现 m_toolBatchActive=false 直接 return，不会续问模型/写历史。
    m_toolBatchActive = false;
    m_pendingCalls.clear();
    m_toolBatchRequest = 0;
    ++m_localToolGen;       // D-110：作废 /技能/自然语言本地工具的迟到回调
    ++m_feishuBridgeGen;    // D-110：作废飞书桥的迟到回调
    // D-92：取消须中断工具循环；T-916（D-117）：同时清「达上限暂停」态（含 emit）。
    resetToolLoop();
    if (!m_streamingText.isEmpty()) {
        // 已生成的部分内容落为一条 assistant 消息，不丢弃
        appendMessageFull(QStringLiteral("assistant"), m_streamingText, m_pendingReplyImages,
                          QStringLiteral("markdown"), QString(), m_pendingReasoning,
                          m_pendingToolSteps);
        save();
    }
    clearTurnMeta();
    if (m_streamTimer)
        m_streamTimer->stop();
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
    // T-999（D-116）：流式渲染节流——逐 token 触发 streamingChanged 会让 QML 每帧
    // 整段重算 Markdown HTML（卡顿来源之一）；合并到 60ms 一次，肉眼仍连续。
    if (m_streamTimer) {
        if (!m_streamTimer->isActive())
            m_streamTimer->start();
    } else {
        emit streamingChanged();
    }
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
            m_lastModelFailReason = Text::Conv::kConnEmptyReply;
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
        // T-916（D-117）：空回复同属本轮收尾——顺手清工具循环上下文/轮数/暂停态/思考工具元数据，
        // 避免残留到下一轮（旧实现只清图，工具态与元数据会串轮）。
        resetToolLoop();
        clearTurnMeta();
        m_lastError = Text::Conv::kEmptyReply;
        emit busyChanged();
        emit streamingChanged();
        emit errorChanged();
        return;
    }
    // T-255：把这一轮收到的图片挂到 assistant 消息上。
    // 用成员列表而不是从 fullText 里挖——图片是流式过程中由 imageReceived 单独收下的，
    // 落盘时机与文字无关（图可能先到）。
    // T-999（D-116）：本轮思考过程与工具步骤一并随消息落盘（折叠卡片数据源）。
    appendMessageFull(QStringLiteral("assistant"), fullText, m_pendingReplyImages,
                      QStringLiteral("markdown"), QString(), m_pendingReasoning,
                      m_pendingToolSteps);
    m_pendingReplyImages.clear();
    clearTurnMeta();
    if (m_streamTimer)
        m_streamTimer->stop();
    resetToolLoop();   // D-92：本轮结束，清工具循环状态（T-916：含暂停态）
    // D-94：**正常回复必须清除旧错误**。否则上一轮撞工具上限/空回复设的红条
    // 会残留到这一轮——模型明明正常答了，界面还挂着"工具调用次数过多"（用户截图误报）。
    // 错误条只应反映"当前这次交互"的状态，不该跨轮累积。
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    save();
    emit busyChanged();
    emit streamingChanged();
}

// D-92：模型本轮调用工具 → 执行 → 结果回传续问。
// 上限 kMaxToolRounds 防无限循环；directResult 工具结果直呈用户（防编造，D-80）。
void ConversationExtension::onToolCalls(int requestId, const QList<ToolCall> &calls)
{
    if (requestId != m_activeRequest || !m_bus)
        return;
    m_activeRequest = 0;
    m_streamingText.clear();
    emit streamingChanged();

    if (m_toolRound >= kMaxToolRounds) {
        // T-916（D-117）：用户拍板「5 轮太少，改成 20 次；超过要给提示问是否继续」。
        // 撞上限**不直接终止**：暂停并保留本轮上下文/已收工具结果/思考与步骤元数据，
        // 置 toolLimitReached 等用户选「继续」（保留上下文续问模型）或「停止」（部分结果直呈）。
        // 注意这里不写 lastError（这不是错误，不该弹红条）、不落盘、不直呈——都交给用户决定。
        m_busy = false;
        if (!m_toolLimitReached) {
            m_toolLimitReached = true;
            emit toolLimitChanged();
        }
        emit busyChanged();
        return;
    }
    ++m_toolRound;

    // 把模型的 assistant(tool_calls) 消息记入本轮上下文
    ChatMessage asst;
    asst.role = QStringLiteral("assistant");
    asst.toolCalls = calls;
    m_toolContext.append(asst);

    // D-110：不再在 GUI 线程同步 invokeTool（网络工具会钉死主线程 15~25s/条，
    // 用户截图实证界面冻结）。改为异步批处理：逐条投 worker，结果回 GUI 累积。
    startToolBatch(requestId, calls);
}

// ---- D-110：异步工具批处理 ----

void ConversationExtension::startToolBatch(int requestId, const QList<ToolCall> &calls)
{
    m_pendingCalls = calls;
    m_toolBatchRequest = requestId;
    m_batchAllDirect = true;
    m_batchDirectReply.clear();
    m_toolBatchActive = true;
    runNextTool();
}

void ConversationExtension::runNextTool()
{
    if (!m_toolBatchActive)
        return;   // 已被 cancel 中断
    if (m_pendingCalls.isEmpty()) {
        finishToolBatch();
        return;
    }
    const ToolCall tc = m_pendingCalls.takeFirst();
    const QJsonObject args = QJsonDocument::fromJson(tc.arguments.toUtf8()).object();
    const int batchReq = m_toolBatchRequest;
    // 投 worker 线程执行；结果经 QueuedConnection 回 GUI（bus 在 GUI 线程）。
    // 捕获 batchReq：取消/新一轮开始后，旧批结果按 id 失配丢弃，不污染新状态。
    m_bus->invokeToolAsync(tc.name, args,
        [this, tc, batchReq](const QJsonObject &result) {
            if (!m_toolBatchActive || batchReq != m_toolBatchRequest)
                return;   // 已取消或已换批：丢弃迟到结果
            // T-916（D-117）：记下本次成功结果（用于「停止」时直呈，见 collectToolPartial）。
            // 记录工具结果消息（与同步版同语义，D-98 业务正文回传）
            ChatMessage toolMsg;
            toolMsg.role = QStringLiteral("tool");
            toolMsg.toolCallId = tc.id;
            const bool ok = result.value(QStringLiteral("ok")).toBool();
            toolMsg.content = ok
                ? result.value(QStringLiteral("result")).toString()
                : Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString());
            if (ok) {
                const QString doneText = result.value(QStringLiteral("result")).toString();
                if (!doneText.isEmpty())
                    m_toolDoneResults.append(qMakePair(tc.id, doneText));
            }
            m_toolContext.append(toolMsg);
            // T-999（D-116）：工具步骤摘要随消息落盘（名称/参数/结果/是否成功），
            // 气泡里渲染成可折叠卡片；参数与结果截断，避免把整篇文件写进历史。
            {
                QJsonObject step;
                step.insert(QStringLiteral("name"), tc.name);
                step.insert(QStringLiteral("args"), clipSummary(tc.arguments, 200));
                step.insert(QStringLiteral("result"), clipSummary(toolMsg.content, 300));
                step.insert(QStringLiteral("ok"), ok);
                m_pendingToolSteps.append(step);
            }

            const CapabilityBus::ToolSpec *spec = m_bus->findTool(tc.name);
            if (spec && spec->directResult) {
                m_batchDirectReply += result.value(QStringLiteral("ok")).toBool()
                    ? result.value(QStringLiteral("result")).toString()
                    : Text::Conv::kExecFailed.arg(result.value(QStringLiteral("error")).toString());
                m_batchDirectReply += QLatin1Char('\n');
            } else {
                m_batchAllDirect = false;
            }
            runNextTool();   // 下一条（或收尾）
        });
}

void ConversationExtension::finishToolBatch()
{
    m_toolBatchActive = false;
    if (m_batchAllDirect && !m_batchDirectReply.isEmpty()) {
        // 全部是直呈工具：结果直接给用户，不再续问模型。
        // T-999：工具步骤与思考过程随这条直呈消息落盘（折叠卡片可回看）。
        appendMessageFull(QStringLiteral("assistant"), m_batchDirectReply.trimmed(),
                          QStringList(), QStringLiteral("plain"), QString(),
                          m_pendingReasoning, m_pendingToolSteps);
        clearTurnMeta();
        resetToolLoop();
        m_busy = false;
        save();
        emit busyChanged();
        emit messagesChanged();
        return;
    }

    // 有取数工具：把结果回传模型续答（read_file 等）。
    // D-94：续问前清旧错误——工具循环跨多轮，上一轮的 error 不该残留到续问。
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    m_activeRequest = m_llm->chat(m_toolContext, buildToolsJson());
    if (m_activeRequest == 0) {
        m_busy = false;
        resetToolLoop();   // T-916：续问失败同属收尾，清上下文/轮数/暂停态
        m_lastError = Text::Conv::kToolRelayFail;
        emit busyChanged();
        emit errorChanged();
    }
}

// T-916（D-117）：工具循环撞上限（kMaxToolRounds）后，用户选「继续」——
// 保留本轮上下文（含前 20 轮 tool 结果），轮数归零再续问模型。
bool ConversationExtension::continueToolLoop()
{
    if (!m_toolLimitReached || m_busy || !m_llm)
        return false;
    m_toolRound = 0;
    clearToolLimit();
    m_busy = true;
    emit busyChanged();
    m_activeRequest = m_llm->chat(m_toolContext, buildToolsJson());
    if (m_activeRequest == 0) {
        m_busy = false;
        resetToolLoop();
        m_lastError = Text::Conv::kToolRelayFail;
        emit busyChanged();
        emit errorChanged();
        return false;
    }
    return true;
}

// T-916（D-117）：工具循环撞上限后，用户选「停止」——把本轮已成功的工具结果
// 直呈给用户（不浪费已读到的内容），思考过程与工具步骤随消息落盘，清整轮状态。
void ConversationExtension::stopToolLoop()
{
    if (!m_toolLimitReached)
        return;
    const QString partial = collectToolPartial();
    if (!partial.isEmpty()) {
        appendMessageFull(QStringLiteral("assistant"), partial.trimmed(),
                          QStringList(), QStringLiteral("plain"), QString(),
                          m_pendingReasoning, m_pendingToolSteps);
        save();
    }
    clearTurnMeta();
    resetToolLoop();
    if (m_streamTimer)
        m_streamTimer->stop();
    m_streamingText.clear();
    m_busy = false;
    emit busyChanged();
    emit streamingChanged();
    if (!partial.isEmpty())
        emit messagesChanged();
}

// T-916（D-117）：把本轮已成功执行的工具结果拼成可直呈文本（按调用顺序、去重）。
QString ConversationExtension::collectToolPartial() const
{
    QString partial;
    QSet<QString> seen;
    for (const QPair<QString, QString> &p : m_toolDoneResults) {
        if (seen.contains(p.first))
            continue;
        seen.insert(p.first);
        if (!p.second.isEmpty())
            partial += p.second + QLatin1Char('\n');
    }
    if (!partial.isEmpty())
        return partial;
    // 兜底：启动前/旧数据没有 m_toolDoneResults 时，从 tool 消息里提取（兼容旧语义：
    // content 是 JSON 信封且 ok=true 才取 result）。
    for (const ChatMessage &m : m_toolContext) {
        if (m.role == QLatin1String("tool") && !m.toolCallId.isEmpty()
            && !seen.contains(m.toolCallId)) {
            seen.insert(m.toolCallId);
            const QJsonObject r = QJsonDocument::fromJson(m.content.toUtf8()).object();
            if (r.value(QStringLiteral("ok")).toBool()) {
                const QString t = r.value(QStringLiteral("result")).toString();
                if (!t.isEmpty())
                    partial += t + QLatin1Char('\n');
            }
        }
    }
    return partial;
}

void ConversationExtension::clearToolLimit()
{
    if (!m_toolLimitReached)
        return;
    m_toolLimitReached = false;
    emit toolLimitChanged();
}

void ConversationExtension::resetToolLoop()
{
    m_toolContext.clear();
    m_toolRound = 0;
    m_toolDoneResults.clear();
    clearToolLimit();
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
    if (m_streamTimer)
        m_streamTimer->stop();
    // T-255：失败时图片也不该留下——这条回复根本没成，图挂上去等于凭空多一张来源不明的图
    m_pendingReplyImages.clear();
    clearTurnMeta();
    resetToolLoop();   // D-92：失败须中断工具循环（T-916：含暂停态）
    m_busy = false;
    m_lastError = message;
    emit busyChanged();
    emit streamingChanged();
    emit errorChanged();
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
    m_sessionDirty = true;
    rebuildAllRows();
    resetModelToWindow();
    save();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::injectErrorForTest(const QString &msg)
{
    m_lastError = msg;
    emit errorChanged();
}

void ConversationExtension::simulateFinishedForTest(const QString &fullText)
{
    // 走真实 onFinished 路径：设一个活跃请求 id，再调 onFinished。
    // 验"正常回复清除旧错误"（D-94 误报修复）这条真实链路，不是复制品。
    m_activeRequest = 999999;
    m_busy = true;
    onFinished(999999, fullText);
}

// ---- T-996（D-113）：模型回复多格式渲染 ----

QString ConversationExtension::normalizeFormat(const QString &role, const QString &format)
{
    const QString f = format.trimmed().toLower();
    if (f == QLatin1String("markdown") || f == QLatin1String("md"))
        return QStringLiteral("markdown");
    if (f == QLatin1String("plain") || f == QLatin1String("text"))
        return QStringLiteral("plain");
    if (!f.isEmpty()) {
        // 未知格式值：回退纯文本并留痕（渲染仍稳定，不影响对话流程）
        qWarning().noquote() << "[DeskMate][conversation] 未知消息格式，回退 plain：" << format;
        return QStringLiteral("plain");
    }
    // 缺省（旧历史没有 format 字段）：模型回复按 markdown（用户原话"他们返回的好像是md格式的"），
    // 用户消息与本地直呈按 plain（不把用户的 * 号/中文标点当 Markdown 语法解析）。
    return role == QLatin1String("assistant") ? QStringLiteral("markdown")
                                               : QStringLiteral("plain");
}

MarkdownTheme ConversationExtension::themeFromMap(const QVariantMap &map)
{
    MarkdownTheme t;   // C++ 默认兜底
    auto str = [&map](const QString &key, QString *out) {
        if (!map.contains(key))
            return;
        const QString v = map.value(key).toString().trimmed();
        if (!v.isEmpty())
            *out = v;
    };
    str(QStringLiteral("text"), &t.textColor);
    str(QStringLiteral("link"), &t.linkColor);
    str(QStringLiteral("codeBg"), &t.codeBg);
    str(QStringLiteral("codeText"), &t.codeText);
    str(QStringLiteral("inlineCodeBg"), &t.inlineCodeBg);
    str(QStringLiteral("inlineCodeText"), &t.inlineCodeText);
    str(QStringLiteral("quoteText"), &t.quoteText);
    str(QStringLiteral("quoteBg"), &t.quoteBg);
    str(QStringLiteral("tableBorder"), &t.tableBorder);
    str(QStringLiteral("tableHeadBg"), &t.tableHeadBg);
    str(QStringLiteral("rule"), &t.ruleColor);
    str(QStringLiteral("imageLabel"), &t.imageLabel);
    if (map.contains(QStringLiteral("bodyPx"))) {
        const int v = map.value(QStringLiteral("bodyPx")).toInt();
        if (v > 0)
            t.bodyPx = v;
    }
    if (map.contains(QStringLiteral("headingMaxPx"))) {
        const int v = map.value(QStringLiteral("headingMaxPx")).toInt();
        if (v > 0)
            t.headingMaxPx = v;
    }
    return t;
}

QString ConversationExtension::renderMessageHtml(const QString &content, const QString &format,
                                                 const QVariantMap &theme) const
{
    // T-999（D-116）：渲染缓存——同一条消息（内容/格式/主题不变）只解析一次。
    // 卡顿根因之一：QML 每次绑定重算都跨 C++ 全量解析 Markdown；缓存键含主题，
    // 主题变（换令牌/改配置重载）自然失效，无需显式清理。
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(content.toUtf8());
    h.addData("\n#fmt=");
    h.addData(format.toUtf8());
    h.addData("\n#theme=");
    QStringList keys = theme.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString &k : keys) {
        h.addData(k.toUtf8());
        h.addData("=");
        h.addData(theme.value(k).toString().toUtf8());
        h.addData(";");
    }
    const QString cacheKey = QString::fromLatin1(h.result().toHex());
    const auto hit = m_htmlCache.constFind(cacheKey);
    if (hit != m_htmlCache.constEnd())
        return hit.value();

    const MarkdownTheme t = themeFromMap(theme);
    QString html;
    if (normalizeFormat(QStringLiteral("assistant"), format) == QLatin1String("markdown"))
        html = markdownToHtml(content, t);
    else   // plain：用户消息/本地直呈/未知格式——转义 + 换行 → <br> + http(s) 裸链
        html = renderPlainTextHtml(content, t);
    if (m_htmlCache.size() > 600)
        m_htmlCache.clear();
    m_htmlCache.insert(cacheKey, html);
    return html;
}

QString ConversationExtension::renderStreamingHtml(const QString &text, const QVariantMap &theme) const
{
    // 流式回复是模型输出（Markdown），每次增量都重算整段（输入有上限、纯函数足够快）。
    return markdownToHtml(text, themeFromMap(theme));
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

void ConversationExtension::simulateReasoningForTest(const QString &text)
{
    m_pendingReasoning += text;
}

void ConversationExtension::injectToolLimitForTest(bool reached)
{
    if (m_toolLimitReached == reached)
        return;
    m_toolLimitReached = reached;
    emit toolLimitChanged();
}

// T-916（D-117）：测试钩子——临时把 LLM 替身换进来（脱离网络驱动工具循环/续问链路）。
// 先解绑旧连接、再接替身五条信号；传 nullptr 恢复（自测结束必须恢复，避免影响后续断言）。
void ConversationExtension::setLlmForTest(ILlmClient *llm)
{
    if (m_llm)
        disconnect(m_llm, nullptr, this, nullptr);
    m_llm = llm;
    if (m_llm) {
        connectLlm();
        // 替身自带配置（isConfigured 恒真），不再走凭据管理器重算。
        m_lastError.clear();
        m_busy = false;
        m_activeRequest = 0;
        m_suppressTools = false;
    }
}

void ConversationExtension::simulateToolStepForTest(const QString &name, const QString &args,
                                                    const QString &result, bool ok)
{
    QJsonObject step;
    step.insert(QStringLiteral("name"), name);
    step.insert(QStringLiteral("args"), clipSummary(args, 200));
    step.insert(QStringLiteral("result"), clipSummary(result, 300));
    step.insert(QStringLiteral("ok"), ok);
    m_pendingToolSteps.append(step);
}

QString ConversationExtension::renderMessageBody(const QString &raw) const
{
    // T-996（D-113）：逻辑收口到 MarkdownRender::renderPlainTextHtml（转义→换行<br>→
    // 仅 http(s) 裸链自动成 <a>），保留本签名兼容旧调用点与 E23 断言。
    return renderPlainTextHtml(raw, MarkdownTheme());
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
                                              const QJsonArray &tools, const QJsonArray &files)
{
    QJsonObject o;
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("content"), content);
    // T-996（D-113）：只落原始 content + format 标记，不落渲染 HTML（历史文件保持轻量、
    // 主题变了也能按当下主题重渲染）；旧历史缺 format 时 messages() 按角色补默认。
    o.insert(QStringLiteral("format"), normalizeFormat(role, format));
    if (!imagePaths.isEmpty()) {
        // 只存路径不存 base64：图片可能几 MB，存进来会让对话历史文件膨胀、
        // 且每次请求都重新序列化。渲染时按路径直接读缩略图。
        QJsonArray arr;
        for (const QString &p : imagePaths)
            arr.append(p);
        o.insert(QStringLiteral("images"), arr);
    }
    // T-1000（D-119）：附件只落路径引用元数据（path/name/kind/size/isDir），
    // 不落文本内容（历史保持轻量；上下文在 buildContext 现读现拼）。
    if (!files.isEmpty())
        o.insert(QStringLiteral("files"), files);
    // T-999（D-116）：时间戳随消息落盘；旧历史缺该字段时 QML 不显示时间也不插分隔。
    o.insert(QStringLiteral("time"), isoTime.isEmpty()
        ? QDateTime::currentDateTime().toString(Qt::ISODate) : isoTime);
    // T-999：思考过程与工具调用步骤随 assistant 消息落盘，供气泡渲染可折叠卡片；
    // 不参与 buildContext 发回模型（只是展示元数据，不是回答正文）。
    if (!reasoning.isEmpty())
        o.insert(QStringLiteral("reasoning"), reasoning);
    if (!tools.isEmpty())
        o.insert(QStringLiteral("tools"), tools);
    // 窗口语义：m_loadedCount = 可见窗口条数（尾部窗口），不变式：
    //   model.count() == min(m_loadedCount, m_history.size()) 且 model 行 == m_allRows 尾部切片。
    m_history.append(o);
    m_sessionDirty = true;
    // T-999（D-116）：增量维护全量行缓存与可见窗口模型——
    // 新消息只 append 一行（已有 delegate 全部保留，不重建），窗口满/ FIFO 截断才丢头部。
    // dateLabel 按全量历史最后一条有效日期算，与 rebuildAllRows() 的口径一致。
    QDate prevDate;
    for (int i = m_history.size() - 2; i >= 0; --i) {
        const QString iso = m_history.at(i).toObject().value(QStringLiteral("time")).toString();
        const QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
        if (dt.isValid()) {
            prevDate = dt.toLocalTime().date();
            break;
        }
    }
    const QVariantMap row = makeRow(o, &prevDate);
    m_allRows.append(row);
    int dropped = 0;
    while (m_history.size() > kMaxMessages) {
        m_history.removeAt(0);
        if (!m_allRows.isEmpty())
            m_allRows.removeFirst();
        ++dropped;
    }
    if (m_model) {
        if (dropped == 0 && m_model->count() < m_loadedCount) {
            // 窗口还没填满（历史短）：直接追加一行。
            m_model->appendRow(row);
        } else {
            // 窗口已满（尾部滑动：丢头一条、追加新的一条）或 FIFO 截断了 dropped 条。
            const int dropCount = qMax(dropped, 1);
            for (int i = 0; i < dropCount; ++i)
                m_model->removeFirst();
            m_model->appendRow(row);
        }
    }
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

void ConversationExtension::clearTurnMeta()
{
    m_pendingReasoning.clear();
    m_pendingToolSteps = QJsonArray();
}

void ConversationExtension::onReasoning(int requestId, const QString &text)
{
    if (requestId == m_connCheckRequestId)
        return;   // 自检请求的思考过程不进对话
    if (requestId != m_activeRequest)
        return;
    m_pendingReasoning += text;
}

QVariantMap ConversationExtension::searchMessages(const QString &keyword, const QString &fromDate,
                                                 const QString &toDate) const
{
    // T-916（D-117）：页内搜索——遍历全量历史（不受分页窗口限制），按关键词（大小写不敏感，
    // 只匹配正文）+ 日期起止（yyyy-MM-dd，本地日期）筛选。
    // 返回 {dateInvalid, results:[{index, role, time, timeLabel, dateText, snippet}]}；
    // index 为全量历史下标，供点击结果后 revealMessage(index) 定位。
    QVariantMap out;
    out.insert(QStringLiteral("dateInvalid"), false);
    QVariantList results;
    QDate from;
    QDate to;
    const QString fromStr = fromDate.trimmed();
    const QString toStr = toDate.trimmed();
    if (!fromStr.isEmpty()) {
        from = QDate::fromString(fromStr, QStringLiteral("yyyy-MM-dd"));
        if (!from.isValid()) {
            out.insert(QStringLiteral("dateInvalid"), true);
            out.insert(QStringLiteral("results"), results);
            return out;
        }
    }
    if (!toStr.isEmpty()) {
        to = QDate::fromString(toStr, QStringLiteral("yyyy-MM-dd"));
        if (!to.isValid()) {
            out.insert(QStringLiteral("dateInvalid"), true);
            out.insert(QStringLiteral("results"), results);
            return out;
        }
    }
    if (from.isValid() && to.isValid() && from > to) {
        out.insert(QStringLiteral("dateInvalid"), true);
        out.insert(QStringLiteral("results"), results);
        return out;
    }
    const QString kw = keyword.trimmed();
    const bool hasKw = !kw.isEmpty();
    const bool hasRange = from.isValid() || to.isValid();
    if (!hasKw && !hasRange) {
        out.insert(QStringLiteral("results"), results);
        return out;
    }
    for (int i = 0; i < m_history.size(); ++i) {
        const QJsonObject o = m_history.at(i).toObject();
        const QString role = o.value(QStringLiteral("role")).toString();
        const QString content = o.value(QStringLiteral("content")).toString();
        if (hasKw && !content.contains(kw, Qt::CaseInsensitive))
            continue;
        const QString iso = o.value(QStringLiteral("time")).toString();
        if (hasRange) {
            const QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
            if (!dt.isValid())
                continue;
            const QDate d = dt.toLocalTime().date();
            if (from.isValid() && d < from)
                continue;
            if (to.isValid() && d > to)
                continue;
        }
        const QVariantMap row = makeRow(o, nullptr);
        QVariantMap item;
        item.insert(QStringLiteral("index"), i);
        item.insert(QStringLiteral("role"), role);
        item.insert(QStringLiteral("time"), iso);
        item.insert(QStringLiteral("timeLabel"), row.value(QStringLiteral("timeLabel")).toString());
        item.insert(QStringLiteral("dateText"), row.value(QStringLiteral("dateText")).toString());
        item.insert(QStringLiteral("snippet"), searchSnippet(content, kw));
        results.append(item);
    }
    out.insert(QStringLiteral("results"), results);
    return out;
}

int ConversationExtension::revealMessage(int index)
{
    // T-916（D-117）：定位到第 index 条（全量历史下标）——若它在当前分页窗口之外，
    // 把窗口往前扩到包含它（模型 resetRows），返回它在当前窗口模型中的行号。
    if (index < 0 || index >= m_history.size() || !m_model)
        return -1;
    const int start = m_history.size() - m_loadedCount;
    if (index < start) {
        m_loadedCount = m_history.size() - index;
        m_model->resetRows(m_allRows.mid(index));
        emit visibleMessagesChanged();
        emit pageChanged();
    }
    const int row = index - loadedStart();
    return (row >= 0 && row < m_model->count()) ? row : -1;
}

int ConversationExtension::loadOlder(int count)
{
    const int want = count > 0 ? count : kPageSize;
    const int older = loadedStart();
    if (older <= 0 || !m_model)
        return 0;
    const int n = qMin(want, older);
    const int start = older - n;
    const QVariantList rows = m_allRows.mid(start, n);
    if (rows.isEmpty())
        return 0;
    // T-999（D-116）：纯头部插入 n 行（增量，不动已有 delegate）。
    // 窗口首行的日期分隔由上层的「index===0 且 dateText 非空」兜底渲染，
    // 因此这里不修改行内 dateLabel（全量缓存保持与 rebuildAllRows 完全一致）。
    m_model->prependRows(rows);
    // 窗口纳入的行数 = 模型行数（尾部窗口语义，m_loadedCount 与模型保持一致）。
    m_loadedCount = m_model->count();
    emit visibleMessagesChanged();
    emit pageChanged();
    return n;
}

void ConversationExtension::clearHistory()
{
    cancel();
    m_history = QJsonArray();
    m_sessionDirty = true;
    m_allRows.clear();
    m_loadedCount = kInitialWindow;
    if (m_model)
        m_model->clearAll();
    clearTurnMeta();
    resetToolLoop();   // T-916：清空历史同时清工具循环暂停态（cancel 已清，这里覆盖直接调用）
    m_htmlCache.clear();
    save();
    emit messagesChanged();
    emit visibleMessagesChanged();
    emit pageChanged();
}

} // namespace DeskMate
