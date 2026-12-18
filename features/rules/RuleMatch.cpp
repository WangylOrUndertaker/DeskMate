#include "RuleMatch.h"

#include <QSet>
#include <QRegularExpression>
#include <algorithm>

namespace DeskMate {

QString normalizeRuleText(const QString &text)
{
    QString s;
    s.reserve(text.size());
    for (const QChar &c : text) {
        const ushort u = c.unicode();
        if (u >= 0xFF01 && u <= 0xFF5E)      // 全角 ASCII → 半角
            s.append(QChar(u - 0xFEE0));
        else if (u == 0x3000)               // 全角空格
            s.append(QLatin1Char(' '));
        else
            s.append(c);
    }
    return s.simplified().toLower().trimmed();
}

double ruleBigramSimilarity(const QString &a, const QString &b)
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
    QSet<QString> sa = bigrams(a);
    QSet<QString> sb = bigrams(b);
    const int inter = sa.intersect(sb).size();
    sa = bigrams(a);   // intersect 会改 sa，重算后再 unite
    const int uni = sa.unite(sb).size();
    return uni > 0 ? double(inter) / double(uni) : 0.0;
}

namespace {
// 去掉扩展名与常见分隔符，得到"文件名主干"（工时规则.txt → 工时规则）。
QString stemOf(const QString &fileName)
{
    QString s = fileName;
    const int dot = s.lastIndexOf(QLatin1Char('.'));
    if (dot > 0)
        s = s.left(dot);
    // 分隔符（_ - 空格）转空格，便于按词比较
    s.replace(QRegularExpression(QStringLiteral("[_\\-]+")), QStringLiteral(" "));
    return normalizeRuleText(s);
}
} // namespace

QList<RuleCandidate> matchRuleFiles(const QString &query, const QStringList &fileNames)
{
    const QString q = normalizeRuleText(query);
    QList<RuleCandidate> out;
    if (q.isEmpty())
        return out;

    for (const QString &fn : fileNames) {
        const QString stem = stemOf(fn);
        if (stem.isEmpty())
            continue;
        RuleCandidate c;
        c.fileName = fn;
        if (stem == q) {
            c.score = 1.0;
            c.reason = QStringLiteral("文件名与需求完全一致");
        } else if (stem.contains(q)) {
            c.score = 0.9;
            c.reason = QStringLiteral("文件名包含「%1」").arg(q);
        } else if (q.contains(stem)) {
            c.score = 0.85;
            c.reason = QStringLiteral("需求包含文件名「%1」").arg(stem);
        } else {
            // 词级交集：需求里的词出现在文件名里（"算工时" → "工时"）
            const QStringList qWords = q.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            QString hit;
            for (const QString &w : qWords) {
                if (w.size() >= 2 && stem.contains(w)) { hit = w; break; }
            }
            if (!hit.isEmpty()) {
                c.score = 0.6;
                c.reason = QStringLiteral("文件名含需求关键词「%1」").arg(hit);
            } else {
                // 中文无空格分词：逐字符 2-gram 子串命中也算相关
                // （"工时计算" vs "工时规则"：共同 bigram "工时"）
                const double sim = ruleBigramSimilarity(q, stem);
                c.score = sim;
                c.reason = QStringLiteral("字符相似度 %1").arg(QString::number(sim, 'f', 2));
            }
        }
        if (c.score >= 0.3)
            out.append(c);
    }
    std::stable_sort(out.begin(), out.end(), [](const RuleCandidate &a, const RuleCandidate &b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.fileName < b.fileName;
    });
    while (out.size() > 3)
        out.removeLast();
    return out;
}

} // namespace DeskMate
