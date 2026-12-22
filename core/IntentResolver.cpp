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
// T-1015（A/G9）：否决词收窄——「别/不要/不用」必须后接动作词才否决，
// 「别人发的文件」「不用谢，帮我读文件」不再被误拦（宁可放过去，规则只拦明确的）。
bool IntentResolver::isNegationOrQuery(const QString &text, QString *reason)
{
    const QString t = normalize(text);
    static const QStringList negStrong = {
        QStringLiteral("不想"), QStringLiteral("不必"), QStringLiteral("无需"),
        QStringLiteral("不是要"), QStringLiteral("并非"), QStringLiteral("不要想"),
    };
    for (const QString &w : negStrong) {
        if (t.contains(w)) {
            if (reason) *reason = QStringLiteral("否定句（%1）").arg(w);
            return true;
        }
    }
    static const QRegularExpression negActionRe(QStringLiteral(
        "(?:不要|不用|别)\\s*(?:打开|读取|读|看|瞧|列出|列|写|保存|存|导出|删除|删掉|删|"
        "移除|完成|标记|创建|新建|建|设|设置|添加|加|查|查询|搜索|搜|找|执行|运行|发送|提醒)"));
    const auto negM = negActionRe.match(t);
    if (negM.hasMatch()) {
        if (reason) *reason = QStringLiteral("否定句（%1）").arg(negM.captured(0));
        return true;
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

// ---- T-1015（F）：窗口化 bigram ----
// 整句 vs 短词算 Jaccard 会被长句稀释（「帮我把上周的会议纪要整理一下读一读」）。
// 改为在句内滑动与词等长的窗口（±1 字容差），取最大相似度——触发短语藏在长句里也能被看见。
double IntentResolver::windowBigram(const QString &text, const QString &word)
{
    if (text.isEmpty() || word.isEmpty())
        return 0.0;
    if (text.size() <= word.size() + 2)
        return bigramSimilarity(text, word);
    double best = 0.0;
    const int wlen = word.size();
    for (int len = qMax(1, wlen - 1); len <= wlen + 1; ++len) {
        for (int i = 0; i + len <= text.size(); ++i) {
            const double sim = bigramSimilarity(text.mid(i, len), word);
            if (sim > best)
                best = sim;
        }
    }
    return best;
}

// ---- T-1015（E）：表述模式化 ----
// 路径/URL/数字/引号段掩码成 {*}：「看看 C:\a.txt」与「看看 D:\b.md」同模式。
// 入参先 normalize（调用方可能传原句，盘符大小写需要归一）。
QString IntentResolver::patternOf(const QString &normText)
{
    QString s = normalize(normText);
    static const QRegularExpression urlRe(QStringLiteral("https?://[^\\s\"'<>|]+"));
    static const QRegularExpression pathRe(QStringLiteral(
        "\"[^\"]+\"|'[^']+'|(?:[a-z]:[\\\\/]|\\\\\\\\)[^\\s\"<>|]+"));
    static const QRegularExpression numRe(QStringLiteral("[0-9]+(?:[.:：][0-9]+)*"));
    s.replace(urlRe, QStringLiteral("{*}"));
    s.replace(pathRe, QStringLiteral("{*}"));
    s.replace(numRe, QStringLiteral("{*}"));
    return s.simplified();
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

// ---- T-1015（B）：残渣检测 ----
// 剥离本工具命中词后，剩余文本仍含**其它工具**的触发词（≥2字）→ 说明这句话
// 可能另有所指（「我今天的任务好多」剥掉「任务」还剩闲聊残渣不算；
// 「读一下目录里有什么」剥掉「读一下」还剩 list_dir 触发词 → 降置信给候选）。
bool IntentResolver::hasTriggerResidue(const QString &text, const QString &hitWord,
                                       const QString &selfTool) const
{
    if (!m_bus)
        return false;
    QString rest = text;
    rest.remove(normalize(hitWord));
    rest = rest.simplified();
    if (rest.size() < 2)
        return false;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable || t.name == selfTool)
            continue;
        QStringList words = t.aliases;
        words.append(t.title);
        for (const QString &w : t.synonyms) {
            if (normalize(w).size() >= 2)
                words.append(w);
        }
        for (const QString &w : words) {
            const QString nw = normalize(w);
            if (nw.size() >= 2 && rest.contains(nw))
                return true;
        }
    }
    return false;
}

// ---- 候选排序：对每个 localCallable 工具算最高置信 ----
QList<IntentResolver::Candidate> IntentResolver::rankCandidates(const QString &normText, bool isSlash)
{
    QList<Candidate> out;
    if (!m_bus)
        return out;

    // Ph4：学习表命中（用户确认过的表述）→ 最高优先级，直接高置信。
    // 权重>0 才生效；被纠正（weight≤0）的映射不命中。
    // hitWord 留空：整句命中不剥整句，参数按原句提取（句中的路径槽位还在原句里）。
    const auto lit = m_learned.constFind(normText);
    if (lit != m_learned.constEnd() && lit->weight > 0) {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(lit->tool);
        if (spec && spec->localCallable) {
            Candidate c;
            c.toolName = lit->tool;
            c.confidence = qMin(1.0, 0.95 + 0.05 * lit->weight);
            c.source = QStringLiteral("learned");
            out.append(c);
            return out;   // 学习过的表述直接定，不再算其它
        }
    }

    // T-1015（E）：模式表命中——整句没学过，但「触发短语+槽位」模式学过（换个路径/数字也认）。
    // 模式必须含真实触发短语（≥2 字且非纯槽位），防止「好的{*}」这类闲聊模式误学。
    const QString pat = patternOf(normText);
    QString patCore = pat;
    patCore.remove(QStringLiteral("{*}"));
    patCore = patCore.simplified();
    const auto pit = m_patterns.constFind(pat);
    if (pit != m_patterns.constEnd() && pit->weight > 0 && pat != normText
        && patCore.size() >= 2) {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(pit->tool);
        if (spec && spec->localCallable) {
            Candidate c;
            c.toolName = pit->tool;
            c.confidence = qMin(0.95, 0.9 + 0.02 * pit->weight);
            c.source = QStringLiteral("learned-pattern");
            out.append(c);
            return out;
        }
    }

    // 命令通道：/前缀时取命令词（首个空格前）
    QString cmdWord = normText;
    if (isSlash) {
        const int sp = normText.indexOf(QLatin1Char(' '));
        cmdWord = sp < 0 ? normText : normText.left(sp);
    }

    // T-1015（A）：领域锚点按工具类别取——文件类认文件/目录/路径，网页类认链接/网址，
    // 待办类认时间词，飞书类认飞书/考勤。单字同义词须伴随本域锚点才升 0.9。
    static const QStringList baseAnchors = {
        QStringLiteral("文件"), QStringLiteral("目录"), QStringLiteral("文件夹"),
        QStringLiteral("路径"), QStringLiteral("内容"), QStringLiteral("文档"),
        QStringLiteral("磁盘"), QStringLiteral("盘"),
    };
    static const QRegularExpression pathLikeRe(QStringLiteral(
        "(?:[a-z]:[\\\\/]|\\\\\\\\)|https?://"));
    // 槽位信号：路径/URL/数字，或时间词（待办的事由+时间齐全也是强表述）。
    static const QRegularExpression slotRe(QStringLiteral(
        "(?:[a-z]:[\\\\/]|\\\\\\\\)|https?://|[0-9]|"
        "明天|今天|后天|大后天|明早|今晚|明晚|今早|下周|本周|周一|周二|周三|周四|周五|周六|周日|月底"));

    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable)
            continue;
        Candidate best;
        best.toolName = t.name;

        QStringList domainAnchors = baseAnchors;
        if (t.category == QLatin1String("web")) {
            domainAnchors << QStringLiteral("链接") << QStringLiteral("网址")
                          << QStringLiteral("网页") << QStringLiteral("页面")
                          << QStringLiteral("站点");
        } else if (t.category == QLatin1String("todo")) {
            domainAnchors << QStringLiteral("明天") << QStringLiteral("今天")
                          << QStringLiteral("后天") << QStringLiteral("点")
                          << QStringLiteral("提醒");
        } else if (t.category == QLatin1String("feishu")) {
            domainAnchors << QStringLiteral("飞书") << QStringLiteral("考勤")
                          << QStringLiteral("打卡");
        }
        const bool hasPathToken = pathLikeRe.match(normText).hasMatch();
        bool hasDomainAnchor = false;
        for (const QString &a : domainAnchors) {
            if (normText.contains(a)) { hasDomainAnchor = true; break; }
        }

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
        // T-1015（A）：单字同义词（读/看/写/存…）单独出现只给 0.55（候选不执行），
        // 须伴随本域锚点或路径/URL token 才升 0.9——D-56 准入标准推广到全部词表。
        if (best.confidence < 0.9) {
            for (const QString &w : t.synonyms) {
                const QString nw = normalize(w);
                if (nw.size() >= 1 && normText.contains(nw)) {
                    if (nw.size() == 1 && !hasDomainAnchor && !hasPathToken && !isSlash) {
                        best.confidence = 0.55;
                    } else {
                        best.confidence = 0.9;
                    }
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

        // ④ 窗口化 bigram（离线轻量语义，仅候选不直接执行）→ ≤0.6
        if (best.confidence < 0.6) {
            double maxSim = 0.0;
            QString simWord;
            QStringList all = t.synonyms;
            all.append(t.title);
            for (const QString &w : all) {
                const double sim = windowBigram(normText, normalize(w));
                if (sim > maxSim) { maxSim = sim; simWord = w; }
            }
            if (maxSim >= 0.3) {
                best.confidence = qMin(0.6, maxSim);   // 封顶 0.6（中置信，给候选）
                best.source = QStringLiteral("bigram");
                best.hitWord = simWord;
            }
        }

        // T-1015（B）：三信号置信度——词面命中之上叠加残渣率与锚定强度。
        // ① 剥词后仍有其它工具触发残渣 → 扣 0.25（这句话可能另有所指）；
        // ② 剥词后剩余 ≥2 字、既无槽位（路径/URL/数字）也无本域锚点 → 扣 0.3——
        // 「看看这天气」「我今天的任务好多」这类通用词干扰句从执行档拉回候选档。
        // 强表述（「看看 C:\…」「明天九点提醒我交周报」）有槽位/锚点，不受影响。
        if (!isSlash && best.confidence >= 0.8 && best.source != QLatin1String("learned")) {
            if (hasTriggerResidue(normText, best.hitWord, t.name)) {
                best.confidence = qMax(0.5, best.confidence - 0.25);
            } else {
                QString rest = normText;
                rest.remove(normalize(best.hitWord));
                rest = rest.simplified();
                bool restHasAnchor = false;
                for (const QString &a : domainAnchors) {
                    if (rest.contains(a)) { restHasAnchor = true; break; }
                }
                if (rest.size() >= 2 && !slotRe.match(rest).hasMatch() && !restHasAnchor)
                    best.confidence = qMax(0.5, best.confidence - 0.3);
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

// ---- T-1015（G）：/命令模糊候选（只算命令通道）----
QList<IntentResolver::Candidate> IntentResolver::slashFuzzyCandidates(const QString &cmdWord) const
{
    QList<Candidate> out;
    if (!m_bus)
        return out;
    const QString nw = normalize(cmdWord);
    if (nw.isEmpty())
        return out;
    for (const CapabilityBus::ToolSpec &t : m_bus->tools()) {
        if (!t.localCallable)
            continue;
        QStringList exact = t.aliases;
        exact.prepend(t.title);
        exact.prepend(t.name);
        Candidate best;
        best.toolName = t.name;
        for (const QString &w : exact) {
            const QString ew = normalize(w);
            if (ew.size() < 2)
                continue;
            const int d = editDistance(nw, ew);
            if (d <= 2) {
                const double c = 0.85 - 0.07 * d;
                if (c > best.confidence) {
                    best.confidence = c;
                    best.source = QStringLiteral("slash-fuzzy");
                    best.hitWord = w;
                }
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

// ---- T-1015（D）：只判上下文承接 ----
IntentResolver::IntentResult IntentResolver::resolveContextOnly(const QString &text)
{
    IntentResult r;
    const QString norm = normalize(text);
    if (norm.isEmpty() || norm.startsWith(QLatin1Char('/')))
        return r;
    const bool hasContext = !m_lastTool.isEmpty()
            && m_lastAt.isValid()
            && m_lastAt.secsTo(QDateTime::currentDateTime()) <= 300;
    if (!hasContext)
        return r;
    static const QStringList repeatWords = {
        QStringLiteral("再"), QStringLiteral("又"), QStringLiteral("重新"),
        QStringLiteral("再来"), QStringLiteral("再读"), QStringLiteral("再看"),
    };
    static const QStringList switchWords = {
        QStringLiteral("换"), QStringLiteral("另一个"), QStringLiteral("换个"),
    };
    bool isRepeat = false, isSwitch = false;
    for (const QString &w : repeatWords) if (norm.contains(w)) { isRepeat = true; break; }
    for (const QString &w : switchWords) if (norm.contains(w)) { isSwitch = true; break; }
    if (!isRepeat && !isSwitch)
        return r;
    QList<Candidate> cands = rankCandidates(norm, false);
    const bool hasNewIntent = !cands.isEmpty() && cands.first().confidence >= 0.9
            && cands.first().toolName != m_lastTool;
    if (hasNewIntent)
        return r;
    r.toolName = m_lastTool;
    r.source = QStringLiteral("context");
    r.confidence = 0.85;
    if (isRepeat) {
        r.args = m_lastArgs;
    } else {
        const CapabilityBus::ToolSpec *spec = m_bus->findTool(m_lastTool);
        if (spec) {
            const QJsonObject ex = m_bus->extractArgs(*spec, norm);
            r.args = ex.value(QStringLiteral("args")).toObject();
            r.leftover = ex.value(QStringLiteral("leftover")).toString();
        }
    }
    return r;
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
            const QString argStr = top.hitWord.isEmpty() ? body : stripHitWord(body, top.hitWord);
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

void IntentResolver::forgetContext()
{
    m_lastTool.clear();
    m_lastArgs = QJsonObject();
    m_lastAt = QDateTime();
    m_learned.clear();
    m_patterns.clear();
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
    correctPattern(utterance, wrongTool);
}

// ---- T-1015（E）：模式化学习 ----
void IntentResolver::learnPattern(const QString &utterance, const QString &toolName)
{
    const QString pat = patternOf(normalize(utterance));
    if (pat.isEmpty() || toolName.isEmpty() || pat == normalize(utterance))
        return;   // 无可掩码槽位的表述不进模式表（整句表已覆盖）
    QString core = pat;
    core.remove(QStringLiteral("{*}"));
    if (core.simplified().size() < 2)
        return;   // 纯槽位/单字模式不学（「好的{*}」这类闲聊没有触发短语）
    Learned &l = m_patterns[pat];
    l.tool = toolName;
    l.weight = qMin(3.0, l.weight + 1.0);
}

void IntentResolver::correctPattern(const QString &utterance, const QString &wrongTool)
{
    correctPatternKey(patternOf(normalize(utterance)), wrongTool);
}

void IntentResolver::correctPatternKey(const QString &patternKey, const QString &wrongTool)
{
    if (patternKey.isEmpty())
        return;
    auto it = m_patterns.find(patternKey);
    if (it != m_patterns.end() && it->tool == wrongTool) {
        it->weight -= 2.0;
        if (it->weight <= -2.0)
            m_patterns.erase(it);
    }
}

void IntentResolver::loadLearned(const QString &path)
{
    m_learned.clear();
    m_patterns.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    // v2：{version:2, entries:{...}, patterns:{...}}；旧格式（扁平表述→{tool,weight}）兼容读。
    const bool v2 = root.value(QStringLiteral("version")).toInt() >= 2;
    const QJsonObject entries = v2 ? root.value(QStringLiteral("entries")).toObject() : root;
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
        const QJsonObject v = it.value().toObject();
        Learned l;
        l.tool = v.value(QStringLiteral("tool")).toString();
        l.weight = v.value(QStringLiteral("weight")).toDouble(1.0);
        if (!l.tool.isEmpty())
            m_learned.insert(it.key(), l);
    }
    if (v2) {
        const QJsonObject pats = root.value(QStringLiteral("patterns")).toObject();
        for (auto it = pats.constBegin(); it != pats.constEnd(); ++it) {
            const QJsonObject v = it.value().toObject();
            Learned l;
            l.tool = v.value(QStringLiteral("tool")).toString();
            l.weight = v.value(QStringLiteral("weight")).toDouble(1.0);
            if (!l.tool.isEmpty())
                m_patterns.insert(it.key(), l);
        }
    }
}

void IntentResolver::saveLearned(const QString &path) const
{
    QJsonObject entries;
    for (auto it = m_learned.constBegin(); it != m_learned.constEnd(); ++it) {
        QJsonObject v;
        v.insert(QStringLiteral("tool"), it->tool);
        v.insert(QStringLiteral("weight"), it->weight);
        entries.insert(it.key(), v);
    }
    QJsonObject pats;
    for (auto it = m_patterns.constBegin(); it != m_patterns.constEnd(); ++it) {
        QJsonObject v;
        v.insert(QStringLiteral("tool"), it->tool);
        v.insert(QStringLiteral("weight"), it->weight);
        pats.insert(it.key(), v);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("entries"), entries);
    root.insert(QStringLiteral("patterns"), pats);
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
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
