#include "TodoIntentParser.h"
#include "integration/TodoIntent.h"

namespace DeskMate {

TextIntentResult TodoIntentParser::parse(const QString &text, const QDateTime &now,
                                         bool explicitIntent)
{
    const TodoIntent t = parseTodoIntent(text, now, explicitIntent);
    TextIntentResult r;
    switch (t.kind) {
    case TodoIntentKind::Ready: r.kind = TextIntentResult::Ready; break;
    case TodoIntentKind::NeedTime: r.kind = TextIntentResult::NeedTime; break;
    case TodoIntentKind::NeedTitle: r.kind = TextIntentResult::NeedTitle; break;
    case TodoIntentKind::Ambiguous: r.kind = TextIntentResult::Ambiguous; break;
    default: r.kind = TextIntentResult::Ignore; break;
    }
    r.title = t.title;
    r.dueAt = t.dueAt;
    r.timeText = t.timeText;
    r.actionText = t.actionText;
    r.ambiguity = t.ambiguity;
    return r;
}

} // namespace DeskMate