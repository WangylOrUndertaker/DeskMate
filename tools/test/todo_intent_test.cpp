// 待办解析层的独立验证程序（T-276）。
//
// 为什么单独编一个 exe 而不只写进 --selftest：
//   解析逻辑是纯函数，缺陷形态是"某句话抽错了槽"。写进 selftest 只能看到
//   整体 PASS/FAIL，抽错时得翻日志猜是哪条。这里逐条打印实际抽到的
//   (kind / title / dueAt)，错了立刻看得见。
//   验证通过后再把关键用例固化进 --selftest 做回归。
#include "features/todo/TodoIntent.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QString>

using namespace DeskMate;

static const char *kindName(TodoIntentKind k)
{
    switch (k) {
    case TodoIntentKind::Ignore:    return "Ignore(闲聊)";
    case TodoIntentKind::Ready:     return "Ready(可建)";
    case TodoIntentKind::NeedTime:  return "NeedTime(问时间)";
    case TodoIntentKind::NeedTitle: return "NeedTitle(问事由)";
    case TodoIntentKind::Ambiguous: return "Ambiguous(要确认)";
    }
    return "?";
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // 固定"现在"= 2026-12-14（周一）15:00，让所有相对时间可断言
    const QDateTime now(QDate(2026, 12, 14), QTime(15, 0));

    struct Case {
        const char *text;
        TodoIntentKind wantKind;
        const char *wantTitle;   // nullptr = 不检查
        const char *wantDue;     // nullptr = 不检查；格式 yyyy-MM-dd HH:mm
    };

    const Case cases[] = {
        // ---- Ready：两槽都齐 ----
        { "明天九点提醒我交周报",        TodoIntentKind::Ready, "交周报", "2026-12-15 09:00" },
        { "提醒我后天下午3点开会",        TodoIntentKind::Ready, "开会",   "2026-12-16 15:00" },
        { "今天晚上8点提醒我吃药",        TodoIntentKind::Ready, "吃药",   "2026-12-14 20:00" },
        { "12月25日上午10点提醒我送礼物", TodoIntentKind::Ready, "送礼物", "2026-12-25 10:00" },
        { "30分钟后提醒我关火",           TodoIntentKind::Ready, "关火",   nullptr },

        // ---- 相对时长单位必须区分开（T-925）----
        // 用户原话：「我说我1s后下班或者1分钟后下班，它显示都是一小时」。
        // 这三条按分钟粒度断言：1 分钟 = 15:01、1 小时 = 16:00、2 小时 = 17:00。
        // 若「分钟/小时」被串成同一个单位，下面必有一条挂。
        { "1分钟后提醒我下班",            TodoIntentKind::Ready, "下班",   "2026-12-14 15:01" },
        { "一分钟后提醒我下班",           TodoIntentKind::Ready, "下班",   "2026-12-14 15:01" },
        { "1小时后提醒我下班",            TodoIntentKind::Ready, "下班",   "2026-12-14 16:00" },
        { "2小时后提醒我下班",            TodoIntentKind::Ready, "下班",   "2026-12-14 17:00" },
        { "1秒后提醒我下班",              TodoIntentKind::Ready, "下班",   "2026-12-14 15:00" },
        { "1s后提醒我下班",               TodoIntentKind::Ready, "下班",   "2026-12-14 15:00" },

        // ---- NeedTime：有动作有事由，没时间 ----
        { "提醒我交周报",                TodoIntentKind::NeedTime, "交周报", nullptr },
        { "记得买牛奶",                  TodoIntentKind::NeedTime, "买牛奶", nullptr },

        // ---- NeedTitle：有时间有动作，没事由 ----
        { "明天九点提醒我",              TodoIntentKind::NeedTitle, nullptr, nullptr },

        // ---- Ambiguous：模糊时间必须反问 ----
        { "月底提醒我交房租",            TodoIntentKind::Ambiguous, nullptr, nullptr },

        // ---- T-942：原 4 条静默抽错，现在必须正确或反问（不许静默建错）----
        // 明早/今晚 已进相对日表，标题不再残留时间词
        { "明早九点叫我起来干活",        TodoIntentKind::Ready, "起来干活", "2026-12-15 09:00" },
        { "今晚八点提醒我打电话",        TodoIntentKind::Ready, "打电话",   "2026-12-14 20:00" },
        // 下周一 全形被周几正则吃住，标题不再残留「一」
        { "下周一提醒我交材料",          TodoIntentKind::Ready, "交材料",   "2026-12-21 09:00" },
        // 周期重复：本期不实现重复调度，必须反问（Ambiguous），不许静默建成一次性
        { "每个周一提醒我开周会",        TodoIntentKind::Ambiguous, nullptr, nullptr },
        { "每天提醒我喝水",              TodoIntentKind::Ambiguous, nullptr, nullptr },

        // ---- T-932 门禁：每个动作词必须有用例（漏加即红）----
        { "提醒一下明天九点交周报",      TodoIntentKind::Ready, "交周报", nullptr },
        { "别忘明天九点交周报",          TodoIntentKind::Ready, "交周报", nullptr },
        { "帮我记明天九点交周报",        TodoIntentKind::Ready, "交周报", nullptr },
        { "设个提醒明天九点交周报",      TodoIntentKind::Ready, "交周报", nullptr },
        { "设置提醒明天九点交周报",      TodoIntentKind::Ready, "交周报", nullptr },
        { "加个待办明天九点交周报",      TodoIntentKind::Ready, "交周报", nullptr },
        { "建个待办明天九点交周报",      TodoIntentKind::Ready, "交周报", nullptr },

        // ---- Ignore：闲聊/无关，绝不能触发 ----
        { "我今天好累",                  TodoIntentKind::Ignore, nullptr, nullptr },
        { "连接",                        TodoIntentKind::Ignore, nullptr, nullptr },
        { "我今天的任务好多",            TodoIntentKind::Ignore, nullptr, nullptr },
        { "这个安排挺好",                TodoIntentKind::Ignore, nullptr, nullptr },
        { "帮我把这段代码解释一下",      TodoIntentKind::Ignore, nullptr, nullptr },
        { "今天天气怎么样",              TodoIntentKind::Ignore, nullptr, nullptr },
    };

    int passed = 0, failed = 0;
    for (const auto &c : cases) {
        const TodoIntent r = parseTodoIntent(QString::fromUtf8(c.text), now);

        bool ok = (r.kind == c.wantKind);
        QString why;

        if (ok && c.wantTitle && r.title != QString::fromUtf8(c.wantTitle)) {
            ok = false;
            why = QStringLiteral("title 期望「%1」实际「%2」")
                      .arg(QString::fromUtf8(c.wantTitle), r.title);
        }
        if (ok && c.wantDue) {
            const QString got = r.dueAt.isValid()
                ? r.dueAt.toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QStringLiteral("(无效)");
            if (got != QString::fromUtf8(c.wantDue)) {
                ok = false;
                why = QStringLiteral("dueAt 期望 %1 实际 %2")
                          .arg(QString::fromUtf8(c.wantDue), got);
            }
        }

        if (ok) {
            ++passed;
        } else {
            ++failed;
        }

        const QString dueStr = r.dueAt.isValid()
            ? r.dueAt.toString(QStringLiteral("MM-dd HH:mm")) : QStringLiteral("-");
        qInfo().noquote()
            << (ok ? "PASS" : "FAIL")
            << QString::fromUtf8(c.text)
            << "→" << kindName(r.kind)
            << "title=[" << r.title << "]"
            << "due=[" << dueStr << "]"
            << (r.ambiguity.isEmpty() ? QString() : "ambiguity=[" + r.ambiguity + "]")
            << (why.isEmpty() ? QString() : "  ← " + why);
    }

    qInfo().noquote() << QStringLiteral("\n合计 %1 条：PASS %2 / FAIL %3")
                             .arg(passed + failed).arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}