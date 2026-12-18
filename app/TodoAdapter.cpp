#include "TodoAdapter.h"
#include "interfaces/TextBridge.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QVariantList>
#include <QVariantMap>

#include "core/AppCore.h"
#include "core/AppShell.h"
#include "features/todo/TodoExtension.h"
#include "features/todo/TodoIntent.h"

namespace DeskMate {

// 待办适配：能力层只经命令通道对外，没有 Q_PROPERTY。
// 在外壳这一层做形状转换，不改能力层的接口形态（理由见 AppShell.h）。
// T-947：整段从 main.cpp 原样迁出（逻辑零改动），main 收敛为纯装配。
void attachTodoAdapter(AppCore &core, AppShell *shell)
{
    TodoExtension *todo = core.todo();
    if (!todo)
        return;

    shell->setTodoSource(
        [todo]() -> QVariantList {
            // listJson 已排好序，但 dueAt 是**原始 ISO 字符串**。
            // 在这里转成人话：今天/明天/后天 + 时分，其余显示月日。
            // 判断放在适配层而不是 QML：日期语义属于展示逻辑，
            // QML 里做会让每个视图各写一遍、且时区处理容易错。
            QVariantList out;
            const QJsonArray arr = todo->listJson();
            const QDateTime now = QDateTime::currentDateTime();
            for (const QJsonValue &v : arr) {
                QVariantMap m = v.toObject().toVariantMap();
                const QDateTime due = QDateTime::fromString(
                    m.value(QStringLiteral("dueAt")).toString(), Qt::ISODate);
                if (due.isValid()) {
                    const int days = now.date().daysTo(due.date());
                    QString when;
                    if (days == 0)       when = TextBridge::t("#000442") + QStringLiteral(" ");
                    else if (days == 1)  when = TextBridge::t("#000443") + QStringLiteral(" ");
                    else if (days == 2)  when = TextBridge::t("#000444") + QStringLiteral(" ");
                    else if (days < 0)   when = TextBridge::t("#000445") + QStringLiteral(" ");
                    else                 when = QStringLiteral("%1月%2日 ")
                             .arg(due.date().month()).arg(due.date().day());
                    m.insert(QStringLiteral("dueText"),
                             when + due.time().toString(QStringLiteral("HH:mm")));
                    // overdue 单独给布尔：QML 不该靠字符串前缀判断逾期
                    //（脆弱的隐式契约——改一次文案就静默失效）。
                    m.insert(QStringLiteral("overdue"), days < 0);
                } else {
                    m.insert(QStringLiteral("dueText"), QString());
                }
                out.append(m);
            }
            return out;
        },
        [todo](const QString &title, const QDateTime &dueAt) -> QString {
            return todo->add(title, dueAt);
        },
        [todo](const QString &id) -> bool { return todo->complete(id); },
        [todo](const QString &id) -> bool { return todo->remove(id); },
        // T-925/T-926：自然语言→(事由, 时间)。走与聊天完全相同的 parseTodoIntent，
        // 避免两处各写一套正则导致"对话里对、待办页不对"。
        [](const QString &raw, QString *title, QDateTime *dueAt, QString *hint) -> bool {
            const TodoIntent r = parseTodoIntent(raw, QDateTime::currentDateTime());
            switch (r.kind) {
            case TodoIntentKind::Ready:
                if (title) *title = r.title;
                if (dueAt) *dueAt = r.dueAt;
                if (hint) hint->clear();
                return true;
            case TodoIntentKind::Ignore:
                // ── T-970：待办页里"忽略"是错的，但**不能把时间也丢掉** ────
                // 用户原话：「添加代办不一定需要时间限制，有时间就写时间，
                // 没有时间就不管它」。
                //
                // 为什么这里需要额外解析，而不是直接用 r：
                // parseTodoIntent 在**判断时间之前**就有
                //     if (!hasAction) return out;      // TodoIntent.cpp:410
                // 也就是"没有动作词（提醒/记得/待办…）"→ 直接 Ignore，
                // 连时间都没解析过。而待办页的输入框本身就是建待办意图，
                // 用户不会再说一遍"提醒我"。
                //
                // ⚠ 这里踩过一个严重错误，记下来：
                //   第一版把 Ignore 直接当"无期限待办"，标题=原文、时间=空。
                //   结果**「明天九点交周报」也被存成无期限**——比原来的 bug 更糟：
                //   用户明确说了时间，时间却消失了，而且界面上看不出来
                //   （只是 dueText 变成"无期限"）。
                //   这就是"放开一个限制"时最容易犯的错：把"不该拦"
                //   错做成"该留的信息也不留"。
                //
                // 正确做法：Ignore 时**自己再解析一次时间**，
                // 抽到就带上，抽不到才是无期限。
                {
                    // 第一件事：重复提醒（每天/每周…）不支持，必须反问。
                    // 这原本由 parseTodoIntent 内部判断，但它在 hasAction
                    // 检查**之后**，所以「每天早上跑步」这种没有动作词的输入
                    // 走不到那里，会静默变成一条无期限待办——
                    // 用户以为"每天都提醒"，实际一条都不会响。
                    {
                        const TodoIntent again = parseTodoIntent(
                            QStringLiteral("提醒我") + raw, QDateTime::currentDateTime());
                        if (again.kind == TodoIntentKind::Ambiguous
                                && !again.ambiguity.isEmpty()) {
                            // 提示里要出现**用户原话**，不是拼接后的串
                            // （否则会说"「提醒我每天早上跑步」是重复提醒吗"，
                            //  把内部拼接泄漏给用户）。
                            QString msg = again.ambiguity;
                            msg.replace(QStringLiteral("提醒我") + raw, raw);
                            if (hint) *hint = msg;
                            return false;
                        }
                    }

                    QString amb;
                    const QDateTime due =
                        parseTimeExpression(raw, QDateTime::currentDateTime(), &amb);
                    // 时间有歧义（听不懂的说法）→ 老实反问，不猜。
                    // 静默建成无期限会让用户以为"时间被吃了"。
                    if (!amb.isEmpty()) {
                        if (hint) *hint = amb;
                        return false;
                    }
                    // 有解析结果就带上；标题去掉时间片段，避免"明天九点交周报"
                    // 这种标题里还写着时间（列表里会重复显示）。
                    if (due.isValid()) {
                        const QString cleaned = stripTimeAndAction(raw).trimmed();
                        if (title) *title = cleaned.isEmpty() ? raw : cleaned;
                        if (dueAt) *dueAt = due;
                    } else {
                        // 真的没提时间 → 无期限，标题就是原文
                        if (title) *title = raw;
                        if (dueAt) *dueAt = QDateTime();
                    }
                    if (hint) hint->clear();
                    return true;
                }
            case TodoIntentKind::NeedTime:
                // ── T-970：没有时间也不再拦 ─────────────────────────────
                // 用户原话：「添加代办不一定需要时间限制，有时间就写时间，
                // 没有时间就不管它」。
                //
                // 这里原来返回 false + "还差个时间"，用户就被卡住了：
                // 想记「整理发票」这种没有截止时间的事，在待办页**根本建不了**。
                //
                // 现在：NeedTime 意味着"事由拿到了、时间是空的"——这是
                // **合法的无期限待办**，交回 true 并把 dueAt 留成无效值
                // （TodoExtension::add 已支持无效 dueAt = 无期限）。
                // 判据用 r.title 而不是原文：原文里可能带着"提醒我"之类的词，
                // 标题该是抽干净的那一份。
                if (title) *title = r.title;
                if (dueAt) *dueAt = QDateTime();     // 无期限
                if (hint) hint->clear();
                return true;
            case TodoIntentKind::NeedTitle:
                if (hint) *hint = QStringLiteral("还差个事由，告诉我要提醒你做什么");
                return false;
            case TodoIntentKind::Ambiguous:
                if (hint) *hint = r.ambiguity.isEmpty()
                                      ? QStringLiteral("时间不太确定，能说得更具体吗？")
                                      : r.ambiguity;
                return false;
            }
            return false;
        });

    // T-288：提醒气泡上的「完成」必须真的处理待办（T-281 的判据）。
    // 与 setTodoSource 的 completeFn 是两个入口（列表勾选 vs 气泡按钮），
    // 都指向 todo->complete，不能省成一条。
    shell->setReminderCompleteHandler(
        [todo](const QString &id) { todo->complete(id); });
}

} // namespace DeskMate
