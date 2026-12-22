#ifndef TODOINTENTPARSER_H
#define TODOINTENTPARSER_H

#include "interfaces/ITextIntent.h"

namespace DeskMate {

// ITextIntent 的待办实现（T-1014 / D-124）：转调 integration/TodoIntent 纯函数层。
// 组合根创建并注入给需要「自然语言→待办槽位」的调用方；换解析器只换注入。
class TodoIntentParser : public ITextIntent
{
public:
    TextIntentResult parse(const QString &text, const QDateTime &now,
                           bool explicitIntent = false) override;
};

} // namespace DeskMate

#endif // TODOINTENTPARSER_H