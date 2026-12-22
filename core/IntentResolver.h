#ifndef INTENTRESOLVER_H
#define INTENTRESOLVER_H

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QDateTime>
#include <QList>
#include <QHash>

#include "core/CapabilityBus.h"

namespace DeskMate {

// D-95：意图匹配编排器——把"关键词相等/包含"升级为"意图理解"。
//
// 为什么需要它（用户痛点 P1-P6）：
//   resolveCommand 只认精确串、tryLocalNaturalLanguage 用 contains(别名)，
//   导致漏匹配（相似表述不认）、误匹配（否定句也执行）、无上下文。
//   本层统一做：规范化 → 命令/语义/规则三通道 → 否定询问否决 → 上下文承接
//   → 置信仲裁 → 候选兜底。规则层有否决权（治误匹配），语义层负责理解相似表述。
//
// 离线零依赖：轻量语义用字符 bigram Jaccard 相似度，不引重模型、不联网。
// 有 AI 时语义通道复用现有 function calling（本层只做否决+仲裁，不新开链路）。
//
// 扩展强制（G-INTENT）：新工具必须声明 synonyms/examples（check-capability-sync B6），
// 注册即自动纳入匹配，核心零改动。
class IntentResolver
{
public:
    // 一个匹配候选：工具名 + 置信度 + 来源 + 命中词。
    struct Candidate {
        QString toolName;
        double confidence = 0.0;   // 0~1
        QString source;            // "slash-exact"/"slash-fuzzy"/"synonym"/"bigram"/"context"/"learned"/"learned-pattern"
        QString hitWord;           // 命中的表述（用于从原句剥离）
    };

    // 仲裁后的最终意图。
    struct IntentResult {
        QString toolName;          // 空=未定（走兜底）
        QJsonObject args;          // 提取的参数
        QString leftover;          // 剩余问句
        double confidence = 0.0;
        QString source;
        QList<Candidate> candidates;  // 兜底候选（top1-3）
        bool blocked = false;      // 被否定/询问否决
        QString blockReason;       // 否决原因（澄清用）
        bool needClarify = false;  // 低置信需澄清
    };

    explicit IntentResolver(CapabilityBus *bus);

    // 主入口：解析一句用户输入（无 / 前缀的自然语言，或带 / 的命令）。
    // hasAi=true 时语义通道由调用方（function calling）承担，本层做否决+候选。
    IntentResult resolve(const QString &text, bool hasAi);

    // T-1015（G）：/命令精确未命中时的模糊候选（编辑距离≤2，只算命令通道，
    // 不走学习/承接/否决——调用方拿 top1 给确认提示，不直接执行）。
    QList<Candidate> slashFuzzyCandidates(const QString &cmdWord) const;

    // T-1015（D）：只判上下文承接（再/又/重新/换/另一个，TTL 内且无新强意图）。
    // 有 AI 路径的本地直达用；不命中返回空 toolName。
    IntentResult resolveContextOnly(const QString &text);

    // 记录一轮已执行意图（供上下文承接）。
    void remember(const QString &toolName, const QJsonObject &args);
    // 清空承接上下文与内存学习表（会话切换/测试隔离用；落盘文件不动，重新 loadLearned 恢复）。
    void forgetContext();

    // ---- D-95 Ph4：反馈迭代（本地学习表，只存用户机器，不上传）----
    // 用户确认了某候选（点选/澄清后选中）→ 记"表述→工具"正映射，下次同表述直接命中。
    void learn(const QString &utterance, const QString &toolName);
    // 显式纠正（"不对/不是这个"）→ 记负样本，降该映射权重（撤销上次学习）。
    void correct(const QString &utterance, const QString &wrongTool);
    // T-1015（D-125）：模式化学习——把表述里的路径/URL/数字/引号段掩码成 {*}，
    // 「看看 X」学一次，换个路径的新句同模式直接命中。显式确认（点候选/执行成功）才升模式。
    void learnPattern(const QString &utterance, const QString &toolName);
    void correctPattern(const QString &utterance, const QString &wrongTool);
    // 按模式键直接纠正（显式纠正作用于上一轮模式命中的场景）。
    void correctPatternKey(const QString &patternKey, const QString &wrongTool);
    // 学习表落盘/加载（JSON，保存根下 intent-learn.json，D-111；v2 含 patterns 段，旧格式可读）。
    void loadLearned(const QString &path);
    void saveLearned(const QString &path) const;
    // 导出学习到的正映射（供人工评审并入插件 synonyms）。
    QJsonObject exportLearned() const;

    // ---- 子步骤（公开供单测/断言直接验）----
    static QString normalize(const QString &text);
    // 否定/询问检测：返回 true=应否决（不执行）。reason 出参说明。
    static bool isNegationOrQuery(const QString &text, QString *reason);
    // 字符 bigram Jaccard 相似度（0~1，离线轻量语义）。
    static double bigramSimilarity(const QString &a, const QString &b);
    // T-1015（F）：窗口化 bigram——取文本全部 len 字窗口与词算相似度的最大值，
    // 长句不再被整句稀释（「帮我把…文件读一下」里的触发短语也能被看见）。
    static double windowBigram(const QString &text, const QString &word);
    // 编辑距离（Levenshtein，模糊命令用）。
    static int editDistance(const QString &a, const QString &b);
    // T-1015（E）：表述模式化——路径/URL/数字/引号段 → {*}，其余保留。
    static QString patternOf(const QString &normText);
    // T-1015（B）：残渣检测——剥离命中词后剩余文本仍含其它工具的触发模式 → true（降置信）。
    bool hasTriggerResidue(const QString &text, const QString &hitWord, const QString &selfTool) const;

private:
    QList<Candidate> rankCandidates(const QString &normText, bool isSlash);
    QString stripHitWord(const QString &text, const QString &hitWord) const;

    CapabilityBus *m_bus;
    // ContextStore：上轮意图（TTL 5 分钟）。
    QString m_lastTool;
    QJsonObject m_lastArgs;
    QDateTime m_lastAt;
    // Ph4 学习表：归一化表述 → {toolName, weight}。weight 正=学过，负=被纠正。
    struct Learned { QString tool; double weight = 1.0; };
    QHash<QString, Learned> m_learned;
    // T-1015（E）：模式表（{*} 掩码后的表述模式 → 工具+权重），与整句表同落盘文件。
    QHash<QString, Learned> m_patterns;
};

} // namespace DeskMate

#endif // INTENTRESOLVER_H
