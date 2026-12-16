#include "TodoAdapter.h"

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
                    if (days == 0)       when = QStringLiteral("今天 ");
                    else if (days == 1)  when = QStringLiteral("明天 ");
                    else if (days == 2)  when = QStringLiteral("后天 ");
                    else if (days < 0)   when = QStringLiteral("已逾期 ");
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
                // 待办页不是闲聊场景：按"没说时间"处理，不静默丢内容。
                if (hint) *hint = QStringLiteral("没看出什么时候提醒你，加个时间试试，比如「20分钟后」");
                return false;
            case TodoIntentKind::NeedTime:
                // 不再偷偷给 1 小时（历史 bug 正是这个默认值）。
                if (hint) *hint = QStringLiteral("还差个时间，试试「20分钟后」「明天九点」");
                return false;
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
