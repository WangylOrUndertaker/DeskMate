#include "core/IntentResolver.h"

#include <QRegularExpression>
#include <QSet>
#include <QFile>
#include <QJsonDocument>
#include <QtMath>
#include <algorithm>

namespace DeskMate {

IntentResolver::IntentResolver(CapabilityBus *bus)
    : m_bus(bus)
{
}

// ---- 规范化：全角→半角、空白折叠、英文小写、去首尾标点 ----
QString IntentResolver::normalize(const QString &text)
{
    QString s;
    s.reserve(text.size());
    for (const QChar &c : text) {
        ushort u = c.unicode();
        // 全角 ASCII（FF01-FF5E）→ 半角（0021-007E）
        if (u >= 0xFF01 && u <= 0xFF5E)
            s.append(QChar(u - 0xFEE0));
        else if (u == 0x3000)          // 全角空格
            s.append(QLatin1Char(' '));
        else
            s.append(c);
    }
    // 空白折叠
    s = s.simplified();
    // 英文小写（中文不受影响）
    s = s.toLower();
    return s.trimmed();
}

// ---- 否定/询问检测（规则否决权，治 P2 误匹配）----
bool IntentResolver::isNegationOrQuery(const QString &text, QString *reason)
{
    const QString t = normalize(text);
    // 否定：明确不想做某事
    static const QStringList neg = {
        QStringLiteral("不要"), QStringLiteral("不想"), QStringLiteral("不用"),
        QStringLiteral("别"), QStringLiteral("不必"), QStringLiteral("无需"),
        QStringLiteral("不是要"), QStringLiteral("并非"),
    };
    for (const QString &w : neg) {
        if (t.contains(w)) {
            if (reason) *reason = QStringLiteral("否定句（%1）").arg(w);
            return true;
        }
    }
    // 询问：问"是什么/什么意思/怎么用"——是想了解，不是要执行
    static const QStringList query = {
        QStringLiteral("是什么"), QStringLiteral("什么意思"), QStringLiteral("怎么用"),
        QStringLiteral("怎么读"), QStringLiteral("是什么东西"), QStringLiteral("干什么的"),
        QStringLiteral("做什么的"), QStringLiteral("有什么用"),
    };
    for (const QString &w : query) {
        if (t.contains(w)) {
            if (reason) *reason = QStringLiteral("询问句（%1）").arg(w);
            return true;
        }
    }
    return false;
}

// ---- 字符 bigram Jaccard 相似度（离线轻量语义，零依赖）----
double IntentResolver::bigramSimilarity(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty())
        return 0.0;
    auto bigrams = [](const QString &s) {
        QSet<QString> set;
        if (s.size() == 1) { set.insert(s); return set; }
        for (int i = 0; i + 1 < s.size(); ++i)
            set.insert(s.mid(i, 2));
        return set;
    };
    const QSet<QString> sa = bigrams(a);
    const QSet<QString> sb = bigrams(b);
    QSet<QString> inter = sa;
    inter.intersect(sb);
    QSet<QString> uni = sa;
    uni.unite(sb);
    if (uni.isEmpty())
        return 0.0;
    return double(inter.size()) / double(uni.size());
}

// ---- 编辑距离（Levenshtein，模糊命令用）----
int IntentResolver::editDistance(const QString &a, const QString &b)
{
    const int n = a.size(), m = b.size();
    if (n == 0) return m;
    if (m == 0) return n;
    QVector<int> prev(m + 1), cur(m + 1);
    for (int j = 0; j <= m; ++j) prev[j] = j;
    for (int i = 1; i <= n; ++i) {
        cur[0] = i;
        for (int j = 1; j <= m; ++j) {
            const int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            cur[j] = std::min({ prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost });
        }
        std::swap(prev, cur);
    }
    return prev[m];
}

// ---- 候选排序：对每个 localCallable 工具算最高置信 ----
QList<IntentResolver::Candidate> IntentResolver::rankCandidates(const QString &normText, bool isSlash)
{
    QList<Candidate> out;
    if (!m_bus)
        return out;

    // Ph4：学习表命中（用户确认过的表述）→ 最高优先级，直接高置信。
    // 权重>0 才生效；被纠正（weight≤0）的映射不命中。
    const auto lit = m_learned.constFind(normText);
    if (lit != m_learned.constEnd() && lit->weight > 0) {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(lit->tool);
        if (spec && spec->localCallable) {
            Candidate c;
            c.toolName = lit->tool;
            c.confidence = qMin(1.0, 0.95 + 0.05 * lit->weight);
            c.source = QStringLiteral("learned");
            c.hitWord = normText;
            out.append(c);
            return out;   // 学习过的表述直接定，不再算其它
        }
    }

    // 命令通道：/前缀时取命令词（首个空格前）
    QString cmdWord = normText;
    if (isSlash) {
        const int sp = normText.indexOf(QLatin1Char(' '));
        cmdWord = sp < 0 ? normText : normText.left(sp);
    }

    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable)
            continue;
        Candidate best;
        best.toolName = t.name;

        // ① 精确（title/name/aliases）→ 置信 1.0
        QStringList exact = t.aliases;
        exact.prepend(t.title);
        exact.prepend(t.name);
        for (const QString &w : exact) {
            const QString nw = normalize(w);
            if (cmdWord == nw || (!isSlash && normText.contains(nw) && nw.size() >= 2)) {
                best.confidence = 1.0;
                best.source = isSlash ? QStringLiteral("slash-exact") : QStringLiteral("synonym");
                best.hitWord = w;
                break;
            }
        }

        // ② 同义词表（synonyms）包含 → 0.9
        if (best.confidence < 0.9) {
            for (const QString &w : t.synonyms) {
                const QString nw = normalize(w);
                if (nw.size() >= 1 && normText.contains(nw)) {
                    best.confidence = 0.9;
                    best.source = QStringLiteral("synonym");
                    best.hitWord = w;
                    break;
                }
            }
        }

        // ③ 命令模糊（编辑距离≤2 或前缀）→ 0.7~0.85
        if (isSlash && best.confidence < 0.7 && !cmdWord.isEmpty()) {
            for (const QString &w : exact) {
                const QString nw = normalize(w);
                const int d = editDistance(cmdWord, nw);
                if (d <= 2 && nw.size() >= 2) {
                    const double c = 0.85 - 0.07 * d;   // d0=0.85 d1=0.78 d2=0.71
                    if (c > best.confidence) {
                        best.confidence = c;
                        best.source = QStringLiteral("slash-fuzzy");
                        best.hitWord = w;
                    }
                }
            }
        }

        // ④ 字符 bigram 相似度（离线轻量语义，仅候选不直接执行）→ ≤0.6
        if (best.confidence < 0.6) {
            double maxSim = 0.0;
            QString simWord;
            QStringList all = t.synonyms;
            all.append(t.title);
            for (const QString &w : all) {
                const double sim = bigramSimilarity(normText, normalize(w));
                if (sim > maxSim) { maxSim = sim; simWord = w; }
            }
            if (maxSim >= 0.3) {
                best.confidence = qMin(0.6, maxSim);   // 封顶 0.6（中置信，给候选）
                best.source = QStringLiteral("bigram");
                best.hitWord = simWord;
            }
        }

        if (best.confidence > 0.0)
            out.append(best);
    }

    std::sort(out.begin(), out.end(), [](const Candidate &a, const Candidate &b) {
        return a.confidence > b.confidence;
    });
    return out;
}

QString IntentResolver::stripHitWord(const QString &text, const QString &hitWord) const
{
    QString s = text;
    s.remove(hitWord);
    return s.trimmed();
}

// ---- 主入口 ----
IntentResolver::IntentResult IntentResolver::resolve(const QString &text, bool hasAi)
{
    IntentResult r;
    const QString norm = normalize(text);
    if (norm.isEmpty())
        return r;

    const bool isSlash = norm.startsWith(QLatin1Char('/'));
    const QString body = isSlash ? norm.mid(1).trimmed() : norm;

    // ④ 否定/询问否决（规则否决权，先于一切执行）
    QString blockReason;
    if (isNegationOrQuery(body, &blockReason)) {
        r.blocked = true;
        r.blockReason = blockReason;
        r.needClarify = true;
        // 仍给候选（让用户知道有哪些技能），但不执行
        r.candidates = rankCandidates(body, isSlash).mid(0, 3);
        return r;
    }

    // ⑤ 上下文承接：无明确新意图时，"再/又/重新/换/它"承接上轮
    const bool hasContext = !m_lastTool.isEmpty()
            && m_lastAt.isValid()
            && m_lastAt.secsTo(QDateTime::currentDateTime()) <= 300;
    static const QStringList repeatWords = {
        QStringLiteral("再"), QStringLiteral("又"), QStringLiteral("重新"),
        QStringLiteral("再来"), QStringLiteral("再读"), QStringLiteral("再看"),
    };
    static const QStringList switchWords = {
        QStringLiteral("换"), QStringLiteral("另一个"), QStringLiteral("换个"),
    };
    if (hasContext) {
        bool isRepeat = false, isSwitch = false;
        for (const QString &w : repeatWords) if (body.contains(w)) { isRepeat = true; break; }
        for (const QString &w : switchWords) if (body.contains(w)) { isSwitch = true; break; }
        // 仅当当前句没有命中其它工具的明确意图时才承接
        QList<Candidate> cands = rankCandidates(body, isSlash);
        const bool hasNewIntent = !cands.isEmpty() && cands.first().confidence >= 0.9
                && cands.first().toolName != m_lastTool;
        if ((isRepeat || isSwitch) && !hasNewIntent) {
            r.toolName = m_lastTool;
            r.source = QStringLiteral("context");
            r.confidence = 0.85;
            if (isRepeat) {
                r.args = m_lastArgs;   // 复用参数
            } else {
                // 换：复用工具，参数从当前句提取（待补）
                const CapabilityBus::ToolSpec *spec = m_bus->findTool(m_lastTool);
                if (spec) {
                    const QJsonObject ex = m_bus->extractArgs(*spec, body);
                    r.args = ex.value(QStringLiteral("args")).toObject();
                    r.leftover = ex.value(QStringLiteral("leftover")).toString();
                }
            }
            return r;
        }
    }

    // ⑥ 候选 + 仲裁
    QList<Candidate> cands = rankCandidates(body, isSlash);
    r.candidates = cands.mid(0, 3);
    if (cands.isEmpty()) {
        r.needClarify = true;
        return r;
    }

    const Candidate &top = cands.first();
    r.confidence = top.confidence;
    r.source = top.source;

    // 置信阈值：≥0.8 执行 / 0.5-0.8 候选 / <0.5 澄清
    if (top.confidence >= 0.8) {
        r.toolName = top.toolName;
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(top.toolName);
        if (spec) {
            const QString argStr = stripHitWord(body, top.hitWord);
            const QJsonObject ex = m_bus->extractArgs(*spec, argStr);
            r.args = ex.value(QStringLiteral("args")).toObject();
            r.leftover = ex.value(QStringLiteral("leftover")).toString();
        }
    } else if (top.confidence >= 0.5) {
        r.needClarify = true;   // 中置信：给候选让用户选，不直接执行
    } else {
        r.needClarify = true;   // 低置信：澄清
    }
    return r;
}

void IntentResolver::remember(const QString &toolName, const QJsonObject &args)
{
    m_lastTool = toolName;
    m_lastArgs = args;
    m_lastAt = QDateTime::currentDateTime();
}

// ---- Ph4：反馈迭代（本地学习表）----

void IntentResolver::learn(const QString &utterance, const QString &toolName)
{
    const QString key = normalize(utterance);
    if (key.isEmpty() || toolName.isEmpty())
        return;
    Learned &l = m_learned[key];
    l.tool = toolName;
    l.weight = qMin(3.0, l.weight + 1.0);   // 确认一次加权，封顶 3
}

void IntentResolver::correct(const QString &utterance, const QString &wrongTool)
{
    const QString key = normalize(utterance);
    if (key.isEmpty())
        return;
    auto it = m_learned.find(key);
    if (it != m_learned.end() && it->tool == wrongTool) {
        it->weight -= 2.0;   // 纠正降权；≤0 后不再命中
        if (it->weight <= -2.0)
            m_learned.erase(it);   // 多次纠正彻底移除
    } else {
        // 没学过也记负样本，防止后续误学
        Learned &l = m_learned[key];
        l.tool = wrongTool;
        l.weight = -1.0;
    }
}

void IntentResolver::loadLearned(const QString &path)
{
    m_learned.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
        const QJsonObject v = it.value().toObject();
        Learned l;
        l.tool = v.value(QStringLiteral("tool")).toString();
        l.weight = v.value(QStringLiteral("weight")).toDouble(1.0);
        if (!l.tool.isEmpty())
            m_learned.insert(it.key(), l);
    }
}

void IntentResolver::saveLearned(const QString &path) const
{
    QJsonObject o;
    for (auto it = m_learned.constBegin(); it != m_learned.constEnd(); ++it) {
        QJsonObject v;
        v.insert(QStringLiteral("tool"), it->tool);
        v.insert(QStringLiteral("weight"), it->weight);
        o.insert(it.key(), v);
    }
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.close();
    }
}

QJsonObject IntentResolver::exportLearned() const
{
    QJsonObject o;
    for (auto it = m_learned.constBegin(); it != m_learned.constEnd(); ++it) {
        if (it->weight > 0)
            o.insert(it.key(), it->tool);
    }
    return o;
}

} // namespace DeskMate
