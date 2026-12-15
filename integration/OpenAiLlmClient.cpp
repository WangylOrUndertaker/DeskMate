#include "integration/OpenAiLlmClient.h"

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
#include <QEventLoop>
#include <QDateTime>
#include <QUrl>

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
QString saveReplyImageFromUrl(const QString &url, const QString &idHint)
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
        // 只放行 http(s)：模型若返回 file:///C:/... 一律不读盘
        QNetworkAccessManager nam;
        QNetworkRequest req{QUrl(url)};
        QNetworkReply *reply = nam.get(req);
        QEventLoop loop;
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);   // 图下载不该拖住整条回复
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

    QDir tmpDir(QDir::temp().filePath(QStringLiteral("DeskMate")));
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
} // namespace

OpenAiLlmClient::OpenAiLlmClient(QObject *parent)
    : ILlmClient(parent)
    , m_idleTimer(new QTimer(this))
    , m_connectTimer(new QTimer(this))
{
    m_idleTimer->setSingleShot(true);
    m_idleTimer->setInterval(kIdleMs);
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
        const int id = m_activeId;
        cancel();
        if (m_fullText.isEmpty()) {
            emit failed(id, QStringLiteral(
                "模型迟迟没有开始回答（等待 %1 秒无响应）。"
                "如果这个模型本身较慢，可以稍后重试；反复出现请检查接口地址或换模型。")
                .arg(kFirstTokenMs / 1000));
        } else {
            emit failed(id, QStringLiteral(
                "模型回答中途停住了（已输出 %1 字后 %2 秒无新内容）。请重试。")
                .arg(m_fullText.size())
                .arg(kIdleMs / 1000));
        }
    });
    connect(m_connectTimer, &QTimer::timeout, this, [this]() {
        const int id = m_activeId;
        cancel();
        emit failed(id, QStringLiteral("连接模型服务超时，请检查网络或接口地址"));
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
    m_sawDone = false;
    m_sawReasoningOnly = false;   // T-924：每轮重置，否则上一轮的判定会污染这一轮
    m_replyImages.clear();   // T-255：每次请求重置，避免上一轮的图串到这一轮
}

void OpenAiLlmClient::setEndpointOverride(const QString &url)
{
    m_endpointOverride = url;
}

QString OpenAiLlmClient::endpoint() const
{
    QString base = m_endpointOverride.isEmpty() ? m_config.baseUrl : m_endpointOverride;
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

int OpenAiLlmClient::chat(const QList<ChatMessage> &messages)
{
    if (!m_config.isComplete() && m_endpointOverride.isEmpty())
        return 0;

    // 同一时刻只允许一个请求：新请求取消旧请求（旧请求不收到 finished）
    cancel();

    QNetworkRequest request(endpoint());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    // 免密钥端点（内置默认通道）不带 Authorization 头：部分公共服务对空的 Bearer 令牌返回 401
    if (!m_config.apiKey.isEmpty())
        request.setRawHeader("Authorization", QStringLiteral("Bearer %1").arg(m_config.apiKey).toUtf8());
    request.setRawHeader("Accept", QStringLiteral("text/event-stream").toUtf8());

    QJsonObject body;
    body.insert(QStringLiteral("model"), m_config.model);
    QJsonArray msgs;
    for (const ChatMessage &m : messages) {
        QJsonObject o;
        o.insert(QStringLiteral("role"), m.role);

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

    ++m_requestId;
    m_activeId = m_requestId;
    resetRequestState();
    m_reply = m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::readyRead, this, &OpenAiLlmClient::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &OpenAiLlmClient::onFinished);

    m_connectTimer->start();
    // 先按"首字超时"给一个宽阈值；收到第一段增量后 onReadyRead 会切换成空闲阈值。
    m_idleTimer->setInterval(kFirstTokenMs);
    m_idleTimer->start();
    return m_requestId;
}

void OpenAiLlmClient::cancel()
{
    if (!m_reply)
        return;
    disconnect(m_reply, nullptr, this, nullptr);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
    resetRequestState();
    m_activeId = 0;
    m_connectTimer->stop();
    m_idleTimer->stop();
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

        const QString path = saveReplyImageFromUrl(url, QString::number(requestId));
        if (path.isEmpty()) {
            qWarning() << "[Llm] 回复中的图片保存失败，已跳过（不影响文字）:" << url.left(64);
            continue;
        }
        m_replyImages.append(path);
        emit imageReceived(requestId, path);
    }
    return text;
}

void OpenAiLlmClient::onReadyRead()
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
    // 一旦开始有内容，超时语义就从"等首字"改成"流别断"，阈值同步收紧到 kIdleMs。
    if (m_idleTimer->interval() != kIdleMs)
        m_idleTimer->setInterval(kIdleMs);
    m_idleTimer->start();   // 有新数据到达：刷新空闲超时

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
        const QJsonObject deltaObj = doc.object()
                                         .value(QStringLiteral("choices")).toArray()
                                         .at(0).toObject()
                                         .value(QStringLiteral("delta")).toObject();
        // T-255：content 可能是字符串，也可能是多模态数组。
        // 这里不再直接 .toString()——那会让数组形式静默变成空串（详见 consumeContent）。
        const QString delta = consumeContent(deltaObj.value(QStringLiteral("content")), m_activeId);
        if (!delta.isEmpty()) {
            m_fullText += delta;
            emit deltaReceived(m_activeId, delta);
        } else if (deltaObj.contains(QStringLiteral("reasoning"))) {
            // T-924：只出思维链、正文为空的现象见头文件 m_sawReasoningOnly 的说明。
            // 仅在"确实有内容但不在 content 里"时置位，空帧不置位，避免误判。
            m_sawReasoningOnly = true;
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

    // 先把 socket 里可能残留的最后一行（无换行结尾）也解析掉
    onReadyRead();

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

    if (err != QNetworkReply::NoError) {
        emit failed(id, friendlyError(raw.isEmpty() ? QStringLiteral("网络错误") : raw, httpCode));
        return;
    }
    if (httpCode != 200 && httpCode != 0) {
        emit failed(id, friendlyError(raw, httpCode));
        return;
    }
    if (!m_sawDone)
        qWarning() << "[Llm] stream ended without [DONE]; fullText length =" << m_fullText.size();

    // T-924：HTTP 200 但**正文一个字都没有**——这是最隐蔽的失败形态。
    //   历史行为：直接 emit finished(id, "")，上层 onFinished 会无条件 appendMessage，
    //   于是一条 content 为空串的 assistant 消息进了历史 → 界面上是个空气泡。
    //   用户视角："我发了消息，对面没回复"；日志视角：一切正常，无错可查。
    //   现在改成显式失败，把真实原因说清，不制造"看起来成功了"的假象。
    if (m_fullText.trimmed().isEmpty()) {
        const QString why = m_sawReasoningOnly
            ? QStringLiteral("这条通道的模型只返回了思考过程、没有返回正文，请换个模型后重试")
            : QStringLiteral("模型没有返回任何内容，请稍后重试或换个模型");
        emit failed(id, why);
        return;
    }

    emit finished(id, m_fullText);
}

QString OpenAiLlmClient::friendlyError(const QString &raw, int httpCode) const
{
    // T-924：402 是**内置免费通道的限流码**，必须先于其它分支判定。
    //   实测（2026-12-15）该端点对每个出口 IP 限「45 秒 1 条」：
    //     HTTP 402 {"error":{"code":"FREE_LIMIT",
    //               "message":"Free limit reached: 1 reply every 45 seconds
    //                          per network. Retry after 37s, ..."}}
    //   这**不是**网络故障，用户重试几次也不会好（越重试等得越久）。
    //   历史版本没有这个分支，加上错误体被吞（见 onFinished），用户只能看到
    //   "网络错误"——完全无法自救。这里把真实原因和可执行动作一并说清。
    if (httpCode == 402 || raw.contains(QLatin1String("FREE_LIMIT"), Qt::CaseInsensitive)) {
        // 服务端会给出精确的剩余秒数，能取到就带上，取不到就说"约一分钟"
        int waitSec = 0;
        const int idx = raw.indexOf(QLatin1String("Retry after "), 0, Qt::CaseInsensitive);
        if (idx >= 0) {
            const QString after = raw.mid(idx + 12);
            const int sIdx = after.indexOf(QLatin1Char('s'));
            if (sIdx > 0) {
                bool ok = false;
                const int parsed = after.left(sIdx).trimmed().toInt(&ok);
                if (ok && parsed > 0)
                    waitSec = parsed;
            }
        }
        const QString waitText = waitSec > 0
                                     ? QStringLiteral("请等 %1 秒").arg(waitSec)
                                     : QStringLiteral("请约一分钟后");
        return QStringLiteral("内置免费通道有频率限制（每 45 秒 1 条消息），%1再发。"
                              "如需连续对话，请在设置里填入自己的 API Key 走自定义接口。")
            .arg(waitText);
    }
    if (httpCode == 401 || httpCode == 403)
        return QStringLiteral("密钥无效或已过期，请在设置里更新 API Key");
    if (httpCode == 404)
        return QStringLiteral("接口地址不正确（404），请检查 Base URL");
    if (httpCode == 429)
        return QStringLiteral("请求过于频繁或额度已用尽，请稍后再试");
    if (raw.contains(QLatin1String("AccountQuotaExceeded"), Qt::CaseInsensitive))
        return QStringLiteral("账户额度已用尽，请检查该 API Key 的可用额度");
    if (raw.contains(QLatin1String("timeout"), Qt::CaseInsensitive)
        || raw.contains(QLatin1String("timed out"), Qt::CaseInsensitive)) {
        return QStringLiteral("模型响应超时，请稍后重试");
    }
    if (httpCode >= 500)
        return QStringLiteral("模型服务暂时不可用（%1），请稍后重试").arg(httpCode);
    return QStringLiteral("连接模型服务失败：%1").arg(raw);
}

} // namespace DeskMate
