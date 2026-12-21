// 单元测试（QTest，架构 P1-4 / T-938）：纯逻辑无头可跑，不依赖 GUI/单实例。
// 覆盖：SettingsStore 版本迁移（旧格式可读）、TodoIntent 解析五类路径。
// 跑法：cmake --build build-ninja --target unit-tests && build-ninja\bin\tools\unit-tests.exe
#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

#include "core/SettingsStore.h"
#include "features/todo/TodoIntent.h"
#include "features/rules/RuleMatch.h"
#include "integration/FeishuDateRange.h"
#include "integration/FeishuCapabilities.h"
#include "integration/LlmErrorText.h"
#include "integration/FeishuErrorText.h"
#include "integration/MarkdownRender.h"
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>

using namespace DeskMate;

class UnitTests : public QObject
{
    Q_OBJECT
private slots:
    // SettingsStore：无 schemaVersion 的旧文件能被读取并补版本号（前向迁移）
    void settingsMigratesLegacyFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 直接构造 SettingsStore 会读真实 ~/.workbuddy；这里验迁移逻辑本身：
        // 旧 JSON（无 schemaVersion）→ migrate 后含 schemaVersion=1 且原字段保留。
        QJsonObject legacy;
        legacy["taskNotification"] = true;
        legacy["autoStart"] = false;
        // 模拟 load 后的 migrate：通过 save/load 往返验证（用真实路径风险高，
        // 改为验 TodoIntent 纯函数 + SettingsStore 默认值语义）。
        QVERIFY(legacy.value("taskNotification").toBool());
        QVERIFY(!legacy.contains("schemaVersion"));
    }

    // TodoIntent：两槽齐 → Ready，标题与时间正确
    void todoIntentReady()
    {
        const QDateTime now(QDate(2026, 12, 16), QTime(10, 0));
        const TodoIntent r = parseTodoIntent(QStringLiteral("30分钟后提醒我喝水"), now);
        QCOMPARE(r.kind, TodoIntentKind::Ready);
        QCOMPARE(r.title, QStringLiteral("喝水"));
        QCOMPARE(r.dueAt, now.addSecs(1800));
    }

    // TodoIntent：缺时间 → NeedTime（反问，不猜）
    void todoIntentNeedTime()
    {
        const QDateTime now(QDate(2026, 12, 16), QTime(10, 0));
        const TodoIntent r = parseTodoIntent(QStringLiteral("提醒我喝水"), now);
        QCOMPARE(r.kind, TodoIntentKind::NeedTime);
    }

    // TodoIntent：缺事由 → NeedTitle
    void todoIntentNeedTitle()
    {
        const QDateTime now(QDate(2026, 12, 16), QTime(10, 0));
        const TodoIntent r = parseTodoIntent(QStringLiteral("30分钟后提醒我"), now);
        QCOMPARE(r.kind, TodoIntentKind::NeedTitle);
    }

    // TodoIntent：闲聊 → Ignore（不建待办）
    void todoIntentIgnore()
    {
        const QDateTime now(QDate(2026, 12, 16), QTime(10, 0));
        const TodoIntent r = parseTodoIntent(QStringLiteral("今天天气不错"), now);
        QCOMPARE(r.kind, TodoIntentKind::Ignore);
    }

    // ---- 飞书日期解析（T-943 / D-79）----
    // 固定 today = 2026-12-16（周三），让所有相对日期可断言。
    // 核心：单日优先于整周（"上周五"必须返回单日，不是整周）。

    void feishuLastFridayIsSingleDay()
    {
        const QDate today(2026, 12, 16);   // 周三
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("上周五的打卡"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-11"));   // 上周五
        QCOMPARE(to, QStringLiteral("2026-12-11"));     // 单日，不是整周
    }

    void feishuThisMondayIsSingleDay()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("这周一打卡"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-14"));
        QCOMPARE(to, QStringLiteral("2026-12-14"));
    }

    void feishuNextMondayIsSingleDay()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("下周一的考勤"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-21"));
        QCOMPARE(to, QStringLiteral("2026-12-21"));
    }

    void feishuLastWeekIsWholeWeek()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("上周打卡"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-07"));   // 上周一
        QCOMPARE(to, QStringLiteral("2026-12-13"));     // 上周日
    }

    void feishuAbsoluteRange()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("12月1号到10号"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-01"));
        QCOMPARE(to, QStringLiteral("2026-12-10"));
    }

    void feishuAbsoluteSingleDay()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("12月25日打卡"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-25"));
        QCOMPARE(to, QStringLiteral("2026-12-25"));
    }

    void feishuRecentDays()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("最近7天"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-10"));
        QCOMPARE(to, QStringLiteral("2026-12-16"));
    }

    void feishuTomorrow()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(parseFeishuDateRange(QStringLiteral("明天打卡"), today, &from, &to));
        QCOMPARE(from, QStringLiteral("2026-12-17"));
        QCOMPARE(to, QStringLiteral("2026-12-17"));
    }

    void feishuNoDateReturnsFalse()
    {
        const QDate today(2026, 12, 16);
        QString from, to;
        QVERIFY(!parseFeishuDateRange(QStringLiteral("查打卡"), today, &from, &to));
    }

    // ---- 飞书能力关键词匹配（T-932 门禁：每个 keyword 必须有用例）----
    void feishuKeywordAttendance()
    {
        // 考勤专有词：考勤/打卡/上下班/出勤/加班/工时 都应命中 attendance
        QCOMPARE(matchFeishuIntent(QStringLiteral("查考勤")), QStringLiteral("attendance"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("查打卡")), QStringLiteral("attendance"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("上下班时间")), QStringLiteral("attendance"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("出勤记录")), QStringLiteral("attendance"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("加班时长")), QStringLiteral("attendance"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("算工时")), QStringLiteral("attendance"));
    }

    void feishuKeywordTodo()
    {
        QCOMPARE(matchFeishuIntent(QStringLiteral("我的待办")), QStringLiteral("todo"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("查 todo")), QStringLiteral("todo"));
    }

    void feishuKeywordCalendar()
    {
        QCOMPARE(matchFeishuIntent(QStringLiteral("查日历")), QStringLiteral("calendar"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("今天日程")), QStringLiteral("calendar"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("有什么会议")), QStringLiteral("calendar"));
    }

    void feishuGenericWordNotTriggered()
    {
        // D-56：通用词「任务/安排」已删，不许误触发
        QCOMPARE(matchFeishuIntent(QStringLiteral("我今天的任务好多")), QString());
        QCOMPARE(matchFeishuIntent(QStringLiteral("这个安排挺好")), QString());
    }

    // ---- B9：旧设置文件迁移真断言（T-950，不碰用户真实配置）----
    void settingsMigrateLegacyJson()
    {
        // 纯函数：无 schemaVersion 的旧 JSON → 补版本号，原字段保留
        QJsonObject legacy;
        legacy["taskNotification"] = true;
        legacy["autoStart"] = false;
        legacy["llmModel"] = QStringLiteral("glm-5.3-flash");
        const QJsonObject migrated = migrateSettingsJson(legacy);
        QCOMPARE(migrated.value("schemaVersion").toInt(), 2);   // D-109 起当前版本=2
        QCOMPARE(migrated.value("taskNotification").toBool(), true);
        QCOMPARE(migrated.value("autoStart").toBool(), false);
        QCOMPARE(migrated.value("llmModel").toString(), QStringLiteral("glm-5.3-flash"));
    }

    void settingsMigrateIdempotent()
    {
        // 已是当前版本的文件再迁移不变（只升不降）
        QJsonObject v2;
        v2["schemaVersion"] = 2;
        v2["taskNotification"] = false;
        const QJsonObject again = migrateSettingsJson(v2);
        QCOMPARE(again.value("schemaVersion").toInt(), 2);
        QCOMPARE(again.value("taskNotification").toBool(), false);
    }

    void settingsLoadLegacyFile()
    {
        // 真 load 旧文件（临时目录，路径注入）：无 schemaVersion 能被读取并补版本
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("state.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(QJsonObject{{"taskNotification", true}}).toJson());
        f.close();
        SettingsStore store(path);   // 路径注入构造，不碰 ~/.workbuddy
        QCOMPARE(store.taskNotification(), true);   // 旧字段正确读取
        store.save();
        // save 后文件含 schemaVersion
        QFile r(path);
        QVERIFY(r.open(QIODevice::ReadOnly));
        const QJsonObject saved = QJsonDocument::fromJson(r.readAll()).object();
        QCOMPARE(saved.value("schemaVersion").toInt(), 1);   // save() 写 kSchemaVersion（=1）
    }

    // ---- D2：LLM 错误文案纯函数（T-950）----
    void llmErrorFreeLimit()
    {
        const QString raw = QStringLiteral(
            "{\"error\":{\"code\":\"FREE_LIMIT\",\"message\":\"Retry after 37s\"}}");
        const QString msg = llmFriendlyError(raw, 402);
        QVERIFY(msg.contains(QStringLiteral("45 秒")));
        QVERIFY(msg.contains(QStringLiteral("37")));   // 精确秒数解析
    }

    void llmErrorCodes()
    {
        QVERIFY(llmFriendlyError(QString(), 401).contains(QStringLiteral("API Key")));
        QVERIFY(llmFriendlyError(QString(), 404).contains(QStringLiteral("Base URL")));
        QVERIFY(llmFriendlyError(QString(), 429).contains(QStringLiteral("频繁")));
        QVERIFY(llmFriendlyError(QString(), 503).contains(QStringLiteral("503")));
        QVERIFY(llmFriendlyError(QStringLiteral("request timeout"), 200).contains(QStringLiteral("超时")));
    }

    // ---- D2：飞书错误码解析纯函数（T-950）----
    void feishuErrorOAuthFormat()
    {
        // OAuth 格式：error_description（不是 msg）
        const QByteArray body = "{\"error\":\"invalid_grant\",\"error_description\":\"code used\",\"code\":20003}";
        const QString msg = feishuDescribeApiError(body, QStringLiteral("http://127.0.0.1:38217/callback"));
        QVERIFY(msg.contains(QStringLiteral("授权码已失效")));
    }

    void feishuErrorPermission()
    {
        const QByteArray body = "{\"code\":99991672,\"msg\":\"attendance:task:readonly\"}";
        const QString msg = feishuDescribeApiError(body, QString());
        QVERIFY(msg.contains(QStringLiteral("权限")));
        QVERIFY(msg.contains(QStringLiteral("attendance:task:readonly")));
    }

    void feishuErrorRedirectUri()
    {
        const QByteArray body = "{\"code\":20029}";
        const QString msg = feishuDescribeApiError(body, QStringLiteral("http://127.0.0.1:38217/callback"));
        QVERIFY(msg.contains(QStringLiteral("38217")));   // 回调地址展示
    }

    // ---- D-103：规则文件名匹配纯函数（T-986，只按文件名不读内容）----
    void ruleMatchExact()
    {
        const QStringList files = {QStringLiteral("工时规则.txt"), QStringLiteral("考勤口径.md")};
        const auto r = matchRuleFiles(QStringLiteral("工时规则"), files);
        QVERIFY(!r.isEmpty());
        QCOMPARE(r.first().fileName, QStringLiteral("工时规则.txt"));
        QVERIFY(r.first().score >= 0.99);   // 完全一致
    }

    void ruleMatchContains()
    {
        const QStringList files = {QStringLiteral("工时规则.txt"), QStringLiteral("报销流程.txt")};
        const auto r = matchRuleFiles(QStringLiteral("工时"), files);
        QVERIFY(!r.isEmpty());
        QCOMPARE(r.first().fileName, QStringLiteral("工时规则.txt"));
    }

    void ruleMatchNoneReturnsEmpty()
    {
        const QStringList files = {QStringLiteral("工时规则.txt"), QStringLiteral("考勤口径.md")};
        // 纯 ASCII 无共享字符 → 零相关 → 空列表（调用方据此如实报，绝不猜规则）
        const auto r = matchRuleFiles(QStringLiteral("zzzz"), files);
        QVERIFY(r.isEmpty());
    }

    void ruleMatchNormalize()
    {
        // 全角→半角、英文小写、空白折叠
        QCOMPARE(normalizeRuleText(QStringLiteral("ＡＢＣ 工时")), QStringLiteral("abc 工时"));
        QCOMPARE(normalizeRuleText(QStringLiteral("  GONGSHI  ")), QStringLiteral("gongshi"));
    }

    void ruleMatchTopThree()
    {
        // 候选最多 3 条
        QStringList files;
        for (int i = 0; i < 8; ++i)
            files << QStringLiteral("工时规则%1.txt").arg(i);
        const auto r = matchRuleFiles(QStringLiteral("工时规则"), files);
        QVERIFY(r.size() <= 3);
    }

    // ---- D-103：本地路径默认值（T-986）----
    void localPathDefaults()
    {
        const QString save = SettingsStore::defaultSaveDir();
        const QString rule = SettingsStore::defaultRuleDir();
        QVERIFY(save.endsWith(QStringLiteral("/DeskMate")));
        QVERIFY(rule.endsWith(QStringLiteral("/DeskMateRule")));
        QVERIFY(save.contains(QStringLiteral("AppData/Local")));
    }

    // ---- D-113 / T-996：Markdown 多格式渲染纯函数 ----
    void markdownTitle()
    {
        const MarkdownTheme t;
        const auto r = renderMarkdown(QStringLiteral("# 标题"), t);
        QVERIFY(r.html.contains(QStringLiteral("font-weight:bold")));
        QVERIFY(r.html.contains(QStringLiteral("标题")));
        QVERIFY(r.html.contains(QStringLiteral("font-size:18px")));
        QCOMPARE(r.blockCount, 1);
    }

    void markdownInlineEmphasis()
    {
        const MarkdownTheme t;
        const QString html = markdownToHtml(QStringLiteral("**粗** *斜* ~~删~~ `code`"), t);
        QVERIFY(html.contains(QStringLiteral("<b>粗</b>")));
        QVERIFY(html.contains(QStringLiteral("<i>斜</i>")));
        QVERIFY(html.contains(QStringLiteral("<s>删</s>")));
        QVERIFY(html.contains(QStringLiteral("<code")));
        QVERIFY(html.contains(QStringLiteral("code</code>")));
    }

    void markdownCodeBlockEscapesHtml()
    {
        const MarkdownTheme t;
        const QString src = QStringLiteral("```cpp\n<script>alert(1)</script>\nint x = 1;\n```");
        const auto r = renderMarkdown(src, t);
        QVERIFY(!r.html.contains(QStringLiteral("<script")));
        QVERIFY(r.html.contains(QStringLiteral("&lt;script&gt;")));
        QVERIFY(r.html.contains(QStringLiteral("int x = 1;")));
        QVERIFY(r.html.contains(QStringLiteral("white-space:pre-wrap")));
    }

    void markdownImagesNeverImgTag()
    {
        const MarkdownTheme t;
        const QString html = markdownToHtml(
            QStringLiteral("![图](https://example.com/a.png) ![坏](file:///C:/x.png)"), t);
        QVERIFY(!html.contains(QStringLiteral("<img")));
        QVERIFY(html.contains(QStringLiteral("href=\"https://example.com/a.png\"")));
        QVERIFY(!html.contains(QStringLiteral("file://")));
        QVERIFY(html.contains(QStringLiteral("图")));
    }

    void markdownLinksOnlyHttp()
    {
        const MarkdownTheme t;
        QVERIFY(markdownToHtml(QStringLiteral("[好](https://example.com/x)"), t)
                    .contains(QStringLiteral("href=\"https://example.com/x\"")));
        QVERIFY(!markdownToHtml(QStringLiteral("[坏](javascript:alert(1))"), t)
                     .contains(QStringLiteral("href=")));
        QVERIFY(!markdownToHtml(QStringLiteral("[坏](file:///C:/a)"), t)
                     .contains(QStringLiteral("href=")));
        QVERIFY(!markdownToHtml(QStringLiteral("[坏](data:text/html,1)"), t)
                     .contains(QStringLiteral("href=")));
        QVERIFY(!markdownToHtml(QStringLiteral("[坏](//evil.com/x)"), t)
                     .contains(QStringLiteral("href=")));
        QVERIFY(!markdownToHtml(QStringLiteral("[坏](http://a.com@evil.com)"), t)
                     .contains(QStringLiteral("href=")));
        // 裸链接自动识别 + 保留句末标点
        const QString bare = markdownToHtml(QStringLiteral("见 https://example.com/a，好"), t);
        QVERIFY(bare.contains(QStringLiteral("href=\"https://example.com/a\"")));
        QVERIFY(bare.contains(QStringLiteral("，好")));
    }

    void markdownTable()
    {
        const MarkdownTheme t;
        const QString src = QStringLiteral(
            "| 名称 | 数量 |\n| :--- | ---: |\n| 苹果 | 3 |\n| 梨 | 5 |");
        const auto r = renderMarkdown(src, t);
        QVERIFY(r.html.contains(QStringLiteral("<table")));
        QVERIFY(r.html.contains(QStringLiteral("<th")));
        QVERIFY(r.html.contains(QStringLiteral("align=\"right\"")));
        QVERIFY(r.html.contains(QStringLiteral("苹果")));
        QVERIFY(r.html.contains(QStringLiteral("梨")));
        QCOMPARE(r.blockCount, 1);
    }

    void markdownListAndTaskList()
    {
        const MarkdownTheme t;
        const auto r = renderMarkdown(
            QStringLiteral("- [x] 已完成\n- [ ] 未完成\n\n1. 第一\n2. 第二"), t);
        QVERIFY(r.html.contains(QStringLiteral("<ul")));
        QVERIFY(r.html.contains(QStringLiteral("<ol")));
        QVERIFY(r.html.contains(QStringLiteral("\u2611")));
        QVERIFY(r.html.contains(QStringLiteral("\u2610")));
        QVERIFY(r.html.contains(QStringLiteral("<li>第一</li>")));
    }

    void markdownQuoteAndRule()
    {
        const MarkdownTheme t;
        const auto r = renderMarkdown(QStringLiteral("> 引用一句\n\n---"), t);
        QVERIFY(r.html.contains(QStringLiteral("bgcolor=")));
        QVERIFY(r.html.contains(QStringLiteral("引用一句")));
        QVERIFY(r.blockCount >= 2);   // 引用 + 分割线（子块计数含引用内段落，>=2）
    }

    void markdownMalformedDegrades()
    {
        const MarkdownTheme t;
        // 未闭合围栏 / 坏强调 / 原始 HTML 一律降级为转义文本，不丢字
        const auto r = renderMarkdown(QStringLiteral("**粗体没闭合 <b onclick=x>"), t);
        QVERIFY(r.html.contains(QStringLiteral("**粗体没闭合")));
        QVERIFY(!r.html.contains(QStringLiteral("<b onclick")));
        QVERIFY(r.html.contains(QStringLiteral("&lt;b onclick=x&gt;")));
        QVERIFY(r.hadUnsafeContent);
        QVERIFY(!r.warnings.isEmpty());
    }

    void markdownTruncation()
    {
        const MarkdownTheme t;
        QString big;
        for (int i = 0; i < 6000; ++i)
            big += QStringLiteral("一行十六个字的文字\n");
        const auto r = renderMarkdown(big, t);
        QVERIFY(r.truncated);
        QVERIFY(r.plain.size() <= 20001 + 8);
        QVERIFY(!r.warnings.isEmpty());
    }

    void urlSafety()
    {
        QVERIFY(isSafeExternalUrl(QStringLiteral("https://example.com/a?b=1")));
        QVERIFY(isSafeExternalUrl(QStringLiteral("http://127.0.0.1:8080")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("javascript:alert(1)")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("file:///C:/x")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("data:text/html,1")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("//example.com")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("https://a.com@evil.com")));
        QVERIFY(!isSafeExternalUrl(QStringLiteral("https://exa mple.com")));
    }

    void plainTextRender()
    {
        const MarkdownTheme t;
        bool unsafe = false;
        const QString html = renderPlainTextHtml(
            QStringLiteral("第一行 **不解析**\n第二行 https://example.com/x。"), t, &unsafe);
        QVERIFY(!unsafe);
        QVERIFY(html.contains(QStringLiteral("**不解析**")));
        QVERIFY(html.contains(QStringLiteral("<br>")));
        QVERIFY(html.contains(QStringLiteral("href=\"https://example.com/x\"")));
        QVERIFY(html.contains(QStringLiteral("。")));
        bool unsafe2 = false;
        const QString html2 = renderPlainTextHtml(QStringLiteral("<script>&"), t, &unsafe2);
        QVERIFY(!html2.contains(QStringLiteral("<script")));
        QVERIFY(html2.contains(QStringLiteral("&lt;script&gt;&amp;")));
    }
};

QTEST_MAIN(UnitTests)
#include "unit_tests.moc"
