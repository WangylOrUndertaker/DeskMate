#ifndef ITEXTINTENT_H
#define ITEXTINTENT_H

#include <QString>
#include <QDateTime>

namespace DeskMate {

// 文本意图解析器接口（T-1014 / D-124）：把「自然语言 → 槽位」这件事抽象成可替换接口。
// 当前唯一实现是 integration/TodoIntent（待办解析纯函数层）；后续若换解析器
// （如模型驱动/规则引擎），组合根换注入即可，conversation 不依赖具体实现。
struct TextIntentResult {
    enum Kind { Ignore, Ready, NeedTime, NeedTitle, Ambiguous };
    Kind kind = Ignore;
    QString title;
    QDateTime dueAt;
    QString timeText;
    QString actionText;
    QString ambiguity;
};

class ITextIntent
{
public:
    virtual ~ITextIntent() = default;
    virtual TextIntentResult parse(const QString &text, const QDateTime &now,
                                   bool explicitIntent = false) = 0;
};

} // namespace DeskMate

#endif // ITEXTINTENT_H