#include "MessageFacade.h"
#include "integration/ConversationFormat.h"
#include "integration/MarkdownRender.h"
#include "interfaces/TextBridge.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDate>
#include <algorithm>

namespace DeskMate {

MessageFacade::MessageFacade(QObject *parent)
    : QObject(parent)
{
    m_model = new ConversationMessageModel(this);
}

const QJsonArray &MessageFacade::history() const
{
    if (m_historyProvider)
        return m_historyProvider();
    return m_empty;
}

QString MessageFacade::normalizeFormat(const QString &role, const QString &format)
{
    const QString f = format.trimmed().toLower();
    if (f == QLatin1String("markdown") || f == QLatin1String("md"))
        return QStringLiteral("markdown");
    if (f == QLatin1String("plain") || f == QLatin1String("text"))
        return QStringLiteral("plain");
    if (!f.isEmpty()) {
        qWarning().noquote() << "[DeskMate][conversation] 未知消息格式，回退 plain：" << format;
        return QStringLiteral("plain");
    }
    return role == QLatin1String("assistant") ? QStringLiteral("markdown")
                                               : QStringLiteral("plain");
}

QVariantMap MessageFacade::makeRow(const QJsonObject &o, QDate *prevDate) const
{
    const QString role = o.value(QStringLiteral("role")).toString();
    QVariantMap item;
    item.insert(QStringLiteral("role"), role);
    // T-1022（D-132）：历史脏消息渲染时剥离 `<think>`/`</think>`——旧版把未开启 reasoning 解析
    // 的服务输出整段存进 content；这里只在**展示行**拆开（思考并入 reasoning、正文归一），
    // 不改会话文件、不迁移。写入侧已由 finalizeAssistantOutput 处理，新消息此处为空操作。
    QString contentType = o.value(QStringLiteral("content")).toString();
    QString rowReasoning = o.value(QStringLiteral("reasoning")).toString();
    if (role == QLatin1String("assistant")) {
        const ThinkFinal tf = finalizeAssistantOutput(contentType, rowReasoning);
        contentType = tf.content;
        rowReasoning = tf.reasoning;
    }
    item.insert(QStringLiteral("content"), contentType);
    item.insert(QStringLiteral("format"),
                normalizeFormat(role, o.value(QStringLiteral("format")).toString()));
    QStringList imgs;
    const QJsonArray arr = o.value(QStringLiteral("images")).toArray();
    for (const QJsonValue &iv : arr) {
        const QString p = iv.toString();
        if (!p.isEmpty())
            imgs.append(p);
    }
    item.insert(QStringLiteral("images"), imgs);
    item.insert(QStringLiteral("files"), o.value(QStringLiteral("files")).toArray().toVariantList());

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
    item.insert(QStringLiteral("dateText"), dateText);
    item.insert(QStringLiteral("reasoning"), rowReasoning);
    const QJsonArray rowTools = o.value(QStringLiteral("tools")).toArray();
    item.insert(QStringLiteral("tools"), rowTools.toVariantList());
    // T-1024（D-134）：步骤时间线——新消息读 steps 字段；旧消息（无 steps）由 reasoning+tools 兜底。
    // 只在展示行组装，不改历史文件（与 T-1022 脏消息剥离同口径）。
    item.insert(QStringLiteral("steps"),
                normalizeSteps(o.value(QStringLiteral("steps")).toArray(), rowReasoning, rowTools)
                    .toVariantList());
    return item;
}

QVariantList MessageFacade::buildMessageList(int from, int to) const
{
    QVariantList list;
    const int lo = qBound(0, from, history().size());
    const int hi = qBound(lo, to, history().size());
    list.reserve(hi - lo);
    QDate prevDate;
    for (int i = lo; i < hi; ++i)
        list.append(makeRow(history().at(i).toObject(), &prevDate));
    return list;
}

void MessageFacade::rebuildAllRows()
{
    m_allRows = QVariantList();
    m_allRows.reserve(history().size());
    QDate prevDate;
    for (int i = 0; i < history().size(); ++i)
        m_allRows.append(makeRow(history().at(i).toObject(), &prevDate));
}

void MessageFacade::resetModelToWindow()
{
    if (!m_model)
        return;
    const int start = qBound(0, history().size() - m_loadedCount, history().size());
    m_model->resetRows(m_allRows.mid(start));
}

void MessageFacade::appendRow(const QJsonObject &o)
{
    QDate prevDate;
    for (int i = history().size() - 2; i >= 0; --i) {
        const QString iso = history().at(i).toObject().value(QStringLiteral("time")).toString();
        const QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
        if (dt.isValid()) {
            prevDate = dt.toLocalTime().date();
            break;
        }
    }
    const QVariantMap row = makeRow(o, &prevDate);
    m_allRows.append(row);
    // 门面已先对 history 做 FIFO 截断；行缓存与 history 对齐，多出的头部即被丢条数。
    int dropped = 0;
    while (m_allRows.size() > history().size() && !m_allRows.isEmpty()) {
        m_allRows.removeFirst();
        ++dropped;
    }
    if (m_model) {
        if (dropped == 0 && m_model->count() < m_loadedCount) {
            m_model->appendRow(row);
        } else {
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

void MessageFacade::clearAll()
{
    m_allRows.clear();
    m_loadedCount = kInitialWindow;
    if (m_model)
        m_model->clearAll();
    m_htmlCache.clear();
}

int MessageFacade::loadOlder(int count)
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
    m_model->prependRows(rows);
    m_loadedCount = m_model->count();
    emit visibleMessagesChanged();
    emit pageChanged();
    return n;
}

int MessageFacade::revealMessage(int index)
{
    if (index < 0 || index >= history().size() || !m_model)
        return -1;
    const int start = history().size() - m_loadedCount;
    if (index < start) {
        m_loadedCount = history().size() - index;
        m_model->resetRows(m_allRows.mid(index));
        emit visibleMessagesChanged();
        emit pageChanged();
    }
    const int row = index - loadedStart();
    return (row >= 0 && row < m_model->count()) ? row : -1;
}

QVariantList MessageFacade::messages() const
{
    return m_allRows;
}

QVariantList MessageFacade::visibleMessages() const
{
    return m_allRows.mid(qBound(0, loadedStart(), m_allRows.size()));
}

int MessageFacade::loadedStart() const
{
    return history().size() - (m_model ? m_model->count() : 0);
}

int MessageFacade::loadedCount() const
{
    return m_model ? m_model->count() : 0;
}

int MessageFacade::totalCount() const
{
    return history().size();
}

bool MessageFacade::hasMoreOlder() const
{
    return loadedStart() > 0;
}

QVariantMap MessageFacade::searchMessages(const QString &keyword, const QString &fromDate,
                                          const QString &toDate) const
{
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
    for (int i = 0; i < history().size(); ++i) {
        const QJsonObject o = history().at(i).toObject();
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

static MarkdownTheme themeFromMap(const QVariantMap &map)
{
    MarkdownTheme t;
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

QString MessageFacade::renderMessageHtml(const QString &content, const QString &format,
                                         const QVariantMap &theme) const
{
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
    else
        html = renderPlainTextHtml(content, t);
    if (m_htmlCache.size() > 600)
        m_htmlCache.clear();
    m_htmlCache.insert(cacheKey, html);
    return html;
}

QString MessageFacade::renderStreamingHtml(const QString &text, const QVariantMap &theme) const
{
    return markdownToHtml(text, themeFromMap(theme));
}

QString MessageFacade::renderMessageBody(const QString &raw) const
{
    return renderPlainTextHtml(raw, MarkdownTheme());
}

void MessageFacade::clearHtmlCache()
{
    m_htmlCache.clear();
}

} // namespace DeskMate