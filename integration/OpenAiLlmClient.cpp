#include "integration/OpenAiLlmClient.h"
#include "interfaces/TextCatalog.h"
#include "integration/LlmErrorText.h"
#include "integration/ConversationFormat.h"   // T-1021（D-131）：出站消息归一化

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkRequest>
#include <QAuthenticator>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QDebug>
#include <QDir>
#include <QDateTime>
#include <QUrl>
#include <QtConcurrent/QtConcurrent>
#include <QMutexLocker>

namespace DeskMate {

namespace {
// 按扩展名推断 MIME（T-240）。
// 只按扩展名而不读文件头：调用方已经把可选范围限制在常见图片格式，
// 为这点收益去做魔数嗅探不值得；判错时服务端会明确报"不支持的图片格式"。
QString guessImageMime(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"))
        return QStringLiteral("image/jpeg");
    if (suffix == QLatin1String("webp"))
        return QStringLiteral("image/webp");
    if (suffix == QLatin1String("gif"))
        return QStringLiteral("image/gif");
    if (suffix == QLatin1String("bmp"))
        return QStringLiteral("image/bmp");
    return QStringLiteral("image/png");
}

// T-255：把模型给的图片 URL（或 data: base64 内联）落成本地临时文件。
// 返回空字符串表示这次没拿到图（**不抛错、不中断回复**）：
// 图挂了就只显示文字，比整条回复失败合理得多。
//
// 两种形态都要处理：
//   · https://...      —— 少数厂商返回外部链接，异步下载（这里用同步阻塞等待）
//   · data:image/png;base64,xxxx —— 多数厂商内联返回，直接解码
QString saveReplyImageFromUrl(const QString &url, const QString &idHint, const QString &imagesDir)
{
    QByteArray raw;
    QString suffix = QStringLiteral("png");

    if (url.startsWith(QLatin1String("data:"), Qt::CaseInsensitive)) {
        const int comma = url.indexOf(QLatin1Char(','));
        if (comma < 0)
            return QString();
        const QString header = url.left(comma);
        raw = QByteArray::fromBase64(url.mid(comma + 1).toLatin1());
        if (header.contains(QLatin1String("image/jpeg")) || header.contains(QLatin1String("image/jpg")))
            suffix = QStringLiteral("jpg");
        else if (header.contains(QLatin1String("image/webp")))
            suffix = QStringLiteral("webp");
        else if (header.contains(QLatin1String("image/gif")))
            suffix = QStringLiteral("gif");
    } else if (url.startsWith(QLatin1String("http"), Qt::CaseInsensitive)) {
        // 只放行 http(s)：模型若返回 file:///C:/... 一律不读盘。
        // T-949：本函数现在只在 QtConcurrent 后台线程里被调用（见 consumeContent），
        // 这里的局部事件循环属于后台线程，**不是主线程嵌套**——流式 UI 不被阻塞。
        QNetworkAccessManager nam;
        QNetworkRequest req{QUrl(url)};
        QNetworkReply *reply = nam.get(req);
        QEventLoop loop;
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        if (reply->error() == QNetworkReply::NoError)
            raw = reply->readAll();
        reply->deleteLater();
    } else {
        return QString();       // file: / javascript: 等一律拒绝
    }

    if (raw.isEmpty())
        return QString();

    // D-111：回复图落保存根 images/（组合根注入；未注入/空 → 不落图，绝不回退系统 temp）。
    if (imagesDir.isEmpty())
        return QString();
    QDir tmpDir(imagesDir);
    if (!tmpDir.exists() && !tmpDir.mkpath(QStringLiteral(".")))
        return QString();
    const QString path = tmpDir.filePath(
        QStringLiteral("reply-%1-%2.%3").arg(idHint).arg(QDateTime::currentMSecsSinceEpoch()).arg(suffix));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write(raw);
    f.close();
    return path;
}

// T-1033（D-138）：判断错误体是否为「不支持护栏参数」（仅对带了两参数的请求降级重发用）。
// T-1036（D-141）：请求体不再带 max_tokens（截断推理型模型思考的根因），这里同步去掉。
bool looksLikeUnsupportedGuardParam(const QString &rawLower)
{
    const bool mentionsParam = rawLower.contains(QStringLiteral("frequency_penalty"))
        || rawLower.contains(QStringLiteral("presence_penalty"));
    if (!mentionsParam)
        return false;
    return rawLower.contains(QStringLiteral("unsupported"))
        || rawLower.contains(QStringLiteral("not support"))
        || rawLower.contains(QStringLiteral("不支持"))
        || rawLower.contains(QStringLiteral("unknown"))
        || rawLower.contains(QStringLiteral("invalid"))
        || rawLower.contains(QStringLiteral("extra"))
        || rawLower.contains(QStringLiteral("unrecognized"));
}
} // namespace

OpenAiLlmClient::OpenAiLlmClient(QObject *parent)
    : ILlmClient(parent)
    , m_idleTimer(new QTimer(this))
    , m_connectTimer(new QTimer(this))
{
    m_idleTimer->setSingleShot(true);
    m_idleTimer->setInterval(m_idleMs);
    m_connectTimer->setSingleShot(true);
    m_connectTimer->setInterval(kConnectMs);
    connect(m_idleTimer, &QTimer::timeout, this, [this]() {
        // 首包迟迟不来 / 流中途长时间无新数据 → 判超时。
        //
        // T-243：这里必须区分两种情况，否则会把"模型正在思考"误报成"没响应"。
        // 推理型模型（o1/r1 类、长思考模型）在吐第一个字之前可能真的要想十几二十秒，
        // 且这段时间一个字节都不发。所以：
        //   · 一个字都还没收到 → 是"首个字迟迟不来"，用较长阈值（kFirstTokenMs）
        //   · 已经收到内容     → 是"流中途卡住"，用较短阈值（kIdleMs）
        //
        // T-1034（D-139）：原实现先 cancel() 再用 m_fullText 判分支——cancel() 在
        // m_reply 非空时会 resetRequestState() 清空 m_fullText，于是真实卡住永远落进
        // "迟迟没有开始回答（90 秒）"分支，"中途停住（已输出 N 字）"只在残留状态里
        // 偶然出现（N 还是上一条回复的字数）。现改为先快照 id 与已输出字数，再 cancel。
        const int id = m_activeId;
        if (id <= 0)
            return;   // 没有进行中的请求：过期/残留计时器一律忽略，绝不发事件
        const int produced = m_fullText.size();
        const int waitedSec = qMax(1, (produced > 0 ? m_idleMs : m_firstTokenMs) / 1000);
        cancel();
        // T-1039（D-143）：两条文案迁入 TextCatalog（关键词不变），并按分类发结构化信号。
        emitClassifiedFailure(id, llmClassifyIdleTimeout(produced == 0, produced, waitedSec));
    });
    connect(m_connectTimer, &QTimer::timeout, this, [this]() {
        const int id = m_activeId;
        if (id <= 0)
            return;
        cancel();
        emitClassifiedFailure(id, llmClassifyConnectTimeout());
    });
    // 收到 401/407 时 Qt 会先发 authenticationRequired 并挂起等待凭据；
    // 我们的凭据只能来自配置，立即 abort 以让 reply 马上以错误结束（否则请求会一直挂着）。
    connect(&m_nam, &QNetworkAccessManager::authenticationRequired, this,
            [this](QNetworkReply *reply, QAuthenticator *auth) {
        Q_UNUSED(auth)
        if (reply == m_reply)
            reply->abort();
    });
}

OpenAiLlmClient::~OpenAiLlmClient()
{
    cancel();
}

void OpenAiLlmClient::setConfig(const LlmConfig &config)
{
    m_config = config;
}

void OpenAiLlmClient::resetRequestState()
{
    m_buffer.clear();
    m_fullText.clear();
    m_reasoningText.clear();
    m_sawDone = false;
    m_sawReasoningOnly = false;   // T-924：每轮重置，否则上一轮的判定会污染这一轮
    m_replyImages.clear();   // T-255：每次请求重置，避免上一轮的图串到这一轮
    m_pendingToolCalls.clear();   // D-92：每轮重置工具调用累积
    m_sawToolCalls = false;
    m_finishReason.clear();   // T-1036（D-141）：每轮重置 finish_reason
}

void OpenAiLlmClient::setEndpointOverride(const QString &url)
{
    m_endpointOverride = url;
}

void OpenAiLlmClient::setIdleTimeoutsForTest(int firstTokenMs, int idleMs)
{
    if (firstTokenMs > 0)
        m_firstTokenMs = firstTokenMs;
    if (idleMs > 0)
        m_idleMs = idleMs;
    if (m_idleTimer && !m_idleTimer->isActive())
        m_idleTimer->setInterval(m_idleMs);
}

QString OpenAiLlmClient::endpointFor(const LlmConfig &config) const
{
    QString base = m_endpointOverride.isEmpty() ? config.baseUrl : m_endpointOverride;
    base = base.trimmed();
    if (base.isEmpty())
        return QString();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    // 用户可能直接填完整的 chat/completions 地址，此时不再补后缀
    if (base.endsWith(QLatin1String("/chat/completions")))
        return base;
    return base + QStringLiteral("/chat/completions");
}

int OpenAiLlmClient::chat(const QList<ChatMessage> &messages, const QJsonArray &tools)
{
    return sendChat(m_config, messages, tools);
}

int OpenAiLlmClient::chatWithConfig(const LlmConfig &config,
                                    const QList<ChatMessage> &messages,
                                    const QJsonArray &tools)
{
    return sendChat(config, messages, tools);
}

int OpenAiLlmClient::sendChat(const LlmConfig &config,
                              const QList<ChatMessage> &messages,
                              const QJsonArray &tools)
{
    if (!config.isComplete() && m_endpointOverride.isEmpty())
        return 0;

    // 同一时刻只允许一个请求：新请求取消旧请求（旧请求不收到 finished）
    cancel();

    QNetworkRequest request(endpointFor(config));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    // D-92：免费通道已删除，密钥必有（isComplete 要求）；空密钥仅测试 override 场景
    if (!config.apiKey.isEmpty())
        request.setRawHeader("Authorization", QStringLiteral("Bearer %1").arg(config.apiKey).toUtf8());
    request.setRawHeader("Accept", QStringLiteral("text/event-stream").toUtf8());

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model);
    QJsonArray msgs;
    // T-1021（D-131）：所有模型请求的唯一出口统一归一化——全部 system 合并为一条并置顶。
    // 严格服务端（vLLM/Qwen3）只接受"恰好一条、位于最开头"的 system，否则 400
    // 「System message must be at the beginning.」；这里兜底任何调用方的消息形态。
    const QList<ChatMessage> outgoing = normalizeOutgoingMessages(messages);
    for (const ChatMessage &m : outgoing) {
        QJsonObject o;
        o.insert(QStringLiteral("role"), m.role);

        // ---- D-92：工具循环的两种特殊消息 ----
        if (!m.toolCalls.isEmpty()) {
            // assistant 发起工具调用：content 可为空（模型"只调工具不说话"是正常形态）
            o.insert(QStringLiteral("content"), m.content);
            QJsonArray calls;
            for (const ToolCall &tc : m.toolCalls) {
                QJsonObject fn;
                fn.insert(QStringLiteral("name"), tc.name);
                fn.insert(QStringLiteral("arguments"), tc.arguments.isEmpty()
                          ? QStringLiteral("{}") : tc.arguments);
                QJsonObject c;
                c.insert(QStringLiteral("id"), tc.id);
                c.insert(QStringLiteral("type"), QStringLiteral("function"));
                c.insert(QStringLiteral("function"), fn);
                calls.append(c);
            }
            o.insert(QStringLiteral("tool_calls"), calls);
            msgs.append(o);
            continue;
        }
        if (m.role == QLatin1String("tool")) {
            // 工具执行结果回传：必须带 tool_call_id 与调用对应
            o.insert(QStringLiteral("tool_call_id"), m.toolCallId);
            o.insert(QStringLiteral("content"), m.content);
            msgs.append(o);
            continue;
        }

        if (m.hasImages()) {
            // T-240：OpenAI 多模态格式——content 从字符串变成数组，
            // 文本块与图片块按顺序排列。图片用 data URL 内联，
            // 这样不依赖第三方图床（用户图片不应被上传到别处）。
            QJsonArray parts;
            if (!m.content.isEmpty()) {
                QJsonObject textPart;
                textPart.insert(QStringLiteral("type"), QStringLiteral("text"));
                textPart.insert(QStringLiteral("text"), m.content);
                parts.append(textPart);
            }
            for (const QString &path : m.imagePaths) {
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly))
                    continue;   // 读不到就跳过：宁可少一张图，也不要整个请求失败
                const QByteArray raw = f.readAll();
                f.close();
                if (raw.isEmpty())
                    continue;
                const QString mime = guessImageMime(path);
                const QString dataUrl = QStringLiteral("data:%1;base64,%2")
                                            .arg(mime, QString::fromLatin1(raw.toBase64()));
                QJsonObject imgUrl;
                imgUrl.insert(QStringLiteral("url"), dataUrl);
                QJsonObject imgPart;
                imgPart.insert(QStringLiteral("type"), QStringLiteral("image_url"));
                imgPart.insert(QStringLiteral("image_url"), imgUrl);
                parts.append(imgPart);
            }
            // 图片全部读取失败时退化成纯文本，避免发出 content 空数组的非法请求
            if (parts.isEmpty()) {
                o.insert(QStringLiteral("content"), m.content);
            } else {
                o.insert(QStringLiteral("content"), parts);
            }
        } else {
            o.insert(QStringLiteral("content"), m.content);
        }
        msgs.append(o);
    }
    body.insert(QStringLiteral("messages"), msgs);
    body.insert(QStringLiteral("stream"), true);
    // D-92：工具声明非空时随请求发出（OpenAI function calling 事实标准）
    if (!tools.isEmpty()) {
        body.insert(QStringLiteral("tools"), tools);
        body.insert(QStringLiteral("tool_choice"), QStringLiteral("auto"));
    }
    // T-1033（D-138）：请求体护栏——轻度频率/存在惩罚，抑制模型复读。
    // T-1036（D-141）：**不再设 max_tokens**。对推理型模型（deepseek-v4.1-flash 等），
    // 单轮 max_tokens 同时限制思考与正文，长任务多轮思考会被服务端截断（finish_reason=length），
    // 正文还没开始就结束 → 空正文误报「只返回思考请换模型」。去掉上限后由模型/服务端自身决定
    // 单轮长度；截断仍可能发生，由 onFinished 按 finish_reason 如实提示。
    // 对不支持惩罚参数的模型（如 o1/o3）自动降级：记下不带两参数的 body 供重发。
    m_guardSent = false;
    if (m_guardParamsAllowed) {
        body.insert(QStringLiteral("frequency_penalty"), kFrequencyPenalty);
        body.insert(QStringLiteral("presence_penalty"), kPresencePenalty);
        m_lastRequest = request;
        m_retryBody = body;
        m_retryBody.remove(QStringLiteral("frequency_penalty"));
        m_retryBody.remove(QStringLiteral("presence_penalty"));
        m_guardSent = true;
    }

    ++m_requestId;
    m_activeId = m_requestId;
    resetRequestState();
    m_reply = m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::readyRead, this, &OpenAiLlmClient::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &OpenAiLlmClient::onFinished);

    m_connectTimer->start();
    // 先按"首字超时"给一个宽阈值；收到第一段增量后 onReadyRead 会切换成空闲阈值。
    m_idleTimer->setInterval(m_firstTokenMs);
    m_idleTimer->start();
    return m_requestId;
}

void OpenAiLlmClient::cancel()
{
    m_guardSent = false;
    // T-1034（D-139）：无论有没有 reply，两个计时器都必须停、残留状态都必须清。
    // 原实现 m_reply 为空时直接 return——上一轮收尾时被重启的空闲计时器不会被停掉，
    // 到点后在"无请求"状态里凭空发一条 failed（用户截图里的粉色「中途停住」就是它）。
    m_connectTimer->stop();
    m_idleTimer->stop();
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    resetRequestState();
    m_activeId = 0;
}

QString OpenAiLlmClient::consumeContent(const QJsonValue &content, int requestId)
{
    // T-255：兼容两种 content 形态。
    //
    // 背景：本方法存在之前，代码写的是 `.value("content").toString()`。
    // 对字符串形式没问题，但模型返回**数组**形式时 toString() 得到空串——
    // 于是整条回复变成空白，且**没有任何报错**：用户看到气泡里什么都没有，
    // 日志里也没有异常。这类"静默丢内容"比报错难查得多。
    //
    // 图片处理原则：拿不到就跳过，不中断回复。图挂了只影响那一张，
    // 文字照常拼进 m_fullText——这是"降级"和"丢内容"的区别。
    if (content.isString())
        return content.toString();

    if (!content.isArray())
        return QString();

    QString text;
    for (const QJsonValue &part : content.toArray()) {
        if (!part.isObject())
            continue;
        const QJsonObject obj = part.toObject();
        const QString type = obj.value(QStringLiteral("type")).toString();

        if (type == QLatin1String("text") || type == QLatin1String("output_text")) {
            text += obj.value(QStringLiteral("text")).toString();
            continue;
        }
        if (type != QLatin1String("image_url") && type != QLatin1String("image"))
            continue;

        // url 有时是字符串，有时是 {"url": "..."} 对象，两种都接
        const QJsonValue urlVal = obj.value(QStringLiteral("image_url"));
        const QString url = urlVal.isObject()
                                ? urlVal.toObject().value(QStringLiteral("url")).toString()
                                : urlVal.toString();
        if (url.isEmpty())
            continue;

        // T-949：图下载丢进后台线程，不阻塞流式文字解析（原来同步等待会卡 UI）。
        // 下载完成后经 noteReplyImage 回主线程记录+发信号（Qt::QueuedConnection）。
        const QString idHint = QString::number(requestId);
        // D-111：目录在调用线程现算（读引导文件线程安全），按值捕获进后台 lambda。
        const QString imagesDir = m_imagesDirProvider ? m_imagesDirProvider() : QString();
        QtConcurrent::run([this, url, idHint, requestId, imagesDir]() {
            const QString path = saveReplyImageFromUrl(url, idHint, imagesDir);
            if (path.isEmpty()) {
                qWarning() << "[Llm] 回复中的图片保存失败，已跳过（不影响文字）:" << url.left(64);
                return;
            }
            // 回主线程处理（m_replyImages / 信号都在主线程）
            QMetaObject::invokeMethod(this, [this, requestId, path]() {
                noteReplyImage(requestId, path);
            }, Qt::QueuedConnection);
        });
    }
    return text;
}

void OpenAiLlmClient::noteReplyImage(int requestId, const QString &path)
{
    // T-949：只在主线程调用（invokeMethod QueuedConnection），加锁防御性保护。
    QMutexLocker lk(&m_imageMutex);
    m_replyImages.append(path);
    emit imageReceived(requestId, path);
}

void OpenAiLlmClient::onReadyRead()
{
    parseReadyRead(true);
}

// T-1034（D-139）：SSE 解析本体。armIdle=false 用于 onFinished 收尾捡残留行：
// 那次解析可能再 emit deltaReceived（上层可能同步 cancel），且**绝不能重启空闲计时器**。
void OpenAiLlmClient::parseReadyRead(bool armIdle)
{
    if (!m_reply)
        return;
    m_buffer += m_reply->readAll();

    // T-243：**首包到达 = 连接已成功**，连接超时必须立刻停掉。
    // 原来只在 chat() 里 start、onFinished 里 stop，中间不判——于是"连接 10s 超时"
    // 与"首包 30s 超时"两个计时器在请求建立后同时跑，慢首包（1~9s 才出第一个字）
    // 的请求会在连接计时器到点时被误杀成"连接模型服务超时"。用户说的
    // "有时候正常还是会报错"就是这一条：它报的不是真超时，是计时器没归位。
    m_connectTimer->stop();
    if (armIdle) {
        // 一旦开始有内容，超时语义就从"等首字"改成"流别断"，阈值同步收紧到 m_idleMs。
        if (m_idleTimer->interval() != m_idleMs)
            m_idleTimer->setInterval(m_idleMs);
        m_idleTimer->start();   // 有新数据到达：刷新空闲超时
    }

    int idx;
    while ((idx = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(idx).trimmed();
        m_buffer.remove(0, idx + 1);
        if (!line.startsWith("data:"))
            continue;
        const QByteArray payload = line.mid(5).trimmed();
        if (payload == "[DONE]") {
            m_sawDone = true;
            continue;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(payload);
        if (!doc.isObject())
            continue;
        // T-255：content 可能是字符串，也可能是多模态数组。
        // 这里不再直接 .toString()——那会让数组形式静默变成空串（详见 consumeContent）。
        const QJsonObject choiceObj = doc.object()
                                         .value(QStringLiteral("choices")).toArray()
                                         .at(0).toObject();
        const QJsonObject deltaObj = choiceObj.value(QStringLiteral("delta")).toObject();

        // ---- D-92：流式 tool_calls 累积（按 index 拼 arguments）----
        const QJsonArray tcArr = deltaObj.value(QStringLiteral("tool_calls")).toArray();
        for (const QJsonValue &tv : tcArr) {
            const QJsonObject tc = tv.toObject();
            const int idx = tc.value(QStringLiteral("index")).toInt(0);
            PendingToolCall &p = m_pendingToolCalls[idx];
            const QString id = tc.value(QStringLiteral("id")).toString();
            if (!id.isEmpty())
                p.id = id;
            const QJsonObject fn = tc.value(QStringLiteral("function")).toObject();
            const QString name = fn.value(QStringLiteral("name")).toString();
            if (!name.isEmpty())
                p.name = name;
            p.arguments += fn.value(QStringLiteral("arguments")).toString();
        }
        // T-1036（D-141）：记录 finish_reason（取最后一次非空值）。"length" 表示单轮
        // 输出达到上限被服务端截断——思考、正文、工具参数都可能是半截，收尾时据此分流。
        const QString finishReason =
            choiceObj.value(QStringLiteral("finish_reason")).toString();
        if (!finishReason.isEmpty())
            m_finishReason = finishReason;
        if (finishReason == QLatin1String("tool_calls"))
            m_sawToolCalls = true;

        // T-999（D-116）：思考过程增量（不同厂商字段名不同：reasoning / reasoning_content）。
        // 单独累积并经 reasoningReceived 报出——上层落进 assistant 消息的折叠卡片，
        // 不再像 T-924 之前那样直接丢弃（只留一个 boolean 判空回复）。
        {
            const QJsonValue rv = deltaObj.contains(QStringLiteral("reasoning"))
                ? deltaObj.value(QStringLiteral("reasoning"))
                : deltaObj.value(QStringLiteral("reasoning_content"));
            const QString rdelta = rv.isString() ? rv.toString() : QString();
            if (!rdelta.isEmpty()) {
                m_reasoningText += rdelta;
                m_sawReasoningOnly = true;
                emit reasoningReceived(m_activeId, rdelta);
            } else if (deltaObj.contains(QStringLiteral("reasoning"))
                       || deltaObj.contains(QStringLiteral("reasoning_content"))) {
                // T-924：确实有 reasoning 字段但为空帧——保持"出现过思考过程"的判据不变。
                m_sawReasoningOnly = true;
            }
        }
        const QString delta = consumeContent(deltaObj.value(QStringLiteral("content")), m_activeId);
        if (!delta.isEmpty()) {
            m_fullText += delta;
            emit deltaReceived(m_activeId, delta);
        }
    }
}

void OpenAiLlmClient::onFinished()
{
    if (!m_reply)
        return;
    const int id = m_activeId;
    m_connectTimer->stop();
    m_idleTimer->stop();

    // 先把 socket 里可能残留的最后一行（无换行结尾）也解析掉。
    // T-1034（D-139）：这里必须用 armIdle=false——原实现直接调 onReadyRead()，
    // 它会 m_idleTimer->setInterval(m_idleMs); m_idleTimer->start();，于是**每个
    // 正常结束的请求都会留下一个 30s 空闲计时器**；到点后 m_activeId 已是 0、
    // m_reply 已是 nullptr，cancel() 直接 return 不停表也不清 m_fullText（上一条
    // 回复的残留），随后的分支用残留字数发出一条幽灵 failed —— 就是用户截图里
    // 「模型回答中途停住了（已输出 462 字后 30 秒无新内容）」。
    parseReadyRead(false);
    // 上游（onDelta 的复读熔断等）可能在解析过程中同步 cancel() 把 m_reply 置空。
    if (!m_reply)
        return;

    const QNetworkReply::NetworkError err = m_reply->error();
    const int httpCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // T-924：错误响应体**必须从 m_buffer 里捡回来**。
    //   上面刚调过 onReadyRead()，它已经把回包字节全读进 m_buffer 并按行切分了；
    //   紧接着再调 readAll() 只能读到空串。历史写法正是如此，于是 402 的
    //   {"error":{"code":"FREE_LIMIT",...}} 整段被丢掉，raw 为空 → 落到兜底文案
    //   "网络错误"，用户看到的只有"发了消息对面不回"。这才是"没回复"的真面目：
    //   请求发出去了，服务端明确拒绝，而客户端把拒绝理由吞了。
    //   非 200 时 m_buffer 里是没有 data: 帧的裸 JSON，直接拼回去即可。
    const QByteArray tail = m_reply->readAll();   // 一般为空，但流式场景下不保证
    m_buffer += tail;
    const QString raw = QString::fromUtf8(m_buffer).trimmed();
    m_reply->deleteLater();
    m_reply = nullptr;
    m_activeId = 0;

    // T-1033（D-138）：护栏参数不被该模型支持（400/422 等）→ 去掉三参数用同一请求 id 重发一次，
    // 本客户端实例之后不再带护栏参数（等价于旧行为，不引入新问题）。必须放在错误分支之前：
    // HTTP 4xx 在 Qt 里往往同时带 err != NoError。
    if (m_guardSent && httpCode != 200 && httpCode != 0
        && looksLikeUnsupportedGuardParam(raw.toLower())) {
        m_guardSent = false;
        m_guardParamsAllowed = false;
        resetRequestState();
        m_activeId = id;
        m_reply = m_nam.post(m_lastRequest,
                             QJsonDocument(m_retryBody).toJson(QJsonDocument::Compact));
        connect(m_reply, &QNetworkReply::readyRead, this, &OpenAiLlmClient::onReadyRead);
        connect(m_reply, &QNetworkReply::finished, this, &OpenAiLlmClient::onFinished);
        m_connectTimer->start();
        m_idleTimer->setInterval(m_firstTokenMs);
        m_idleTimer->start();
        return;
    }
    if (err != QNetworkReply::NoError) {
        // D-94：中途连接关闭（模型/服务端断开）与一般网络错误区分开，
        // 且**已收到部分正文时不丢弃**——把已收内容随错误一起呈现，
        // 用户至少看得到半截回复，而不是"发了消息对面不回"。
        // T-1039（D-143）：网络错误枚举映射成纯 int 传给分类函数（断网/拒连/中断/SSL 各自命中）。
        const bool closed = (err == QNetworkReply::RemoteHostClosedError
                             || err == QNetworkReply::TemporaryNetworkFailureError
                             || raw.contains(QLatin1String("connection closed"), Qt::CaseInsensitive)
                             || raw.contains(QLatin1String("Remote host closed"), Qt::CaseInsensitive));
        if (!m_fullText.trimmed().isEmpty()) {
            // 已有部分正文：把已收内容发出，并在末尾附中断说明（一条消息，
            // 不另发 failed——finished 会清 m_activeRequest，再发 failed 会因
            // requestId 失配被上层跳过，提示反而丢）。
            emit finished(id, m_fullText + QStringLiteral("\n\n") + Text::Llm::kPartialReply);
            return;
        }
        if (closed && (httpCode == 0 || httpCode == 200)) {
            emitClassifiedFailure(id, llmClassifyError(
                raw, 0, (err == QNetworkReply::RemoteHostClosedError)
                        ? LlmNetError::RemoteHostClosed
                        : (err == QNetworkReply::TemporaryNetworkFailureError
                               ? LlmNetError::TemporaryNetworkFailure : LlmNetError::None)));
            return;
        }
        int netErr = LlmNetError::None;
        if (httpCode == 0) {
            // HTTP 状态码优先：收到状态码时由分类按状态码/原文判定，传输层关闭不覆盖 HTTP 分类。
            switch (err) {
            case QNetworkReply::HostNotFoundError:
                netErr = LlmNetError::HostNotFound;
                break;
            case QNetworkReply::ConnectionRefusedError:
                netErr = LlmNetError::ConnectionRefused;
                break;
            case QNetworkReply::SslHandshakeFailedError:
                netErr = LlmNetError::SslHandshakeFailed;
                break;
            case QNetworkReply::TimeoutError:
                netErr = LlmNetError::Timeout;
                break;
            case QNetworkReply::RemoteHostClosedError:
                netErr = LlmNetError::RemoteHostClosed;
                break;
            case QNetworkReply::TemporaryNetworkFailureError:
                netErr = LlmNetError::TemporaryNetworkFailure;
                break;
            default:
                break;
            }
        }
        emitClassifiedFailure(id, llmClassifyError(
            raw.isEmpty() ? Text::Llm::kNetworkError : raw, httpCode, netErr));
        return;
    }
    if (httpCode != 200 && httpCode != 0) {
        emitClassifiedFailure(id, llmClassifyError(raw, httpCode));
        return;
    }
    m_guardSent = false;
    // T-1036（D-141）：finish_reason=="length" = 单轮输出达到上限，被服务端截断。
    // 推理型模型（思考 + 正文共用一个上限）最容易撞上：思考写到一半就被切、正文还没开始，
    // 旧实现空正文时误报「只返回思考请换模型」，长任务多轮思考时反复中断。
    // 三个去向分开处理，绝不把半截内容当完整答复、也不执行残缺的工具调用：
    //   ① 工具调用被截断 → 如实失败（不 emit 残缺 tool_calls）；
    //   ② 正文为空且被截断 → 如实说「达到单轮上限被截断」，不再叫用户换模型；
    //   ③ 有部分正文 → 保留已收内容，末尾附截断说明。
    const bool truncated = (m_finishReason == QLatin1String("length"));
    if (!m_sawDone)
        qWarning() << "[Llm] stream ended without [DONE]; fullText length =" << m_fullText.size();
    if (truncated) {
        qWarning() << "[Llm] finish_reason=length（单轮输出达到上限被截断）: reasoning ="
                   << m_reasoningText.size() << "fullText =" << m_fullText.size()
                   << "toolCalls =" << m_pendingToolCalls.size();
    }

    // ---- D-92：本轮是工具调用（finish_reason=tool_calls）----
    // 正文为空是**正常形态**（模型"只调工具不说话"），不能走下面的空回复失败。
    // 有些服务端不给 finish_reason 只给 tool_calls 分片，故以"累积到调用"为准。
    if (m_sawToolCalls || !m_pendingToolCalls.isEmpty()) {
        // T-1036（D-141）：工具调用被 length 截断时 arguments 是半截 JSON，
        // 直接执行会用错参数（甚至把残缺调用当真调用）。如实失败，让用户拆小任务重试。
        if (truncated) {
            emit errorClassified(id, int(LlmErrorKind::Truncated), llmAdviceFor(LlmErrorKind::Truncated));
            emit failed(id, Text::Llm::kToolCallTruncated);
            return;
        }
        QList<ToolCall> calls;
        for (auto it = m_pendingToolCalls.constBegin(); it != m_pendingToolCalls.constEnd(); ++it) {
            ToolCall tc;
            tc.id = it.value().id;
            tc.name = it.value().name;
            tc.arguments = it.value().arguments;
            if (!tc.name.isEmpty())
                calls.append(tc);
        }
        if (!calls.isEmpty()) {
            emit toolCallsReceived(id, calls);
            return;
        }
        // 有 finish_reason=tool_calls 却没拼出任何合法调用：如实报错，不静默当空回复
        emit errorClassified(id, int(LlmErrorKind::EmptyOrToolCall),
                             llmAdviceFor(LlmErrorKind::EmptyOrToolCall));
        emit failed(id, Text::Llm::kBadToolCall);
        return;
    }

    // T-924：HTTP 200 但**正文一个字都没有**——这是最隐蔽的失败形态。
    //   历史行为：直接 emit finished(id, "")，上层 onFinished 会无条件 appendMessage，
    //   于是一条 content 为空串的 assistant 消息进了历史 → 界面上是个空气泡。
    //   用户视角："我发了消息，对面没回复"；日志视角：一切正常，无错可查。
    //   现在改成显式失败，把真实原因说清，不制造"看起来成功了"的假象。
    if (m_fullText.trimmed().isEmpty()) {
        // T-1036（D-141）：被 length 截断与「模型只吐思考」是两回事——前者是单轮长度
        // 不够（模型正常、把任务拆小即可），后者才是模型/通道形态问题。文案分开，
        // 不再把截断误报成「请换个模型」。
        QString why;
        if (truncated) {
            why = m_sawReasoningOnly ? Text::Llm::kReasoningTruncated
                                     : Text::Llm::kTruncatedEmpty;
        } else {
            why = m_sawReasoningOnly ? Text::Llm::kReasoningOnly
                                     : Text::Llm::kNoContent;
        }
        const LlmErrorKind k = truncated ? LlmErrorKind::Truncated : LlmErrorKind::EmptyOrToolCall;
        emit errorClassified(id, int(k), llmAdviceFor(k));
        emit failed(id, why);
        return;
    }

    // T-1036（D-141）：有正文但被截断 → 保留已收内容（不丢半截回复），末尾附截断说明。
    if (truncated) {
        emit finished(id, m_fullText + QStringLiteral("\n\n") + Text::Llm::kTruncatedPartial);
        return;
    }

    emit finished(id, m_fullText);
}

QString OpenAiLlmClient::friendlyError(const QString &raw, int httpCode) const
{
    // T-950 / D2：逻辑抽入 integration/LlmErrorText 纯函数（可无头单测）。
    return llmFriendlyError(raw, httpCode);
}

void OpenAiLlmClient::emitClassifiedFailure(int id, const LlmErrorInfo &info)
{
    // T-1039（D-143）：先发结构化分类（对话层据此记冷却/给建议），再发 failed 文本（契约不变）。
    emit errorClassified(id, int(info.kind), info.advice);
    emit failed(id, info.main);
}

} // namespace DeskMate
