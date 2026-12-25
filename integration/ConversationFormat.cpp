// T-1012：对话扩展拆出的纯函数层（消息格式 + 附件分类），可无头单测。
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

namespace DeskMate {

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
QString attachmentContextFor(const QJsonArray &files, int maxTextBytes)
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
            QByteArray raw = f.read(maxTextBytes);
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

// T-1021（D-131）：出站消息归一化——全部 system 合并为一条置顶。
// 服务端实测（vLLM/Qwen3）：system 在 user 之后 → 400；两条 system 开头也 → 400；
// 仅「恰好一条、位于最前」被接受。合并顺序按出现顺序，空内容跳过。
QList<ChatMessage> normalizeOutgoingMessages(const QList<ChatMessage> &messages)
{
    QStringList sysParts;
    QList<ChatMessage> rest;
    for (const ChatMessage &m : messages) {
        if (m.role == QLatin1String("system")) {
            if (!m.content.trimmed().isEmpty())
                sysParts.append(m.content);
        } else {
            rest.append(m);
        }
    }
    if (sysParts.isEmpty())
        return rest;   // 无 system：不造空消息，原样返回（顺序/条数不变）
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = sysParts.join(QLatin1Char('\n'));
    QList<ChatMessage> out;
    out.reserve(rest.size() + 1);
    out.append(sys);
    out.append(rest);
    return out;
}

// T-1021（D-131）：system 上下文并入上下文——有 system 并进首条，没有则最前插一条。
QList<ChatMessage> appendSystemContext(const QList<ChatMessage> &messages, const QString &text)
{
    QList<ChatMessage> out = messages;
    if (text.trimmed().isEmpty())
        return out;
    for (ChatMessage &m : out) {
        if (m.role == QLatin1String("system")) {
            m.content += QLatin1Char('\n') + text;
            return out;
        }
    }
    ChatMessage sys;
    sys.role = QStringLiteral("system");
    sys.content = text;
    out.prepend(sys);
    return out;
}

// T-1022（D-132）：思考标签切分——`<think>…</think>` → {thinking, answer}。
// 四种形态见头文件注释（闭合 / 只有闭合 / 只有开始=流式中间态 / 无标签原样）。
ThinkSplit splitThinkOut(const QString &raw)
{
    ThinkSplit r;
    const QLatin1String openTag("<think>");
    const QLatin1String closeTag("</think>");
    const int o = raw.indexOf(openTag);
    const int c = raw.indexOf(closeTag);
    if (o >= 0 && c > o) {
        r.thinking = raw.mid(o + openTag.size(), c - o - openTag.size());
        const QString before = raw.left(o);
        const QString after = raw.mid(c + closeTag.size());
        const QString merged = before + after;
        r.answer = merged.trimmed();
        r.hasThink = true;
        return r;
    }
    if (c >= 0) {
        // 只有闭合标签（服务端把开标签吃掉了）：闭合前全是思考
        r.thinking = raw.left(c);
        r.answer = raw.mid(c + closeTag.size()).trimmed();
        r.hasThink = true;
        return r;
    }
    if (o >= 0) {
        // 只有开始标签（流式未闭合）：后面都是思考，还没有正文
        r.thinking = raw.mid(o + openTag.size());
        r.answer = QString();
        r.hasThink = true;
        return r;
    }
    r.answer = raw;
    return r;
}

// T-1022（D-132）：落盘最终形态（规则见头文件）。
ThinkFinal finalizeAssistantOutput(const QString &raw, const QString &existingReasoning)
{
    ThinkFinal f;
    const ThinkSplit ts = splitThinkOut(raw);
    f.reasoning = existingReasoning;
    if (!ts.hasThink) {
        f.content = raw;
        return f;
    }
    const QString th = ts.thinking.trimmed();
    if (ts.answer.isEmpty()) {
        f.content = th;
        return f;
    }
    f.content = ts.answer;
    if (!th.isEmpty())
        f.reasoning = f.reasoning.isEmpty() ? th : f.reasoning + QLatin1Char('\n') + th;
    return f;
}

// T-1024（D-134）：步骤时间线整理/旧消息兜底（规则见头文件）。
QJsonArray normalizeSteps(const QJsonArray &rawSteps, const QString &reasoning,
                          const QJsonArray &tools)
{
    QJsonArray out;
    if (!rawSteps.isEmpty()) {
        for (const QJsonValue &v : rawSteps) {
            const QJsonObject s = v.toObject();
            const QString kind = s.value(QStringLiteral("kind")).toString();
            if (kind == QLatin1String("think")) {
                QJsonObject o;
                o.insert(QStringLiteral("kind"), QStringLiteral("think"));
                o.insert(QStringLiteral("text"), s.value(QStringLiteral("text")).toString());
                o.insert(QStringLiteral("ms"), qMax(0, s.value(QStringLiteral("ms")).toInt()));
                out.append(o);
            } else if (kind == QLatin1String("tool")) {
                QJsonObject o;
                o.insert(QStringLiteral("kind"), QStringLiteral("tool"));
                o.insert(QStringLiteral("name"), s.value(QStringLiteral("name")).toString());
                o.insert(QStringLiteral("args"), s.value(QStringLiteral("args")).toString());
                o.insert(QStringLiteral("result"), s.value(QStringLiteral("result")).toString());
                o.insert(QStringLiteral("ok"), s.contains(QStringLiteral("ok"))
                                                ? s.value(QStringLiteral("ok")).toBool() : true);
                o.insert(QStringLiteral("ms"), qMax(0, s.value(QStringLiteral("ms")).toInt()));
                out.append(o);
            }
        }
        return out;
    }
    if (!reasoning.trimmed().isEmpty()) {
        QJsonObject o;
        o.insert(QStringLiteral("kind"), QStringLiteral("think"));
        o.insert(QStringLiteral("text"), reasoning);
        o.insert(QStringLiteral("ms"), 0);
        out.append(o);
    }
    for (const QJsonValue &v : tools) {
        const QJsonObject t = v.toObject();
        QJsonObject o;
        o.insert(QStringLiteral("kind"), QStringLiteral("tool"));
        o.insert(QStringLiteral("name"), t.value(QStringLiteral("name")).toString());
        o.insert(QStringLiteral("args"), t.value(QStringLiteral("args")).toString());
        o.insert(QStringLiteral("result"), t.value(QStringLiteral("result")).toString());
        o.insert(QStringLiteral("ok"), t.contains(QStringLiteral("ok"))
                                        ? t.value(QStringLiteral("ok")).toBool() : true);
        o.insert(QStringLiteral("ms"), 0);
        out.append(o);
    }
    return out;
}

// ---- T-1033（D-138）：对话防死循环护栏纯函数（规则见头文件）----
namespace {
int substantiveCharCount(const QString &s)
{
    int n = 0;
    for (const QChar &c : s) {
        if (c.isLetterOrNumber())
            ++n;
    }
    return n;
}

QString repeatSample(const QString &block)
{
    if (block.size() <= 120)
        return block;
    return block.left(120) + QStringLiteral("…");
}
} // namespace

RepeatTail detectRepeatTail(const QString &text, int minBlock, int maxBlock)
{
    RepeatTail r;
    const int n = text.size();
    if (n < 60)
        return r;
    const int smallMax = qMin(minBlock - 1, n / 2);
    const int largeMax = qMin(maxBlock, n / 3);
    const int maxP = qMax(smallMax, largeMax);
    for (int p = 1; p <= maxP; ++p) {
        if (n - 1 - p < 0 || text.at(n - 1 - p) != text.at(n - 1))
            continue;
        int count = 1;
        while (n - (count + 1) * p >= 0) {
            const int base = n - (count + 1) * p;
            const int last = n - p;
            bool equal = true;
            for (int i = 0; i < p; ++i) {
                if (text.at(base + i) != text.at(last + i)) {
                    equal = false;
                    break;
                }
            }
            if (!equal)
                break;
            ++count;
        }
        if (count < 2)
            continue;
        const QString block = text.mid(n - p, p);
        const int span = count * p;
        if (p < minBlock) {
            // ① 小周期：跨度够大，且块里得有实义字符（防空白/标点周期误报）
            if (span < qMax(200, p * 10))
                continue;
            const int sub = substantiveCharCount(block);
            if (p <= 4 && sub < 1)
                continue;
            if (p > 4 && sub < 2)
                continue;
            r.repeated = true;
            r.blockLen = p;
            r.repeatCount = count;
            r.sample = repeatSample(block);
            return r;
        }
        // ② 大周期：至少 3 个相同块、跨度≥120、块内含≥4 个实义字符（防分隔线误报）
        if (count < 3 || span < 120 || substantiveCharCount(block) < 4)
            continue;
        r.repeated = true;
        r.blockLen = p;
        r.repeatCount = count;
        r.sample = repeatSample(block);
        return r;
    }
    // ③ 行级块：连续多行组成的块重复≥3 次（覆盖块长 >maxBlock 的多行复读）
    const QStringList lines = text.split(QLatin1Char('\n'));
    int end = lines.size();
    while (end > 0 && lines.at(end - 1).trimmed().isEmpty())
        --end;
    for (int L = 1; L <= 10 && L * 3 <= end; ++L) {
        QStringList blockLines;
        int blockLen = 0;
        for (int i = end - L; i < end; ++i) {
            blockLines << lines.at(i);
            blockLen += lines.at(i).size() + 1;
        }
        if (blockLen < 60)
            continue;
        const QString block = blockLines.join(QLatin1Char('\n'));
        if (substantiveCharCount(block) < 8)
            continue;
        int count = 1;
        int pos = end - L - 1;
        while (pos - L + 1 >= 0) {
            bool equal = true;
            for (int k = 0; k < L; ++k) {
                if (lines.at(pos - L + 1 + k) != lines.at(end - L + k)) {
                    equal = false;
                    break;
                }
            }
            if (!equal)
                break;
            ++count;
            pos -= L;
        }
        if (count < 3 || count * blockLen < 120)
            continue;
        r.repeated = true;
        r.blockLen = blockLen;
        r.repeatCount = count;
        r.sample = repeatSample(block);
        return r;
    }
    return r;
}

bool looksLikePseudoToolCall(const QString &text, const QStringList &toolNames)
{
    if (text.contains(QLatin1String("<tool_call>")) || text.contains(QLatin1String("</tool_call>")))
        return true;
    if (text.contains(QStringLiteral("\"tool_calls\"")))
        return true;
    // ④ JSON 形态：{"name":"<已知工具名>", "arguments": ...}
    if (text.contains(QLatin1Char('{')) && text.contains(QStringLiteral("\"name\""))) {
        static const QRegularExpression nameRe(
            QStringLiteral("\"name\"\\s*:\\s*\"([A-Za-z_]\\w*)\""));
        const bool hasArgsKey = text.contains(QStringLiteral("\"arguments\""))
            || text.contains(QStringLiteral("\"parameters\""));
        if (hasArgsKey) {
            auto it = nameRe.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                if (toolNames.contains(m.captured(1)))
                    return true;
            }
        }
    }
    if (toolNames.isEmpty())
        return false;
    QString escaped;
    for (const QString &name : toolNames) {
        if (name.isEmpty())
            continue;
        if (!escaped.isEmpty())
            escaped += QLatin1Char('|');
        escaped += QRegularExpression::escape(name);
    }
    if (escaped.isEmpty())
        return false;
    // ② 括号标记 + 已知工具名：（执行）list_dir / （下一步）read_file
    static const QString markerFmt = QStringLiteral(
        "[（(]\\s*(?:执行|等待|调用|下一步)\\s*[）)]\\s*(?:%1)(?![A-Za-z0-9_])");
    const QRegularExpression markerRe(markerFmt.arg(escaped));
    if (markerRe.match(text).hasMatch())
        return true;
    // ③ 已知工具名 + 括号参数：list_dir (path: "...")
    static const QString argsFmt = QStringLiteral(
        "(?:%1)\\s*[（(]\\s*[A-Za-z_]\\w*\\s*[:：]");
    const QRegularExpression argsRe(argsFmt.arg(escaped));
    if (argsRe.match(text).hasMatch())
        return true;
    return false;
}

namespace {
QJsonValue canonicalJsonValue(const QJsonValue &v)
{
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        QStringList keys = o.keys();
        keys.sort();
        QJsonObject out;
        for (const QString &k : keys)
            out.insert(k, canonicalJsonValue(o.value(k)));
        return out;
    }
    if (v.isArray()) {
        QJsonArray out;
        for (const QJsonValue &x : v.toArray())
            out.append(canonicalJsonValue(x));
        return out;
    }
    return v;
}
} // namespace

QString canonicalJsonArgs(const QString &rawArgs)
{
    const QString t = rawArgs.trimmed();
    if (t.isEmpty())
        return QStringLiteral("{}");
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(t.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || (!doc.isObject() && !doc.isArray()))
        return t;
    QJsonDocument out;
    if (doc.isObject())
        out = QJsonDocument(canonicalJsonValue(doc.object()).toObject());
    else
        out = QJsonDocument(canonicalJsonValue(doc.array()).toArray());
    return QString::fromUtf8(out.toJson(QJsonDocument::Compact));
}

QString toolCallSignature(const QString &name, const QString &rawArgs)
{
    return name + QLatin1Char('\n') + canonicalJsonArgs(rawArgs);
}

} // namespace DeskMate
