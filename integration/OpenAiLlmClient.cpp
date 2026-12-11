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

namespace SpiritPet {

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
        const QString delta = doc.object()
                                  .value(QStringLiteral("choices")).toArray()
                                  .at(0).toObject()
                                  .value(QStringLiteral("delta")).toObject()
                                  .value(QStringLiteral("content")).toString();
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

    // 先把 socket 里可能残留的最后一行（无换行结尾）也解析掉
    onReadyRead();

    const QNetworkReply::NetworkError err = m_reply->error();
    const int httpCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString raw = QString::fromUtf8(m_reply->readAll());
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
    emit finished(id, m_fullText);
}

QString OpenAiLlmClient::friendlyError(const QString &raw, int httpCode) const
{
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

} // namespace SpiritPet
