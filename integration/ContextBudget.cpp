// T-1038（D-143）：上下文预算治理纯函数层（消息条数/总字符预算 + 较早消息规则摘要）。
#include "integration/ContextBudget.h"
#include "interfaces/TextCatalog.h"

#include <QRegularExpression>
#include <QStringList>

namespace DeskMate {

namespace {

// 单行化：换行/制表/连续空白压成一个空格并去首尾——摘要每条只占一行，避免把历史里的
// 多行代码块/表格带进系统消息、也避免摘要行被误读成新的指令段。
QString oneLine(const QString &raw)
{
    QString s = raw;
    s.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return s.trimmed();
}

// 单行按字符上限裁剪并附省略号（s 已保证单行）。
QString clipLine(const QString &s, int maxChars)
{
    if (maxChars <= 0)
        return QString();
    if (s.size() <= maxChars)
        return s;
    if (maxChars == 1)
        return QStringLiteral("…");
    return s.left(maxChars - 1) + QStringLiteral("…");
}

// 摘要行：只认 user / assistant（buildContext 只产出这两种）。空内容返回空（调用方跳过）。
// 行总长（含「用户: 」前缀）不超过 maxLineChars。
QString summaryLine(const ChatMessage &m, int maxLineChars)
{
    const QString body = oneLine(m.content);
    if (body.isEmpty())
        return QString();
    const QString prefix = (m.role == QLatin1String("user"))
        ? Text::Conv::kCtxSummaryUser.arg(QString())
        : (m.role == QLatin1String("assistant"))
            ? Text::Conv::kCtxSummaryAssistant.arg(QString())
            : QString();
    if (prefix.isEmpty())
        return QString();
    const int room = maxLineChars - prefix.size();
    if (room <= 0) {
        // 行宽上限还不够放前缀：整行按行宽裁（保证不越界）
        return clipLine(prefix + body, maxLineChars);
    }
    return prefix + clipLine(body, room);
}

} // namespace

ContextBudgetResult applyContextBudget(const QList<ChatMessage> &input, const ContextBudget &budget)
{
    ContextBudgetResult r;
    const int maxMsgs = qMax(1, budget.maxMessages);
    const int maxSingle = qMax(1, budget.maxSingleChars);

    // ① 拆 system 与历史（system 一律并成一条置顶；其余按历史处理）
    QStringList sysParts;
    QList<ChatMessage> history;
    for (const ChatMessage &m : input) {
        if (m.role == QLatin1String("system")) {
            if (!m.content.trimmed().isEmpty())
                sysParts.append(m.content);
        } else {
            history.append(m);
        }
    }

    // ② 无治理（条数 ≤ 上限 且 总字符 ≤ 预算）：原样返回，不截断、不摘要、计数为 0
    int totalChars = 0;
    for (const ChatMessage &m : history)
        totalChars += m.content.size();
    const bool noop = history.size() <= maxMsgs && totalChars <= budget.maxTotalChars;

    const bool hasLast = !history.isEmpty();
    ChatMessage lastKept;
    if (hasLast)
        lastKept = history.last();

    QList<ChatMessage> earlierKept;   // 保留的较早历史（时间正序）
    int droppedCount = 0;             // 整条丢弃条数（= 摘要说明里的「较早 N 条」）
    int clippedCount = 0;             // 被截头并附说明的较早消息条数

    if (noop) {
        if (hasLast)
            earlierKept = history.mid(0, history.size() - 1);
    } else if (hasLast) {
        // ③ 从倒数第二条起由近到远累计：最后一条已占 1 条槽位，较早消息最多 maxMsgs-1 条
        int charsUsed = 0;
        int slotLeft = maxMsgs - 1;
        int breakIdx = 0;   // 0..breakIdx-1 为整条丢弃；循环里随保留逐步前移
        int i = history.size() - 2;
        for (; i >= 0; --i) {
            if (slotLeft <= 0) {
                breakIdx = i + 1;
                break;
            }
            const ChatMessage &m = history.at(i);
            const int len = m.content.size();
            // 单条超单条上限：截头并附截断说明（说明文案附在正文后，不额外吃总字符预算）
            QString body = m.content;
            const bool clipped = len > maxSingle;
            if (clipped) {
                body = body.left(maxSingle);
                body += Text::Conv::kCtxSingleClipped.arg(len).arg(maxSingle);
            }
            const int cost = qMin(len, maxSingle);
            if (charsUsed + cost > budget.maxTotalChars) {
                breakIdx = i + 1;   // 剩余预算放不下：当前条及其更早整条丢弃
                break;
            }
            ChatMessage km = m;
            km.content = body;
            earlierKept.prepend(km);
            charsUsed += cost;
            if (clipped)
                ++clippedCount;
            --slotLeft;
        }
        if (i < 0)
            breakIdx = 0;   // 走完整轮：全部较早消息都放得下，无整条丢弃
        droppedCount = breakIdx;
    }

    // ④ 摘要：被整条丢弃的消息从最近者往回取（行序按时间正序），空内容跳过
    QString summaryBlock;
    if (droppedCount > 0) {
        const QString head = Text::Conv::kCtxSummaryHead.arg(droppedCount);
        const int blockBudget = qMax(0, budget.maxSummaryChars);
        const int lineMax = qMax(1, budget.maxSummaryLineChars);
        QStringList picked;   // 取时按新→旧 prepend，最终即时间正序
        int used = head.size();
        for (int j = droppedCount - 1; j >= 0; --j) {
            const QString line = summaryLine(history.at(j), lineMax);
            if (line.isEmpty())
                continue;
            const int add = line.size() + 1;   // +1 换行
            if (used + add > blockBudget)
                break;
            picked.prepend(line);
            used += add;
        }
        QStringList all;
        all.append(head);
        all.append(picked);
        summaryBlock = all.join(QLatin1Char('\n'));
    }

    // ⑤ 摘要并入首条 system 末尾；出站仍恰好一条 system 且置顶
    QString sysContent = sysParts.join(QLatin1Char('\n'));
    if (!summaryBlock.isEmpty()) {
        if (sysContent.isEmpty())
            sysContent = summaryBlock;
        else
            sysContent += QLatin1Char('\n') + summaryBlock;
    }
    if (!sysContent.isEmpty()) {
        ChatMessage sys;
        sys.role = QStringLiteral("system");
        sys.content = sysContent;
        r.messages.append(sys);
    }
    r.messages.append(earlierKept);
    if (hasLast)
        r.messages.append(lastKept);

    r.keptCount = earlierKept.size() + (hasLast ? 1 : 0);
    r.droppedCount = droppedCount;
    r.clippedCount = clippedCount;
    return r;
}

} // namespace DeskMate
