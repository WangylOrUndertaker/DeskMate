#include "integration/FeishuDocSearch.h"
#include "integration/FeishuErrorText.h"
#include "interfaces/TextCatalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStringList>

namespace DeskMate {

namespace {

// 关键词里需要去掉的触发词：按长度从长到短（"云文档"先于"文档"，"搜一下"先于"搜"）
const QStringList &triggerWords()
{
    static const QStringList k = {
        QStringLiteral("帮我搜一下"), QStringLiteral("帮我找一下"), QStringLiteral("帮我查一下"),
        QStringLiteral("帮我搜索"), QStringLiteral("帮忙搜"), QStringLiteral("帮我搜"),
        QStringLiteral("搜一下"), QStringLiteral("找一下"), QStringLiteral("查一下"),
        QStringLiteral("搜索一下"), QStringLiteral("搜索"), QStringLiteral("查找"),
        QStringLiteral("云文档"), QStringLiteral("知识库"), QStringLiteral("飞书文档"),
        QStringLiteral("飞书云文档"), QStringLiteral("飞书知识库"), QStringLiteral("飞书"),
        QStringLiteral("文档"), QStringLiteral("搜一搜"), QStringLiteral("搜搜"),
        QStringLiteral("帮我"), QStringLiteral("请问"), QStringLiteral("一下"),
        QStringLiteral("里面"), QStringLiteral("里有没有"), QStringLiteral("有没有"),
        QStringLiteral("相关的"), QStringLiteral("关于"), QStringLiteral("有关"),
        QStringLiteral("找找"), QStringLiteral("找"), QStringLiteral("查"), QStringLiteral("搜"),
        QStringLiteral("看看"), QStringLiteral("看"), QStringLiteral("的文档"),
        QStringLiteral("的资料"), QStringLiteral("资料"), QStringLiteral("feishu"),
        QStringLiteral("doc"), QStringLiteral("wiki"),
    };
    return k;
}

QString jsonStr(const QJsonObject &o, const char *k)
{
    return o.value(QLatin1String(k)).toString();
}

} // namespace

QString cleanFeishuHighlight(const QString &raw)
{
    QString s = raw;
    // 飞书搜索高亮标签：<h>命中</h>、<hb>命中</hb>（成对出现，可能嵌套）
    static const QRegularExpression tagRe(QStringLiteral("</?h[b]?>"), QRegularExpression::CaseInsensitiveOption);
    s.remove(tagRe);
    // HTML 实体（飞书摘要是 HTML 片段）
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    // 数字实体
    static const QRegularExpression numEnt(QStringLiteral("&#(x[0-9a-fA-F]+|[0-9]+);"));
    QString out;
    int last = 0;
    auto it = numEnt.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next();
        out += s.mid(last, m.capturedStart() - last);
        const QString code = m.captured(1);
        bool ok = false;
        const uint cp = code.startsWith(QLatin1Char('x'), Qt::CaseInsensitive)
            ? code.mid(1).toUInt(&ok, 16)
            : code.toUInt(&ok, 10);
        if (ok && cp > 0 && cp <= 0x10FFFF)
            out += QString::fromUcs4(&cp, 1);
        else
            out += m.captured(0);
        last = m.capturedEnd();
    }
    out += s.mid(last);
    s = out;
    // 其它 HTML 标签（摘要里可能带 <b>/<p>/<br> 等）：
    // 段落/换行类标签换成空格，避免「第一段第二段」粘在一起；其余标签直接去掉。
    static const QRegularExpression blockTag(
        QStringLiteral("</?(?:p|div|br|li|tr|td|th|h[1-6])\\b[^>]{0,60}>"),
        QRegularExpression::CaseInsensitiveOption);
    s.replace(blockTag, QStringLiteral(" "));
    static const QRegularExpression anyTag(QStringLiteral("<[^>]{1,40}>"));
    s.remove(anyTag);
    // 空白压缩
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    s.replace(ws, QStringLiteral(" "));
    return s.trimmed();
}

QString extractFeishuDocSearchQuery(const QString &text)
{
    QString s = text.trimmed();
    if (s.isEmpty())
        return QString();
    // 去掉包裹的引号/书名号：「关键词」 “关键词” "关键词" 《关键词》 ‘关键词’
    static const QRegularExpression quotes(
        QStringLiteral("[\"“”‘’'「」《》『』]"));
    s.remove(quotes);
    // 去掉开头/结尾的标点
    static const QRegularExpression edgePunct(
        QStringLiteral("^[\\s，。,.!！?？:：;；、~～]+|[\\s，。,.!！?？:：;；、~～]+$"));
    s.remove(edgePunct);
    // 触发词按长度降序去掉（反复一轮，直到稳定）
    const QStringList &tw = triggerWords();
    for (int pass = 0; pass < 3; ++pass) {
        const QString before = s;
        for (const QString &w : tw) {
            if (w.isEmpty())
                continue;
            // 只去作为独立片段出现的触发词：直接替换（关键词里很少包含这些）
            s.replace(w, QStringLiteral(" "));
        }
        static const QRegularExpression ws(QStringLiteral("\\s+"));
        s.replace(ws, QStringLiteral(" "));
        s = s.trimmed();
        if (s == before)
            break;
    }
    // 去掉残余的"在/中/里/的"连接词（作为独立字符，可能被前一步替换出多处空格）
    static const QRegularExpression particles(QStringLiteral("(^|\\s)([在中的里])(?=\\s)"));
    for (int pass = 0; pass < 3; ++pass) {
        const QString before = s;
        s.replace(particles, QStringLiteral(" "));
        s = s.simplified();
        if (s == before)
            break;
    }
    // 中文没有空格：「飞书知识库里的报销制度」去触发词后剩下「里的报销制度」。
    // 只剥明确的残留：开头「里的/中的」、首尾单字「的」（长度≥3 才剥，保住「目的」这类词）。
    // 注意：中文字面量必须用 QStringLiteral（QLatin1Char/QLatin1String 只认 Latin-1）。
    const QString kDe = QStringLiteral("的");
    for (;;) {
        s = s.trimmed();
        if (s.startsWith(QStringLiteral("里的")) || s.startsWith(QStringLiteral("中的"))) {
            s.remove(0, 2);
            continue;
        }
        if (s.size() >= 3 && (s.startsWith(kDe) || s.endsWith(kDe))) {
            if (s.startsWith(kDe))
                s.remove(0, 1);
            else
                s.chop(1);
            continue;
        }
        break;
    }
    s = s.trimmed();
    if (s.size() > 50)
        s = s.left(50);
    return s;
}

QByteArray buildFeishuDocSearchBody(const QString &query, int pageSize)
{
    const QString q = query.trimmed();
    if (q.isEmpty())
        return QByteArray();
    QJsonObject docFilter;
    docFilter.insert(QStringLiteral("only_title"), false);   // false = 全文检索（含正文）
    QJsonObject wikiFilter;
    wikiFilter.insert(QStringLiteral("only_title"), false);
    QJsonObject body;
    body.insert(QStringLiteral("query"), q);
    body.insert(QStringLiteral("doc_filter"), docFilter);
    body.insert(QStringLiteral("wiki_filter"), wikiFilter);
    body.insert(QStringLiteral("page_size"), pageSize > 0 ? qMin(pageSize, 20) : 15);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

bool formatFeishuDocSearchResult(const QByteArray &body,
                                 const QString &query,
                                 QString *textOut,
                                 QString *errorOut)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    if (o.isEmpty() && !body.trimmed().startsWith('{')) {
        if (errorOut)
            *errorOut = Text::FeishuErr::kUnrecognized;
        return false;
    }
    if (o.value(QStringLiteral("code")).toInt() != 0) {
        if (errorOut)
            *errorOut = feishuDescribeApiError(body, QString());
        return false;
    }
    const QJsonObject data = o.value(QStringLiteral("data")).toObject();
    const int total = data.value(QStringLiteral("total")).toInt(0);
    const QJsonArray units = data.value(QStringLiteral("res_units")).toArray();
    if (units.isEmpty()) {
        if (textOut)
            *textOut = Text::Conv::kFeishuDocSearchEmpty.arg(query);
        return true;
    }
    QString out = Text::Conv::kFeishuDocSearchHead.arg(query).arg(total);
    int idx = 0;
    for (const QJsonValue &v : units) {
        const QJsonObject u = v.toObject();
        const QJsonObject meta = u.value(QStringLiteral("result_meta")).toObject();
        const QString title = cleanFeishuHighlight(u.value(QStringLiteral("title_highlighted")).toString());
        const QString summary = cleanFeishuHighlight(u.value(QStringLiteral("summary_highlighted")).toString());
        const QString entity = u.value(QStringLiteral("entity_type")).toString();
        const QString docType = meta.value(QStringLiteral("doc_types")).toString();
        const QString url = meta.value(QStringLiteral("url")).toString();
        QString type = docType.isEmpty() ? entity : docType;
        if (entity == QLatin1String("WIKI") && !docType.isEmpty())
            type = QStringLiteral("知识库·") + docType;
        out += Text::Conv::kFeishuDocSearchItem
                   .arg(++idx)
                   .arg(title.isEmpty() ? QStringLiteral("(无标题)") : title)
                   .arg(type.isEmpty() ? QStringLiteral("文档") : type)
                   .arg(url.isEmpty() ? QStringLiteral("(无链接)") : url)
                   .arg(summary.isEmpty() ? QStringLiteral("(无摘要)") : summary);
        out += QLatin1Char('\n');
    }
    if (out.endsWith(QLatin1Char('\n')))
        out.chop(1);
    if (total > units.size())
        out += Text::Conv::kFeishuDocSearchMore.arg(total);
    if (textOut)
        *textOut = out;
    return true;
}

} // namespace DeskMate
