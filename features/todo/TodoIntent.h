#ifndef TODOINTENT_H
#define TODOINTENT_H

#include <QString>
#include <QDateTime>
#include <QVector>

namespace DeskMate {

// 待办解析层（T-276 / D-56）。
//
// 定位：把「明天九点提醒我交周报」这类自然语言，抽成 (事由, 时间) 两个槽位。
// 只做词表 + 正则，**不做语义理解、不调用模型**——这是用户明确要的路线：
//   「我列出清单，用户按清单说话」
//
// 为什么单独成一个纯函数模块而不是塞进 TodoExtension：
//   ① 纯函数可单元测试，不需要起进程、不需要 QObject；
//   ② TodoExtension 只管"存 + 定时提醒"，不该关心自然语言；
//   ③ 解析规则会反复调（用户说"漏了要能察觉"），独立文件便于对照维护。
//
// 核心原则（用户原话）：
//   「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做。」
// 四类路径：
//   时间✅ 事由✅ → Ready，直接建
//   时间❌ 事由✅ → NeedTime，反问"什么时候提醒你？"
//   时间✅ 事由❌ → NeedTitle，反问"提醒你做什么？"
//   时间❌ 事由❌ → Ignore，当闲聊，不打扰
enum class TodoIntentKind {
    Ignore,     // 与待办无关，交给模型当普通对话
    Ready,      // 两个槽都齐，可以建
    NeedTime,   // 缺时间 → 反问
    NeedTitle,  // 缺事由 → 反问
    Ambiguous,  // 时间能解析但有歧义（如"月底"）→ 反问确认
};

// 解析结果。故意把"抽到的原文片段"也带上，便于反问时引用用户自己的说法。
struct TodoIntent {
    TodoIntentKind kind = TodoIntentKind::Ignore;

    QString title;        // 事由槽（去掉时间词和动词后的剩余部分）
    QDateTime dueAt;      // 解析出的绝对时间
    QString timeText;     // 时间槽的原文（如"明天九点"），用于反问与告知
    QString actionText;   // 命中的动作词原文（如"提醒我"）
    QString ambiguity;    // Ambiguous 时说明哪里不确定（如"'月底'是 12 月 31 日吗？"）
};

// 解析一句话。now 显式传入而不是内部取 currentDateTime，
// 因为"明天九点"的结果依赖当前时刻，测试必须能固定时间才能断言。
// explicitIntent=true（D-92，/设提醒 命令）：用户已明确要建待办，不要求动作词，
// 裸 "明天九点 交周报" 也抽槽；默认 false 保持待办页 D-56 词表准入。
TodoIntent parseTodoIntent(const QString &text, const QDateTime &now,
                           bool explicitIntent = false);

// 解析单段时间文本（不含事由）。返回无效 QDateTime 表示解析不了。
// 对外暴露是为了让"反问后补槽"能复用同一套时间解析——用户回"明天九点"时
// 那句话里没有动作词，不能走完整 parseTodoIntent。
QDateTime parseTimeExpression(const QString &text, const QDateTime &now, QString *ambiguityOut = nullptr);

// 判断一段文本里是否含动作词（提醒/记得/别忘…）。
// 单独暴露：反问后的补充输入（"明天九点"）不该因缺动作词被当成闲聊丢掉。
bool hasTodoActionWord(const QString &text);

// 从"事由"文本里剥掉时间词与动作词，留下真正要做的事。
QString stripTimeAndAction(const QString &text);

} // namespace DeskMate

#endif // TODOINTENT_H