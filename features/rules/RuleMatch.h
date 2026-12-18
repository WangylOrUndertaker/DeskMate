#ifndef RULEMATCH_H
#define RULEMATCH_H

#include <QString>
#include <QStringList>
#include <QList>

namespace DeskMate {

// 规则文件名匹配（D-103 / T-986，纯函数，无头可单测）。
//
// 用户拍板：「规则识别和匹配先基于目录列表及文件名完成，暂不实现目录内容检索，
// 同时保留读取指定文件内容用于后续规则解析的能力。」
// 所以本模块**只看文件名**，不打开任何文件；命中后由调用方用 read_file 读内容解析。
//
// 与 core/IntentResolver 的分工：IntentResolver 匹配"用户话术→工具"（ utterance 级），
// 这里匹配"需求关键词→规则文件名"（filename 级）。两者算法同族（归一 + bigram），
// 但本模块刻意自包含（只依赖 QtCore），以便 unit-tests 无头链接，不拖入 CapabilityBus。
struct RuleCandidate {
    QString fileName;   // 原始文件名（含扩展名）
    double score = 0.0; // 0~1
    QString reason;     // 匹配依据（给人/模型看的可解释理由）
};

// 归一：全角→半角、空白折叠、英文小写（与 IntentResolver::normalize 同口径）。
QString normalizeRuleText(const QString &text);

// 字符 bigram Jaccard 相似度（0~1）。
double ruleBigramSimilarity(const QString &a, const QString &b);

// 按文件名匹配规则。fileNames 为目录里的文件名列表（含扩展名）。
// 打分：完全一致 1.0 > 包含关键词 0.9 > 含共同词组 0.6 > bigram 相似度。
// 只返回 score ≥ 0.3 的候选，按分数降序（同分按文件名升序），最多 3 条。
// 空列表 = 未匹配（调用方须如实报"未匹配"并列出可用文件，绝不猜一套规则）。
QList<RuleCandidate> matchRuleFiles(const QString &query, const QStringList &fileNames);

} // namespace DeskMate

#endif // RULEMATCH_H
