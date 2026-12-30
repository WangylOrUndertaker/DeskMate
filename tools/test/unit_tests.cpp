// 单元测试（QTest，架构 P1-4 / T-938）：纯逻辑无头可跑，不依赖 GUI/单实例。
// 覆盖：SettingsStore 版本迁移（旧格式可读）、TodoIntent 解析五类路径。
// 跑法：cmake --build build-ninja --target unit-tests && build-ninja\bin\tools\unit-tests.exe
#include <QtTest>
#include <QAtomicInt>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

#include "core/SettingsStore.h"
#include "platform/DataPaths.h"
#include "core/SiteTemplateDoc.h"
#include "core/IntentResolver.h"
#include "integration/TodoIntent.h"
#include "features/rules/RuleMatch.h"
#include "integration/FeishuDateRange.h"
#include "integration/FeishuCapabilities.h"
#include "integration/LlmErrorText.h"
#include "integration/FeishuErrorText.h"
#include "integration/MarkdownRender.h"
#include "integration/SiteSearchFormat.h"
#include "integration/ConversationFormat.h"
#include "integration/ContextBudget.h"
#include "integration/DocumentText.h"
#include "integration/FeishuDocSearch.h"
#include "interfaces/TextCatalog.h"
#include "features/conversation/ToolLoopController.h"
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>

using namespace DeskMate;

// ---- T-1035 / D-140：文档抽取与飞书云文档搜索的单测辅助 ----
namespace {

void appendLE16(QByteArray *b, int v)
{
    b->append(char(v & 0xff));
    b->append(char((v >> 8) & 0xff));
}

void appendLE32(QByteArray *b, int v)
{
    b->append(char(v & 0xff));
    b->append(char((v >> 8) & 0xff));
    b->append(char((v >> 16) & 0xff));
    b->append(char((v >> 24) & 0xff));
}

// 拼一个最小 ZIP（CRC 不校验，method 0=stored / 8=deflate 用 qCompress 去 zlib 包装）
QByteArray makeZip(const QVector<QPair<QString, QByteArray>> &files, int method = 0)
{
    QByteArray out;
    QByteArray central;
    for (const auto &f : files) {
        const QByteArray name = f.first.toUtf8();
        QByteArray payload = f.second;
        if (method == 8) {
            const QByteArray z = qCompress(f.second, 9);
            payload = z.mid(6, z.size() - 10);   // 去 4 字节长度 + 2 字节 zlib 头 + 4 字节 adler
        }
        const int localOff = out.size();
        out.append("\x50\x4b\x03\x04", 4);
        appendLE16(&out, 20); appendLE16(&out, 0); appendLE16(&out, method);
        appendLE16(&out, 0); appendLE16(&out, 0);
        appendLE32(&out, 0);
        appendLE32(&out, payload.size());
        appendLE32(&out, f.second.size());
        appendLE16(&out, name.size()); appendLE16(&out, 0);
        out.append(name);
        out.append(payload);

        central.append("\x50\x4b\x01\x02", 4);
        appendLE16(&central, 20); appendLE16(&central, 20);
        appendLE16(&central, 0); appendLE16(&central, method);
        appendLE16(&central, 0); appendLE16(&central, 0);
        appendLE32(&central, 0);
        appendLE32(&central, payload.size());
        appendLE32(&central, f.second.size());
        appendLE16(&central, name.size());
        appendLE16(&central, 0); appendLE16(&central, 0);
        appendLE16(&central, 0); appendLE16(&central, 0);
        appendLE32(&central, 0);
        appendLE32(&central, localOff);
        central.append(name);
    }
    const int cdOff = out.size();
    out.append(central);
    out.append("\x50\x4b\x05\x06", 4);
    appendLE16(&out, 0); appendLE16(&out, 0);
    appendLE16(&out, files.size()); appendLE16(&out, files.size());
    appendLE32(&out, central.size());
    appendLE32(&out, cdOff);
    appendLE16(&out, 0);
    return out;
}

// qCompress 输出（4 字节长度 + zlib 流）→ 裸 deflate
QByteArray rawDeflate(const QByteArray &data)
{
    const QByteArray z = qCompress(data, 9);
    return z.mid(6, z.size() - 10);
}

QByteArray makeDocx(const QByteArray &docXml, int method = 0)
{
    return makeZip({{QStringLiteral("word/document.xml"), docXml}}, method);
}

} // namespace

class UnitTests : public QObject
{
    Q_OBJECT
private slots:
    void settingsMigratesLegacyFile()
    {
        QJsonObject legacy;
        legacy["taskNotification"] = true;
        legacy["autoStart"] = false;
        legacy["webApiTemplates"] = QJsonObject{{"https://Ex.COM/", "tpl"}};
        legacy["webSearchTemplates"] = QJsonObject{{"Ex.COM", "s"}};
        legacy["userFilesDir"] = QStringLiteral("D:/old_user_files");
        const QJsonObject m = migrateSettingsJson(legacy);
        QCOMPARE(m.value("schemaVersion").toInt(), 5);
        QCOMPARE(m.value("taskNotification").toBool(), true);
        QCOMPARE(m.value("autoStart").toBool(), false);
        QVERIFY(!m.contains("webApiTemplates"));
        QVERIFY(!m.contains("webSearchTemplates"));
        QVERIFY(!m.contains("userFilesDir"));   // v5 清废除的可配置用户文件目录键
        const QJsonObject again = migrateSettingsJson(m);
        QCOMPARE(again.value("schemaVersion").toInt(), 5);
        QCOMPARE(again.value("taskNotification").toBool(), true);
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

    // T-1035：云文档/知识库搜索能力的关键词覆盖（门禁要求每个 keyword 有用例）
    void feishuKeywordDocSearch()
    {
        QCOMPARE(matchFeishuIntent(QStringLiteral("搜一下云文档 季度总结")), QStringLiteral("docsearch"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("在知识库找报销制度")), QStringLiteral("docsearch"));
        QCOMPARE(matchFeishuIntent(QStringLiteral("查飞书文档 出差规范")), QStringLiteral("docsearch"));
        // D-56：通用词「文档」不能单独触发
        QCOMPARE(matchFeishuIntent(QStringLiteral("这个文档怎么写")), QString());
        // 能力表里有 docsearch，且权限码正确
        const FeishuCapability *cap = findFeishuCapability(QStringLiteral("docsearch"));
        QVERIFY(cap != nullptr);
        QCOMPARE(cap->scopes, QStringList{QStringLiteral("search:docs:read")});
        QVERIFY(cap->keywords.contains(QStringLiteral("云文档")));
        QVERIFY(cap->keywords.contains(QStringLiteral("知识库")));
        QVERIFY(cap->keywords.contains(QStringLiteral("飞书文档")));
    }

    // ---- T-1035 / D-140：文档正文抽取（docx/xlsx/pptx/pdf）----
    void docInflateRaw()
    {
        // python: zlib.compressobj(9, DEFLATED, -15) 对 48 字节文本生成的裸 deflate 样本
        const QByteArray packed = QByteArray::fromHex("f348cdc9c957c8cc4bcb492c495528cf2fca49d151c8c029a80800");
        QByteArray out;
        QVERIFY(inflateRawForTest(packed, &out));
        QCOMPARE(out, QByteArray("Hello inflate world, hello inflate world, hello!"));
        // qCompress 的裸流（动态 Huffman，大文本）也要能解
        const QByteArray big = QByteArray("DeskMate 文档抽取 ") + QByteArray(2000, 'A');
        const QByteArray raw = rawDeflate(big);
        QByteArray out2;
        QVERIFY(inflateRawForTest(raw, &out2));
        QCOMPARE(out2, big);
        // 截断/损坏输入不崩溃，返回 false
        QByteArray bad;
        QVERIFY(!inflateRawForTest(QByteArray("not a deflate stream"), &bad));
    }

    void docExtractDocx()
    {
        const QByteArray xml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
            "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
            "<w:body>"
            "<w:p><w:r><w:t>第一段 </w:t></w:r><w:r><w:t>重叠 &amp; 实体</w:t></w:r></w:p>"
            "<w:p><w:r><w:t>第二段</w:t><w:tab/><w:t>制表后</w:t></w:r></w:p>"
            "</w:body></w:document>").toUtf8();
        for (int method : {0, 8}) {
            const QByteArray zip = makeDocx(xml, method);
            const DocumentTextResult r = extractDocumentBytes(zip, QStringLiteral("docx"));
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY(r.text.contains(QStringLiteral("第一段 重叠 & 实体")));
            QVERIFY(r.text.contains(QStringLiteral("第二段\t制表后")));
            QVERIFY(!r.truncated);
        }
    }

    void docExtractXlsx()
    {
        const QByteArray shared = QStringLiteral(
            "<sst><si><t>姓名</t></si><si><t>张三</t></si></sst>").toUtf8();
        const QByteArray wb = QStringLiteral(
            "<workbook><sheets><sheet name=\"名单\" sheetId=\"1\" r:id=\"rId7\"/></sheets></workbook>").toUtf8();
        const QByteArray rels = QStringLiteral(
            "<Relationships><Relationship Id=\"rId7\" Type=\"worksheet\" "
            "Target=\"worksheets/sheet3.xml\"/></Relationships>").toUtf8();
        const QByteArray sheet = QStringLiteral(
            "<worksheet><sheetData>"
            "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c><c r=\"B1\" t=\"s\"><v>1</v></c></row>"
            "<row r=\"2\"><c r=\"A2\" t=\"inlineStr\"><is><t>2026-12-25</t></is></c>"
            "<c r=\"B2\"><v>42.5</v></c><c r=\"C2\" t=\"b\"><v>1</v></c></row>"
            "</sheetData></worksheet>").toUtf8();
        const QByteArray zip = makeZip({
            {QStringLiteral("xl/sharedStrings.xml"), shared},
            {QStringLiteral("xl/workbook.xml"), wb},
            {QStringLiteral("xl/_rels/workbook.xml.rels"), rels},
            {QStringLiteral("xl/worksheets/sheet3.xml"), sheet},
        }, 8);
        const DocumentTextResult r = extractDocumentBytes(zip, QStringLiteral("xlsx"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.text.contains(Text::Local::kDocSheetHeader.arg(QStringLiteral("名单"))));
        QVERIFY(r.text.contains(QStringLiteral("姓名\t张三")));
        QVERIFY(r.text.contains(QStringLiteral("2026-12-25\t42.5\tTRUE")));
    }

    void docExtractPptx()
    {
        const QByteArray s2 = QStringLiteral(
            "<p:sld><p:cSld><p:spTree>"
            "<p:sp><p:txBody><a:p><a:r><a:t>第二页标题</a:t></a:r></a:p>"
            "<a:p><a:r><a:t>要点A</a:t></a:r><a:br/><a:r><a:t>要点B</a:t></a:r></a:p>"
            "</p:txBody></p:sp></p:spTree></p:cSld></p:sld>").toUtf8();
        const QByteArray s10 = QStringLiteral(
            "<p:sld><p:cSld><p:spTree><p:sp><p:txBody><a:p><a:r><a:t>第十页</a:t></a:r></a:p>"
            "</p:txBody></p:sp></p:spTree></p:cSld></p:sld>").toUtf8();
        const QByteArray zip = makeZip({
            {QStringLiteral("ppt/slides/slide2.xml"), s2},
            {QStringLiteral("ppt/slides/slide10.xml"), s10},
        }, 8);
        const DocumentTextResult r = extractDocumentBytes(zip, QStringLiteral("pptx"));
        QVERIFY2(r.ok, qPrintable(r.error));
        // 页码按数字排序：slide2 在 slide10 之前，页码前缀从 1 连续编号
        const int p1 = r.text.indexOf(Text::Local::kDocSlideHeader.arg(1));
        const int p2 = r.text.indexOf(Text::Local::kDocSlideHeader.arg(2));
        QVERIFY(p1 >= 0 && p2 > p1);
        QVERIFY(r.text.contains(QStringLiteral("第二页标题")));
        QVERIFY(r.text.contains(QStringLiteral("要点A\n要点B")));
        QVERIFY(r.text.mid(p1).indexOf(QStringLiteral("第二页标题"))
                < r.text.mid(p1).indexOf(QStringLiteral("第十页")));
    }

    void docExtractPdf()
    {
        // 最小未压缩 PDF：BT /F1 12 Tf 72 720 Td (Hello DeskMate) Tj ET
        const QByteArray pdf =
            "%PDF-1.4\n"
            "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
            "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
            "3 0 obj\n<< /Type /Page /Parent 2 0 R /Contents 4 0 R "
            "/Resources << /Font << /F1 5 0 R >> >> >>\nendobj\n"
            "4 0 obj\n<< /Length 44 >>\nstream\n"
            "BT /F1 12 Tf 72 720 Td (Hello DeskMate) Tj ET\n"
            "endstream\nendobj\n"
            "trailer\n<< /Root 1 0 R >>\n%%EOF\n";
        const DocumentTextResult r = extractDocumentBytes(pdf, QStringLiteral("pdf"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.text.contains(QStringLiteral("Hello DeskMate")));

        // FlateDecode 压缩的内容流 + 第二行（TJ 数组带负 kerning 补空格）
        const QByteArray content("BT /F1 12 Tf 72 720 Td (First line) Tj 0 -20 Td "
                                 "[(Second) -250 (line)] TJ ET");
        // qCompress 输出 = 4 字节长度 + zlib 流；PDF 的 FlateDecode 流是 zlib 流本身
        const QByteArray z = qCompress(content, 9).mid(4);
        QByteArray pdf2 =
            "%PDF-1.4\n"
            "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
            "4 0 obj\n<< /Length " + QByteArray::number(z.size()) + " /Filter /FlateDecode >>\nstream\n"
            + z + "\nendstream\nendobj\n"
            "trailer\n<< /Root 1 0 R >>\n%%EOF\n";
        const DocumentTextResult r2 = extractDocumentBytes(pdf2, QStringLiteral("pdf"));
        QVERIFY2(r2.ok, qPrintable(r2.error));
        QVERIFY(r2.text.contains(QStringLiteral("First line")));
        QVERIFY(r2.text.contains(QStringLiteral("Second line")));
    }

    void docExtractPdfToUnicode()
    {
        // 两字节 CID 字体 + ToUnicode CMap（bfchar 与 bfrange 都要认）
        const QByteArray cmap =
            "/CIDInit /ProcSet findresource begin\n"
            "2 beginbfchar\n<0001> <4F60>\n<0002> <597D>\nendbfchar\n"
            "1 beginbfrange\n<0003> <0004> <0041>\nendbfrange\n";   // 0041=A, 0042=B（末字符递增）
        // 内容：<0001000200030004> Tj → 你好AB
        const QByteArray content("BT /F1 12 Tf 72 720 Td <0001000200030004> Tj ET");
        QByteArray pdf =
            "%PDF-1.4\n"
            "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
            "3 0 obj\n<< /Type /Page /Resources << /Font << /F1 6 0 R >> >> >>\nendobj\n"
            "5 0 obj\n<< /Length " + QByteArray::number(cmap.size()) + " >>\nstream\n" + cmap
            + "\nendstream\nendobj\n"
            "6 0 obj\n<< /Type /Font /Subtype /Type0 /ToUnicode 5 0 R >>\nendobj\n"
            "7 0 obj\n<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content
            + "\nendstream\nendobj\n"
            "trailer\n<< /Root 1 0 R >>\n%%EOF\n";
        const DocumentTextResult r = extractDocumentBytes(pdf, QStringLiteral("pdf"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY2(r.text.contains(QStringLiteral("你好AB")), qPrintable(r.text));
    }

    void docExtractErrors()
    {
        // 旧版二进制格式：如实不支持
        const DocumentTextResult legacy = extractDocumentBytes("xx", QStringLiteral("doc"));
        QVERIFY(!legacy.ok);
        QCOMPARE(legacy.error, Text::Local::kDocLegacyUnsupported.arg(
                     QStringLiteral("Word 文档"), QStringLiteral("doc")));
        // 损坏的 docx（不是 ZIP）
        const DocumentTextResult notZip = extractDocumentBytes("not a zip", QStringLiteral("docx"));
        QVERIFY(!notZip.ok);
        QCOMPARE(notZip.error, Text::Local::kDocNotZip);
        // 加密 OOXML（OLE 复合文档头）
        const QByteArray ole = QByteArray::fromHex("d0cf11e0a1b11ae1") + QByteArray(64, '\0');
        const DocumentTextResult enc = extractDocumentBytes(ole, QStringLiteral("docx"));
        QVERIFY(!enc.ok);
        QVERIFY(enc.encrypted);
        QCOMPARE(enc.error, Text::Local::kDocEncrypted);
        // 加密 PDF（/Encrypt）
        const DocumentTextResult encPdf = extractDocumentBytes(
            "%PDF-1.4\n1 0 obj\n<< /Encrypt 2 0 R >>\nendobj\n%%EOF", QStringLiteral("pdf"));
        QVERIFY(!encPdf.ok);
        QVERIFY(encPdf.encrypted);
        QCOMPARE(encPdf.error, Text::Local::kDocEncrypted);
        // 非 PDF 内容
        const DocumentTextResult notPdf = extractDocumentBytes("hello", QStringLiteral("pdf"));
        QVERIFY(!notPdf.ok);
        QCOMPARE(notPdf.error, Text::Local::kDocCorrupt);
        // 扫描件 PDF（无文本层）
        const DocumentTextResult noText = extractDocumentBytes(
            "%PDF-1.4\n1 0 obj\n<< /Type /Catalog >>\nendobj\ntrailer\n<< /Root 1 0 R >>\n%%EOF",
            QStringLiteral("pdf"));
        QVERIFY(!noText.ok);
        QVERIFY(noText.noText);
        QCOMPARE(noText.error, Text::Local::kDocPdfNoText);
        // 空 docx（ZIP 里没有 word/document.xml）
        const DocumentTextResult emptyDocx = extractDocumentBytes(
            makeZip({{QStringLiteral("a.txt"), QByteArray("x")}}), QStringLiteral("docx"));
        QVERIFY(!emptyDocx.ok);
        QCOMPARE(emptyDocx.error, Text::Local::kDocCorrupt);
        // ZIP 条目压缩方式不支持（method 99）：改中央目录里的 method 字段
        QByteArray badComp = makeZip({{QStringLiteral("word/document.xml"),
                                       QByteArray("<w:t>x</w:t>")}});
        const int eocd = badComp.lastIndexOf(QByteArray("PK\x05\x06"));
        QVERIFY(eocd > 0);
        const int cdOff = int(quint8(badComp.at(eocd + 16))) | (int(quint8(badComp.at(eocd + 17))) << 8)
                          | (int(quint8(badComp.at(eocd + 18))) << 16) | (int(quint8(badComp.at(eocd + 19))) << 24);
        QVERIFY(cdOff + 12 <= badComp.size());
        badComp[cdOff + 10] = 99;
        badComp[cdOff + 11] = 0;
        const DocumentTextResult comp = extractDocumentBytes(badComp, QStringLiteral("docx"));
        QVERIFY(!comp.ok);
        QCOMPARE(comp.error, Text::Local::kDocUnsupportedCompression);
    }

    void docExtractTruncateAndHeaders()
    {
        // 文本按 UTF-8 字节截断，不能截出半个汉字
        const QByteArray xml = QStringLiteral(
            "<w:document><w:body><w:p><w:r><w:t>一二三四五六七八九十</w:t></w:r></w:p></w:body></w:document>").toUtf8();
        const DocumentTextResult r = extractDocumentBytes(makeDocx(xml), QStringLiteral("docx"), 10);
        QVERIFY(r.ok);
        QVERIFY(r.truncated);
        QCOMPARE(r.text.size(), 3);   // 每个汉字 3 字节，10 字节只能取 3 个
        QCOMPARE(r.text, QStringLiteral("一二三"));
        // 不截断
        const DocumentTextResult r2 = extractDocumentBytes(makeDocx(xml), QStringLiteral("docx"), 1000);
        QVERIFY(r2.ok);
        QVERIFY(!r2.truncated);
        QCOMPARE(r2.text, QStringLiteral("一二三四五六七八九十"));
        // T-1037（D-142）：maxBytes=0 表示不截断（read_file 文档分支改传 0，让 totalChars 是全文长度，
        // 大文档才能按字符 offset 续读；旧实现写死 256KB 时 256KB 之后的正文永远读不到）。
        QString big(300000, QLatin1Char('a'));
        big += QStringLiteral("尾巴标记TAIL");
        const QByteArray bigXml = (QStringLiteral("<w:document><w:body><w:p><w:r><w:t>") + big
                                   + QStringLiteral("</w:t></w:r></w:p></w:body></w:document>")).toUtf8();
        const DocumentTextResult r3 = extractDocumentBytes(makeDocx(bigXml), QStringLiteral("docx"), 0);
        QVERIFY(r3.ok);
        QVERIFY(!r3.truncated);
        QCOMPARE(r3.text.size(), big.size());
        QVERIFY(r3.text.endsWith(QStringLiteral("尾巴标记TAIL")));
    }

    // ---- T-1035 / D-140：飞书云文档/知识库搜索纯函数 ----
    void feishuDocSearchQuery()
    {
        QCOMPARE(extractFeishuDocSearchQuery(QStringLiteral("搜一下云文档 季度总结")),
                 QStringLiteral("季度总结"));
        QCOMPARE(extractFeishuDocSearchQuery(QStringLiteral("在飞书知识库找「报销制度」")),
                 QStringLiteral("报销制度"));
        QCOMPARE(extractFeishuDocSearchQuery(QStringLiteral("帮我查一下飞书文档的出差规范")),
                 QStringLiteral("出差规范"));
        QCOMPARE(extractFeishuDocSearchQuery(QStringLiteral("搜云文档")), QString());
        QCOMPARE(extractFeishuDocSearchQuery(QStringLiteral("")), QString());
    }

    void feishuDocSearchBody()
    {
        QVERIFY(buildFeishuDocSearchBody(QString()).isEmpty());
        const QByteArray raw = buildFeishuDocSearchBody(QStringLiteral("季度总结"), 50);
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        QCOMPARE(o.value("query").toString(), QStringLiteral("季度总结"));
        QCOMPARE(o.value("doc_filter").toObject().value("only_title").toBool(true), false);
        QCOMPARE(o.value("wiki_filter").toObject().value("only_title").toBool(true), false);
        QCOMPARE(o.value("page_size").toInt(), 20);   // 上限 20
        QVERIFY(raw.contains("\"only_title\":false"));
    }

    void feishuDocSearchFormat()
    {
        const QByteArray body = QStringLiteral(
            "{\"code\":0,\"data\":{\"total\":3,\"res_units\":["
            "{\"title_highlighted\":\"Q4 <h>季度总结</h>\","
            "\"summary_highlighted\":\"本页记录 Q4 <hb>季度总结</hb> &amp; 复盘&nbsp;要点\","
            "\"entity_type\":\"DOC\","
            "\"result_meta\":{\"doc_types\":\"docx\",\"url\":\"https://example.feishu.cn/docx/abc\"}},"
            "{\"title_highlighted\":\"团队知识库\","
            "\"summary_highlighted\":\"<h>报销</h>流程\","
            "\"entity_type\":\"WIKI\","
            "\"result_meta\":{\"doc_types\":\"docx\",\"url\":\"https://example.feishu.cn/wiki/xyz\"}}"
            "]}}").toUtf8();
        QString text;
        QString err;
        QVERIFY(formatFeishuDocSearchResult(body, QStringLiteral("季度总结"), &text, &err));
        QVERIFY(text.contains(QStringLiteral("共 3 条")));
        QVERIFY(text.contains(QStringLiteral("Q4 季度总结")));
        QVERIFY(!text.contains(QLatin1Char('<')));
        QVERIFY(text.contains(QStringLiteral("& 复盘 要点")));
        QVERIFY(text.contains(QStringLiteral("https://example.feishu.cn/docx/abc")));
        QVERIFY(text.contains(QStringLiteral("知识库·docx")));
        QVERIFY(text.contains(QStringLiteral("还有更多结果")));

        // 无结果
        QString emptyText;
        QVERIFY(formatFeishuDocSearchResult(
            "{\"code\":0,\"data\":{\"total\":0,\"res_units\":[]}}", QStringLiteral("无对应"),
            &emptyText, &err));
        QCOMPARE(emptyText, Text::Conv::kFeishuDocSearchEmpty.arg(QStringLiteral("无对应")));
        // 错误码
        QString e2;
        QVERIFY(!formatFeishuDocSearchResult(
            "{\"code\":99991672,\"msg\":\"scope missing\"}", QStringLiteral("x"), &text, &e2));
        QVERIFY(!e2.isEmpty());
        // 非 JSON
        QString e3;
        QVERIFY(!formatFeishuDocSearchResult("oops", QStringLiteral("x"), &text, &e3));
        QVERIFY(!e3.isEmpty());
    }

    void feishuCleanHighlight()
    {
        QCOMPARE(cleanFeishuHighlight(QStringLiteral("Q4 <h>季度总结</h> &amp; <hb>复盘</hb>&nbsp;完成")),
                 QStringLiteral("Q4 季度总结 & 复盘 完成"));
        QCOMPARE(cleanFeishuHighlight(QStringLiteral("<p>第一行</p><p>第二行</p>")),
                 QStringLiteral("第一行 第二行"));
        QCOMPARE(cleanFeishuHighlight(QStringLiteral("&#20320;&#22909;")),
                 QStringLiteral("你好"));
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
        QCOMPARE(migrated.value("schemaVersion").toInt(), 5);   // D-137 起当前版本=5
        QCOMPARE(migrated.value("taskNotification").toBool(), true);
        QCOMPARE(migrated.value("autoStart").toBool(), false);
        QCOMPARE(migrated.value("llmModel").toString(), QStringLiteral("glm-5.3-flash"));
    }

    void settingsMigrateIdempotent()
    {
        // 已是当前版本的文件再迁移不变（只升不降）；v4 旧文件升到 v5 时清掉 userFilesDir 键
        QJsonObject v4;
        v4["schemaVersion"] = 4;
        v4["taskNotification"] = false;
        v4["userFilesDir"] = QStringLiteral("D:/old_user_files");
        const QJsonObject again = migrateSettingsJson(v4);
        QCOMPARE(again.value("schemaVersion").toInt(), 5);
        QCOMPARE(again.value("taskNotification").toBool(), false);
        QVERIFY(!again.contains("userFilesDir"));
        const QJsonObject again2 = migrateSettingsJson(again);
        QCOMPARE(again2.value("schemaVersion").toInt(), 5);
        QVERIFY(!again2.contains("userFilesDir"));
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
        QCOMPARE(saved.value("schemaVersion").toInt(), 5);   // save() 写 kSchemaVersion（=5）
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

    // ---- T-1015（D-125）：限流冷却秒数解析纯函数 ----
    void llmRetryAfterParse()
    {
        const QString raw = QStringLiteral(
            "{\"error\":{\"code\":\"FREE_LIMIT\",\"message\":\"Retry after 37s\"}}");
        QCOMPARE(llmRetryAfterSeconds(raw, 402), 37);
        QCOMPARE(llmRetryAfterSeconds(QStringLiteral("{}"), 200), 0);
        QCOMPARE(llmRetryAfterSeconds(QStringLiteral("FREE_LIMIT"), 402), 60);
        QCOMPARE(llmRetryAfterSeconds(QStringLiteral("FREE_LIMIT Retry after 12s"), 200), 12);
    }

    // ---- T-1039（D-143）：错误分型纯函数——16 类逐类命中（类别/主提示关键词/建议关键词）----
    void llmErrorClassifySixteen()
    {
        // 1 域名解析失败（网络错误枚举 + 原文关键字两种入口）
        {
            const LlmErrorInfo i = llmClassifyError(QStringLiteral("Could not resolve host: api.example.com"),
                                                    0, LlmNetError::HostNotFound);
            QCOMPARE(i.kind, LlmErrorKind::DnsFail);
            QVERIFY(i.main.contains(QStringLiteral("域名解析失败")));
            QVERIFY(i.advice.contains(QStringLiteral("接口地址")));
            const LlmErrorInfo j = llmClassifyError(QStringLiteral("getaddrinfo failed"), 0);
            QCOMPARE(j.kind, LlmErrorKind::DnsFail);
        }
        // 2 连接被拒
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 0, LlmNetError::ConnectionRefused);
            QCOMPARE(i.kind, LlmErrorKind::ConnRefused);
            QVERIFY(i.main.contains(QStringLiteral("拒绝连接")));
            QVERIFY(i.advice.contains(QStringLiteral("服务端已启动")));
            QCOMPARE(llmClassifyError(QStringLiteral("Connection refused"), 0).kind,
                     LlmErrorKind::ConnRefused);
        }
        // 3 连接中断
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 0, LlmNetError::RemoteHostClosed);
            QCOMPARE(i.kind, LlmErrorKind::ConnClosed);
            QVERIFY(i.main.contains(QStringLiteral("断开")));
            QVERIFY(i.advice.contains(QStringLiteral("重试")));
            QCOMPARE(llmClassifyError(QString(), 0, LlmNetError::TemporaryNetworkFailure).kind,
                     LlmErrorKind::ConnClosed);
            QCOMPARE(llmClassifyError(QStringLiteral("connection closed"), 0).kind,
                     LlmErrorKind::ConnClosed);
        }
        // 4 SSL 握手失败
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 0, LlmNetError::SslHandshakeFailed);
            QCOMPARE(i.kind, LlmErrorKind::SslFail);
            QVERIFY(i.main.contains(QStringLiteral("HTTPS")));
            QVERIFY(i.advice.contains(QStringLiteral("证书")));
        }
        // 5 连接超时（连接计时器）
        {
            const LlmErrorInfo i = llmClassifyConnectTimeout();
            QCOMPARE(i.kind, LlmErrorKind::ConnectTimeout);
            QVERIFY(i.main.contains(QStringLiteral("连接模型服务超时")));
            QVERIFY(i.advice.contains(QStringLiteral("接口地址")));
        }
        // 6 首字无响应
        {
            const LlmErrorInfo i = llmClassifyIdleTimeout(true, 0, 90);
            QCOMPARE(i.kind, LlmErrorKind::FirstTokenTimeout);
            QVERIFY(i.main.contains(QStringLiteral("迟迟没有开始回答")));
            QVERIFY(i.main.contains(QStringLiteral("90")));
            QVERIFY(i.advice.contains(QStringLiteral("换模型")));
        }
        // 7 中途停住
        {
            const LlmErrorInfo i = llmClassifyIdleTimeout(false, 12, 30);
            QCOMPARE(i.kind, LlmErrorKind::MidStreamStall);
            QVERIFY(i.main.contains(QStringLiteral("中途停住")));
            QVERIFY(i.main.contains(QStringLiteral("已输出 12 字")));
            QVERIFY(i.main.contains(QStringLiteral("30 秒")));
            QVERIFY(i.advice.contains(QStringLiteral("继续")));
        }
        // 8 鉴权失败 401/403
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 401);
            QCOMPARE(i.kind, LlmErrorKind::Auth);
            QVERIFY(i.main.contains(QStringLiteral("API Key")));
            QVERIFY(i.advice.contains(QStringLiteral("API Key")));
            QCOMPARE(llmClassifyError(QString(), 403).kind, LlmErrorKind::Auth);
        }
        // 9 地址或模型名错误 404
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 404);
            QCOMPARE(i.kind, LlmErrorKind::NotFound);
            QVERIFY(i.main.contains(QStringLiteral("Base URL")));
            QVERIFY(i.advice.contains(QStringLiteral("/v1")));
        }
        // 10 上下文过长（400/422 + 中英文关键字）
        {
            const LlmErrorInfo en = llmClassifyError(
                QStringLiteral("{\"error\":{\"code\":\"context_length_exceeded\"}}"), 400);
            QCOMPARE(en.kind, LlmErrorKind::ContextTooLong);
            QVERIFY(en.main.contains(QStringLiteral("上下文上限")));
            QVERIFY(en.advice.contains(QStringLiteral("新开会话")));
            QCOMPARE(llmClassifyError(QStringLiteral("This model's maximum context length is 128000 tokens"), 400).kind,
                     LlmErrorKind::ContextTooLong);
            QCOMPARE(llmClassifyError(QStringLiteral("PROMPT IS TOO LONG"), 400).kind,
                     LlmErrorKind::ContextTooLong);
            QCOMPARE(llmClassifyError(QStringLiteral("too many tokens"), 422).kind,
                     LlmErrorKind::ContextTooLong);
            QCOMPARE(llmClassifyError(QStringLiteral("请求的上下文长度超出最大长度"), 400).kind,
                     LlmErrorKind::ContextTooLong);
        }
        // 11 请求过频 429
        {
            const LlmErrorInfo i = llmClassifyError(QString(), 429);
            QCOMPARE(i.kind, LlmErrorKind::TooFrequent);
            QVERIFY(i.main.contains(QStringLiteral("频繁")));
            QVERIFY(!i.advice.isEmpty());
        }
        // 12 额度/限流（402 / FREE_LIMIT；AccountQuotaExceeded 子类）
        {
            const LlmErrorInfo rl = llmClassifyError(
                QStringLiteral("{\"error\":{\"code\":\"FREE_LIMIT\",\"message\":\"Retry after 37s\"}}"), 402);
            QCOMPARE(rl.kind, LlmErrorKind::RateLimited);
            QVERIFY(rl.main.contains(QStringLiteral("45 秒")));
            QVERIFY(rl.main.contains(QStringLiteral("37")));
            QCOMPARE(rl.retryAfterSec, 37);
            QVERIFY(rl.advice.contains(QStringLiteral("额度")) || rl.advice.contains(QStringLiteral("API Key")));
            QCOMPARE(llmClassifyError(QStringLiteral("AccountQuotaExceeded"), 400).kind,
                     LlmErrorKind::Quota);
            QVERIFY(llmClassifyError(QStringLiteral("AccountQuotaExceeded"), 400).main
                        .contains(QStringLiteral("额度")));
        }
        // 13 服务端 5xx
        {
            const LlmErrorInfo i = llmClassifyError(QStringLiteral("oops"), 503);
            QCOMPARE(i.kind, LlmErrorKind::Server5xx);
            QVERIFY(i.main.contains(QStringLiteral("503")));
            QVERIFY(i.advice.contains(QStringLiteral("状态页")));
        }
        // 14 其它 4xx（未命中上下文关键字）：主提示含 HTTP 码 + 原文摘要；长原文截断到 200 字符
        {
            const QString raw = QStringLiteral(
                "{\"error\":{\"message\":\"Unsupported parameter: 'frequency_penalty' is not supported with this model.\"}}");
            const LlmErrorInfo i = llmClassifyError(raw, 400);
            QCOMPARE(i.kind, LlmErrorKind::Other4xx);
            QVERIFY(i.main.contains(QStringLiteral("HTTP 400")));
            QVERIFY(i.main.contains(QStringLiteral("frequency_penalty")));
            QVERIFY(i.advice.contains(QStringLiteral("核对")));
            const QString longRaw(600, QLatin1Char('x'));
            const LlmErrorInfo l = llmClassifyError(longRaw, 422);
            QCOMPARE(l.kind, LlmErrorKind::Other4xx);
            QVERIFY(!l.main.contains(QString(201, QLatin1Char('x'))));
            QVERIFY(l.main.contains(QString(200, QLatin1Char('x'))));
            QVERIFY(llmClassifyError(QString(), 400).main.contains(QStringLiteral("HTTP 400")));
        }
        // 15 输出截断四类 / 16 空回复与工具调用异常：由客户端按 finish_reason 分流，建议非空且不叫换模型
        {
            QVERIFY(llmAdviceFor(LlmErrorKind::Truncated).contains(QStringLiteral("继续")));
            QVERIFY(!llmAdviceFor(LlmErrorKind::Truncated).contains(QStringLiteral("无需换模型"))
                    || llmAdviceFor(LlmErrorKind::Truncated).contains(QStringLiteral("拆小")));
            QVERIFY(llmAdviceFor(LlmErrorKind::EmptyOrToolCall).contains(QStringLiteral("函数调用")));
            QCOMPARE(llmClassifyError(QStringLiteral("request timeout"), 200).kind, LlmErrorKind::Timeout);
            QVERIFY(llmClassifyError(QStringLiteral("request timeout"), 200).main.contains(QStringLiteral("超时")));
        }
        // 每类 advice 非空，类别 key 唯一且非空
        {
            QSet<QString> keys;
            for (int k = 1; k < int(LlmErrorKind::KindCount); ++k) {
                const QString key = llmErrorKindKey(static_cast<LlmErrorKind>(k));
                QVERIFY(!key.isEmpty());
                QVERIFY(!key.isEmpty() && key != QStringLiteral("unknown"));
                QVERIFY(!llmAdviceFor(static_cast<LlmErrorKind>(k)).isEmpty());
                keys.insert(key);
            }
            QCOMPARE(keys.size(), int(LlmErrorKind::KindCount) - 1);
        }
    }

    // ---- T-1039（D-143）：限流纯文本回退分类 + 兼容既有 llmFriendlyError ----
    void llmErrorClassifyMessageFallback()
    {
        const QString injected = QStringLiteral("接口有频率限制（每 45 秒 1 条消息），请等 37 秒再发。");
        const LlmErrorInfo i = llmClassifyMessage(injected);
        QCOMPARE(i.kind, LlmErrorKind::RateLimited);
        QCOMPARE(i.retryAfterSec, 37);
        QVERIFY(!i.advice.isEmpty());
        // 与模板同形（kRateLimit.arg(kWaitMinute)）也应识别，无秒数按 60
        const LlmErrorInfo j = llmClassifyMessage(Text::Llm::kRateLimit.arg(Text::Llm::kWaitMinute));
        QCOMPARE(j.kind, LlmErrorKind::RateLimited);
        QCOMPARE(j.retryAfterSec, 60);
        // 普通文本不是限流
        QCOMPARE(llmClassifyMessage(QStringLiteral("模型没有返回任何内容")).kind, LlmErrorKind::Unknown);
        QCOMPARE(llmClassifyMessage(QString()).kind, LlmErrorKind::Unknown);
        // 兼容：llmFriendlyError = 分类主提示
        QCOMPARE(llmFriendlyError(QStringLiteral("{}"), 401), llmClassifyError(QStringLiteral("{}"), 401).main);
    }

    // ---- T-1015（D-125）：意图表述模式化（路径/URL/数字掩码）----
    void intentPatternOf()
    {
        const QString p1 = IntentResolver::patternOf(QStringLiteral("看看 C:\\a.txt"));
        QVERIFY(p1.contains(QStringLiteral("{*}")));
        QVERIFY(!p1.contains(QStringLiteral("C:")));
        QCOMPARE(IntentResolver::patternOf(QStringLiteral("看看 D:\\b.md")), p1);
        const QString p2 = IntentResolver::patternOf(QStringLiteral("30分钟后提醒我喝水"));
        QVERIFY(p2.contains(QStringLiteral("{*}")));
        QCOMPARE(IntentResolver::patternOf(QStringLiteral("15分钟后提醒我喝水")), p2);
        QCOMPARE(IntentResolver::patternOf(QStringLiteral("看看这天气")),
                 QStringLiteral("看看这天气"));
    }

    // ---- T-1015（D-125）：窗口化 bigram 长句不稀释 ----
    void intentWindowBigram()
    {
        const QString longText = QStringLiteral("帮我把上周的会议纪要整理一下顺便读一读");
        const QString word = QStringLiteral("读一读");
        const double whole = IntentResolver::bigramSimilarity(longText, word);
        const double win = IntentResolver::windowBigram(longText, word);
        QVERIFY(win > whole);
        QVERIFY(win >= 0.9);
    }

    // ---- T-1017（D-127）：host 提参——句首域名归 host、剩余归 query ----
    void extractArgsHostKind()
    {
        CapabilityBus bus;
        CapabilityBus::ToolSpec spec;
        spec.name = QStringLiteral("search_site");
        QJsonObject ph, pq;
        ph.insert(QStringLiteral("name"), QStringLiteral("host"));
        ph.insert(QStringLiteral("kind"), QStringLiteral("host"));
        pq.insert(QStringLiteral("name"), QStringLiteral("query"));
        pq.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        spec.params = QJsonArray{ph, pq};
        const QJsonObject a = bus.extractArgs(spec, QStringLiteral("wiki.example.com 客户配置"))
                                  .value(QStringLiteral("args")).toObject();
        QCOMPARE(a.value(QStringLiteral("host")).toString(), QStringLiteral("wiki.example.com"));
        QCOMPARE(a.value(QStringLiteral("query")).toString(), QStringLiteral("客户配置"));
        const QJsonObject b = bus.extractArgs(spec, QStringLiteral("客户端设计文档"))
                                  .value(QStringLiteral("args")).toObject();
        QVERIFY(b.value(QStringLiteral("host")).toString().isEmpty());
        QCOMPARE(b.value(QStringLiteral("query")).toString(), QStringLiteral("客户端设计文档"));
        const QJsonObject c = bus.extractArgs(spec, QStringLiteral("http://Wiki.Example.com:8080/ 部署"))
                                  .value(QStringLiteral("args")).toObject();
        QCOMPARE(c.value(QStringLiteral("host")).toString(), QStringLiteral("http://Wiki.Example.com:8080/"));
        QCOMPARE(c.value(QStringLiteral("query")).toString(), QStringLiteral("部署"));
    }

    // ---- T-1037（D-142）：kind=file 提参（write_file 支持裸文件名/相对路径；kind=path 仍只认绝对路径）----
    void extractArgsFileKind()
    {
        CapabilityBus bus;
        CapabilityBus::ToolSpec spec;
        spec.name = QStringLiteral("write_file");
        QJsonObject pp, pc;
        pp.insert(QStringLiteral("name"), QStringLiteral("path"));
        pp.insert(QStringLiteral("kind"), QStringLiteral("file"));
        pc.insert(QStringLiteral("name"), QStringLiteral("content"));
        pc.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        spec.params = QJsonArray{pp, pc};
        auto ex = [&](const QString &s) {
            return bus.extractArgs(spec, s).value(QStringLiteral("args")).toObject();
        };
        // 裸文件名：path 取走，后面整段是 content（本地 /写入文件 报告.txt 你好）
        QJsonObject a = ex(QStringLiteral("报告.txt 你好"));
        QCOMPARE(a.value(QStringLiteral("path")).toString(), QStringLiteral("报告.txt"));
        QCOMPARE(a.value(QStringLiteral("content")).toString(), QStringLiteral("你好"));
        // 裸文件名后面内容含空格：原文保留
        QJsonObject a2 = ex(QStringLiteral("报告.txt 第一行 第二行"));
        QCOMPARE(a2.value(QStringLiteral("path")).toString(), QStringLiteral("报告.txt"));
        QCOMPARE(a2.value(QStringLiteral("content")).toString(), QStringLiteral("第一行 第二行"));
        // 引号包裹带空格的文件名（引号分支由 path 正则先命中）
        QJsonObject b = ex(QStringLiteral("\"带 空格.txt\" 内容"));
        QCOMPARE(b.value(QStringLiteral("path")).toString(), QStringLiteral("带 空格.txt"));
        QCOMPARE(b.value(QStringLiteral("content")).toString(), QStringLiteral("内容"));
        // 带子目录的相对路径
        QJsonObject c = ex(QStringLiteral("proj/notes.txt 内容"));
        QCOMPARE(c.value(QStringLiteral("path")).toString(), QStringLiteral("proj/notes.txt"));
        QCOMPARE(c.value(QStringLiteral("content")).toString(), QStringLiteral("内容"));
        // 绝对路径仍优先走 path 正则
        QJsonObject d = ex(QStringLiteral("D:/work/out.txt 内容"));
        QCOMPARE(d.value(QStringLiteral("path")).toString(), QStringLiteral("D:/work/out.txt"));
        QCOMPARE(d.value(QStringLiteral("content")).toString(), QStringLiteral("内容"));
        // 自然语言：文件名在句中（stripHitWord 后「把这段总结 报告.txt」）→ 摘掉文件名，其余原序作 content
        QJsonObject e = ex(QStringLiteral("把这段总结 报告.txt"));
        QCOMPARE(e.value(QStringLiteral("path")).toString(), QStringLiteral("报告.txt"));
        QCOMPARE(e.value(QStringLiteral("content")).toString(), QStringLiteral("把这段总结"));
        // 小数/普通词不像文件名 → path 空，整句留给 content（handler 报缺文件名）
        QJsonObject f = ex(QStringLiteral("把这段总结 1.2 倍"));
        QVERIFY(f.value(QStringLiteral("path")).toString().isEmpty());
        QCOMPARE(f.value(QStringLiteral("content")).toString(), QStringLiteral("把这段总结 1.2 倍"));
        QJsonObject g = ex(QStringLiteral("把这段总结"));
        QVERIFY(g.value(QStringLiteral("path")).toString().isEmpty());
        QCOMPARE(g.value(QStringLiteral("content")).toString(), QStringLiteral("把这段总结"));
        // 只有文件名无内容：path 取走，content 空（handler 报缺内容）
        QJsonObject h = ex(QStringLiteral("报告.txt"));
        QCOMPARE(h.value(QStringLiteral("path")).toString(), QStringLiteral("报告.txt"));
        QVERIFY(h.value(QStringLiteral("content")).toString().isEmpty());
        // kind=path（read_file/list_dir）不吃裸文件名：仍只认盘符/UNC/引号
        CapabilityBus::ToolSpec pathSpec = spec;
        pp.insert(QStringLiteral("kind"), QStringLiteral("path"));
        pathSpec.params = QJsonArray{pp, pc};
        const QJsonObject p = bus.extractArgs(pathSpec, QStringLiteral("报告.txt 内容"))
                                  .value(QStringLiteral("args")).toObject();
        QVERIFY(p.value(QStringLiteral("path")).toString().isEmpty());
        QCOMPARE(p.value(QStringLiteral("content")).toString(), QStringLiteral("报告.txt 内容"));
    }

    // ---- T-1037（D-142）：本地提参 name 必须与 handler 读取键一致（曾误写 "nl" 致 /完成待办 取不到 id）----
    void extractArgsTodoIdKind()
    {
        CapabilityBus bus;
        CapabilityBus::ToolSpec spec;
        spec.name = QStringLiteral("complete_todo");
        QJsonObject p;
        p.insert(QStringLiteral("name"), QStringLiteral("id"));
        p.insert(QStringLiteral("kind"), QStringLiteral("nl"));
        spec.params = QJsonArray{p};
        const QJsonObject a = bus.extractArgs(spec, QStringLiteral("3")).value(QStringLiteral("args")).toObject();
        QCOMPARE(a.value(QStringLiteral("id")).toString(), QStringLiteral("3"));
        QVERIFY(!a.contains(QStringLiteral("nl")));
        // 多个待办 id 取剩余全部（handler 自己按分隔符解析），不丢内容
        const QJsonObject b = bus.extractArgs(spec, QStringLiteral("3,5")).value(QStringLiteral("args")).toObject();
        QCOMPARE(b.value(QStringLiteral("id")).toString(), QStringLiteral("3,5"));
    }

    // ---- T-1032（D-137）：用户文件目录固定为 保存根/用户文件、不可配置；v5 迁移清旧 userFilesDir 键 ----
    void settingsUserFilesDir()
    {
        // 唯一事实源在 DataPaths：固定 saveRoot()/用户文件，且与保存根自身区分
        const QString userDir = DataPaths::defaultUserFilesDir();
        QCOMPARE(userDir, DataPaths::saveRoot() + QStringLiteral("/用户文件"));
        QVERIFY(userDir != DataPaths::saveRoot());
        // SettingsStore 不再暴露用户文件目录可配置项（无 Q_PROPERTY / 无 setter）
        QTemporaryDir tmp;
        SettingsStore st(tmp.filePath(QStringLiteral("settings.json")));
        QCOMPARE(st.metaObject()->indexOfProperty("userFilesDir"), -1);
        st.save();
        QFile sf(tmp.filePath(QStringLiteral("settings.json")));
        QVERIFY(sf.open(QIODevice::ReadOnly));
        const QJsonObject saved = QJsonDocument::fromJson(sf.readAll()).object();
        QCOMPARE(saved.value("schemaVersion").toInt(), 5);
        QVERIFY(!saved.contains("userFilesDir"));
        // v4 旧文件里的 userFilesDir 键迁移到 v5 时清掉（不再被任何代码读取）
        QJsonObject v4;
        v4["schemaVersion"] = 4;
        v4["userFilesDir"] = tmp.filePath(QStringLiteral("myfiles"));
        const QJsonObject migrated = migrateSettingsJson(v4);
        QCOMPARE(migrated.value("schemaVersion").toInt(), 5);
        QVERIFY(!migrated.contains("userFilesDir"));
    }

    // ---- T-1017（D-127）：forgetContext 只清承接、不清学习表 ----
    void intentForgetKeepsLearned()
    {
        CapabilityBus bus;
        CapabilityBus::ToolSpec spec;
        spec.name = QStringLiteral("list_tasks");
        spec.localCallable = true;
        bus.registerTool(spec);
        IntentResolver r(&bus);
        r.learn(QStringLiteral("老说法查东西"), QStringLiteral("list_tasks"));
        r.remember(QStringLiteral("list_tasks"), QJsonObject{});
        r.forgetContext();
        QCOMPARE(r.resolve(QStringLiteral("老说法查东西"), false).source, QStringLiteral("learned"));
        QVERIFY(r.resolve(QStringLiteral("再查一遍"), false).source != QStringLiteral("context"));
    }

    // ---- T-1015（D-125）：否决收窄（别+名词/不用谢不误拦）----
    void intentNegationNarrow()
    {
        QString reason;
        QVERIFY(!IntentResolver::isNegationOrQuery(QStringLiteral("别人发的文件在哪"), &reason));
        QVERIFY(!IntentResolver::isNegationOrQuery(QStringLiteral("不用谢，帮我读文件"), &reason));
        QVERIFY(IntentResolver::isNegationOrQuery(QStringLiteral("别打开文件"), &reason));
        QVERIFY(IntentResolver::isNegationOrQuery(QStringLiteral("我不想读文件"), &reason));
        QVERIFY(IntentResolver::isNegationOrQuery(QStringLiteral("读取文件是什么意思"), &reason));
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

    // ---- T-997 / D-114：站点读搜能力增强（地址规范化 / 关键响应净化 / 模板展开）----
    void normalizeWebHostForms()
    {
        QCOMPARE(normalizeWebHost(QStringLiteral("http://Example.COM/")), QStringLiteral("example.com"));
        QCOMPARE(normalizeWebHost(QStringLiteral("https://example.com/a/b?x=1")), QStringLiteral("example.com"));
        QCOMPARE(normalizeWebHost(QStringLiteral("  Example.com  ")), QStringLiteral("example.com"));
        QCOMPARE(normalizeWebHost(QStringLiteral("Example.com:8080")), QStringLiteral("example.com:8080"));
        QCOMPARE(normalizeWebHost(QStringLiteral("http://example.com:80/")), QStringLiteral("example.com"));
        QCOMPARE(normalizeWebHost(QStringLiteral("https://example.com:443/x")), QStringLiteral("example.com"));
        QCOMPARE(normalizeWebHost(QStringLiteral("https://example.com:8443/x")), QStringLiteral("example.com:8443"));
        QVERIFY(normalizeWebHost(QString()).isEmpty());
        QVERIFY(normalizeWebHost(QStringLiteral("   ")).isEmpty());
        QVERIFY(normalizeWebHost(QStringLiteral("http://")).isEmpty());
    }

    void settingsV2ToV4NormalizesSiteKeysAndDropsOldTemplates()
    {
        // T-998 / D-115：v2 → v4。v3 段把站点键规范化（并保留待迁凭据备忘），
        // v4 段移除旧模板键（模板改由规则目录的规则文档配置），保留 webSiteSchemes。
        QJsonObject v2;
        v2["schemaVersion"] = 2;
        QJsonObject hosts;
        hosts["http://Wiki.Example.com/"] = QStringLiteral("bearer");
        v2["webTokenHosts"] = hosts;
        QJsonObject acc;
        acc["http://Wiki.Example.com/"] = QStringLiteral("read");
        v2["webTokenAccess"] = acc;
        QJsonObject api;
        api["http://wiki.example.com/"] = QStringLiteral("{scheme}://{host}/api/{param:pageId}");
        v2["webApiTemplates"] = api;
        QJsonObject search;
        search["http://wiki.example.com/"] = QStringLiteral("{scheme}://{host}/s?q={query}");
        v2["webSearchTemplates"] = search;
        v2["userFilesDir"] = QStringLiteral("D:/old_user_files");   // v5 清掉的旧可配置键
        const QJsonObject m = migrateSettingsJson(v2);
        QCOMPARE(m.value("schemaVersion").toInt(), 5);
        const QJsonObject mh = m.value("webTokenHosts").toObject();
        QCOMPARE(mh.value("wiki.example.com").toString(), QStringLiteral("bearer"));
        QVERIFY(!mh.contains("http://Wiki.Example.com/"));
        QCOMPARE(m.value("webTokenAccess").toObject().value("wiki.example.com").toString(),
                 QStringLiteral("read"));
        // v4：settings 里的旧模板键被移除（模板只在规则目录的规则文档里配）；v5 清旧 userFilesDir 键
        QVERIFY(!m.contains("webApiTemplates"));
        QVERIFY(!m.contains("webSearchTemplates"));
        QVERIFY(!m.contains("userFilesDir"));
        QCOMPARE(m.value("webSiteSchemes").toObject().value("wiki.example.com").toString(),
                 QStringLiteral("http"));
        // 旧键 → 规范键的凭据迁移备忘（供 WebReadExtension 搬凭据键）
        const QJsonObject legacy = m.value("webLegacyCredentialHosts").toObject();
        QCOMPARE(legacy.value("webTokenHosts\nhttp://Wiki.Example.com/").toString(),
                 QStringLiteral("wiki.example.com"));
        // 幂等：当前版本再迁移不变，且不重复生成备忘
        const QJsonObject again = migrateSettingsJson(m);
        QCOMPARE(again.value("schemaVersion").toInt(), 5);
        QCOMPARE(again.value("webTokenHosts").toObject().value("wiki.example.com").toString(),
                 QStringLiteral("bearer"));
        QCOMPARE(again.value("webLegacyCredentialHosts").toObject().size(), legacy.size());
        QVERIFY(!again.contains("webApiTemplates"));
    }

    void settingsSiteMetadataNormalized()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        SettingsStore st(dir.filePath("settings.json"));
        st.setWebTokenHost(QStringLiteral("http://Wiki.Example.com/"), QStringLiteral("bearer"));
        QCOMPARE(st.webTokenScheme(QStringLiteral("wiki.example.com")), QStringLiteral("bearer"));
        QCOMPARE(st.webTokenScheme(QStringLiteral("http://Wiki.Example.com/")), QStringLiteral("bearer"));
        QCOMPARE(st.webSiteScheme(QStringLiteral("wiki.example.com")), QStringLiteral("http"));
        st.setWebTokenAccess(QStringLiteral("http://Wiki.Example.com/"), QStringLiteral("write"));
        QCOMPARE(st.webTokenAccess(QStringLiteral("wiki.example.com")), QStringLiteral("write"));
        st.removeWebTokenHost(QStringLiteral("http://Wiki.Example.com/"));
        QVERIFY(st.webTokenScheme(QStringLiteral("wiki.example.com")).isEmpty());
        QCOMPARE(st.webTokenAccess(QStringLiteral("wiki.example.com")), QStringLiteral("read"));
        QVERIFY(st.webSiteScheme(QStringLiteral("wiki.example.com")).isEmpty());
        QVERIFY(st.webLegacyCredentialHosts().isEmpty());
    }

    // ---- T-998 / D-115：站点模板规则文档（规则目录里的 站点模板规则.md）----
    void siteTemplateDocFileNameIsFixed()
    {
        QCOMPARE(siteTemplateDocFileName(), QStringLiteral("站点模板规则.md"));
    }

    void siteTemplateDocParseFenceAndComments()
    {
        // 头部注释（<!-- --> 可跨行）+ 独立行 // # 注释 + ```json 围栏
        const QString doc = QStringLiteral(
            "<!--\n"
            "站点模板规则.md\n"
            "作用：为已配令牌的站点配置读取 API 模板 / 检索模板 / 站点协议。\n"
            "-->\n"
            "# 这一行是井号注释\n"
            "// 这一行是斜杠注释\n"
            "\n"
            "```json\n"
            "{\n"
            "  \"sites\": {\n"
            "    \"Wiki.Example.COM\": {\n"
            "      \"apiTemplate\": \"{scheme}://{host}/api/{param:pageId}\",\n"
            "      \"searchTemplate\": \"{scheme}://{host}/s?q={query}\",\n"
            "      \"scheme\": \"http\"\n"
            "    }\n"
            "  }\n"
            "}\n"
            "```\n");
        const SiteTemplateDocResult r = parseSiteTemplateDoc(doc);
        QVERIFY(r.error.isEmpty());
        QCOMPARE(r.sites.size(), 1);
        const SiteTemplateEntry e = r.sites.value(QStringLiteral("wiki.example.com"));
        QCOMPARE(e.apiTemplate, QStringLiteral("{scheme}://{host}/api/{param:pageId}"));
        QCOMPARE(e.searchTemplate, QStringLiteral("{scheme}://{host}/s?q={query}"));
        QCOMPARE(e.scheme, QStringLiteral("http"));
    }

    void siteTemplateDocSitesWrapperAndShorthand()
    {
        // 裸写对象（无围栏）+ host 归一（带协议/大写/默认端口）+ 简写键 api/search/字符串=检索模板
        const QString doc = QStringLiteral(
            "{\"http://A.Example.com:80/\": {\"api\": \"api-a\", \"search\": \"s-a\"},"
            " \"b.example.com:8080\": \"s-b\","
            " \"c.example.com\": {\"scheme\": \"http\", \"unknown\": \"ignored\"},"
            " \"d.example.com\": {\"apiTemplate\": \"\"}}");
        const SiteTemplateDocResult r = parseSiteTemplateDoc(doc);
        QVERIFY(r.error.isEmpty());
        QCOMPARE(r.sites.size(), 3);   // d 全空忽略
        QCOMPARE(r.sites.value(QStringLiteral("a.example.com")).apiTemplate, QStringLiteral("api-a"));
        QCOMPARE(r.sites.value(QStringLiteral("a.example.com")).searchTemplate, QStringLiteral("s-a"));
        QCOMPARE(r.sites.value(QStringLiteral("b.example.com:8080")).searchTemplate, QStringLiteral("s-b"));
        QVERIFY(r.sites.value(QStringLiteral("b.example.com:8080")).apiTemplate.isEmpty());
        QCOMPARE(r.sites.value(QStringLiteral("c.example.com")).scheme, QStringLiteral("http"));
        QVERIFY(!r.sites.contains(QStringLiteral("d.example.com")));
        // scheme 只认 http/https，其它值忽略
        const SiteTemplateDocResult r2 = parseSiteTemplateDoc(
            QStringLiteral("{\"e.example.com\": {\"scheme\": \"ftp\", \"api\": \"x\"}}"));
        QVERIFY(r2.sites.value(QStringLiteral("e.example.com")).scheme.isEmpty());
        QCOMPARE(r2.sites.value(QStringLiteral("e.example.com")).apiTemplate, QStringLiteral("x"));
    }

    void siteTemplateDocBadJsonReportsError()
    {
        const SiteTemplateDocResult r = parseSiteTemplateDoc(QStringLiteral("{\"sites\": {"));
        QVERIFY(!r.error.isEmpty());
        QVERIFY(r.sites.isEmpty());
        // 非对象 JSON 也是坏结构
        const SiteTemplateDocResult r2 = parseSiteTemplateDoc(QStringLiteral("[1,2,3]"));
        QVERIFY(r2.sites.isEmpty());
        // 没有配置块（纯注释/空文）→ 空映射且 error 空（=未配置）
        const SiteTemplateDocResult r3 = parseSiteTemplateDoc(QStringLiteral("<!-- 只有说明 -->\n# 注释\n"));
        QVERIFY(r3.error.isEmpty());
        QVERIFY(r3.sites.isEmpty());
    }

    void siteTemplateDocMissingFileIsEmpty()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(findSiteTemplateDocPath(dir.path()).isEmpty());
        const SiteTemplateDocResult r = loadSiteTemplateDoc(dir.path());
        QVERIFY(r.error.isEmpty());
        QVERIFY(r.sites.isEmpty());
        QVERIFY(findSiteTemplateDocPath(dir.path() + QStringLiteral("/no_such_dir")).isEmpty());
    }

    void settingsWebTemplatesFromRuleDoc()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        SettingsStore st(dir.filePath("settings.json"));
        const QString savedRuleDir = st.ruleDir();
        QTemporaryDir rules;
        QVERIFY(rules.isValid());
        st.setRuleDir(rules.path());
        // 规则目录里没有规则文档 → 模板为空、诊断态 path 空（只配令牌读不了/搜不了，属预期）
        QVERIFY(st.webApiTemplate(QStringLiteral("wiki.example.com")).isEmpty());
        QVERIFY(st.webSearchTemplate(QStringLiteral("wiki.example.com")).isEmpty());
        QVERIFY(st.siteTemplateDocState().value(QStringLiteral("path")).toString().isEmpty());
        QCOMPARE(st.siteTemplateDocState().value(QStringLiteral("sites")).toInt(), 0);
        // 写入规则文档（注释头 + JSON 块）
        const QString docPath = rules.filePath(siteTemplateDocFileName());
        {
            QFile f(docPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QStringLiteral(
                "<!-- 说明：站点模板规则，每次启动读取 -->\n"
                "```json\n"
                "{\"sites\": {\n"
                "  \"http://Wiki.Example.com/\": {\n"
                "    \"apiTemplate\": \"{scheme}://{host}/api/{param:pageId}\", \n"
                "    \"searchTemplate\": \"s?q={query}\", \n"
                "    \"scheme\": \"http\"\n"
                "  },\n"
                "  \"search.example.com\": \"x?q={query}\"\n"
                "}}\n"
                "```\n").toUtf8());
            f.close();
        }
        // 按规则目录/mtime 惰性重读：不用重启即生效
        QCOMPARE(st.webApiTemplate(QStringLiteral("wiki.example.com")),
                 QStringLiteral("{scheme}://{host}/api/{param:pageId}"));
        // 带协议网址作 host 也命中
        QCOMPARE(st.webApiTemplate(QStringLiteral("http://Wiki.Example.com/")),
                 QStringLiteral("{scheme}://{host}/api/{param:pageId}"));
        QCOMPARE(st.webSearchTemplate(QStringLiteral("wiki.example.com")), QStringLiteral("s?q={query}"));
        QCOMPARE(st.webSearchTemplate(QStringLiteral("search.example.com")), QStringLiteral("x?q={query}"));
        QVERIFY(st.webApiTemplate(QStringLiteral("search.example.com")).isEmpty());
        // 站点协议：settings 里没记时回落规则文档的 scheme
        QCOMPARE(st.webSiteScheme(QStringLiteral("wiki.example.com")), QStringLiteral("http"));
        // settings 里记过协议优先（配令牌时填的完整网址协议不被规则文档覆盖）
        st.setWebSiteScheme(QStringLiteral("wiki.example.com"), QStringLiteral("https"));
        QCOMPARE(st.webSiteScheme(QStringLiteral("wiki.example.com")), QStringLiteral("https"));
        // 诊断态
        QVariantMap state = st.siteTemplateDocState();
        QCOMPARE(state.value(QStringLiteral("path")).toString(), docPath);
        QVERIFY(state.value(QStringLiteral("error")).toString().isEmpty());
        QCOMPARE(state.value(QStringLiteral("sites")).toInt(), 2);
        // 坏文档：容错不崩，旧映射清空 + error 非空（等 mtime 走一格再写）
        QTest::qWait(30);
        {
            QFile f(docPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{ bad json");
            f.close();
        }
        QVERIFY(st.webApiTemplate(QStringLiteral("wiki.example.com")).isEmpty());
        state = st.siteTemplateDocState();
        QVERIFY(!state.value(QStringLiteral("error")).toString().isEmpty());
        QCOMPARE(state.value(QStringLiteral("sites")).toInt(), 0);
        st.setRuleDir(savedRuleDir);
    }

    void cleanSiteTextStripsHighlightEntities()
    {
        const QString raw = QStringLiteral("@@@hl@@@部署@@@endhl@@@ &amp; 配置&nbsp;&#39;x&#39; &#x4E2D;\u00a0\u00a0y");
        QCOMPARE(cleanSiteText(raw), QStringLiteral("部署 & 配置 'x' 中 y"));
        QCOMPARE(cleanSiteText(QStringLiteral("&quot;a&quot; &lt;b&gt;")), QStringLiteral("\"a\" <b>"));
    }

    void formatSiteSearchJsonWrapped()
    {
        const QByteArray body = QByteArrayLiteral(
            "{\"results\":[{"
            "\"title\":\"@@@hl@@@T@@@endhl@@@\","
            "\"content\":{\"id\":\"1\",\"title\":\"Clean Title\","
            "\"_links\":{\"self\":\"http://h/rest/api/content/1\",\"webui\":\"/pages/1\"}},"
            "\"excerpt\":\"@@@hl@@@部署@@@endhl@@@ &amp; 发布&nbsp;说明\","
            "\"url\":\"/pages/viewpage.action?pageId=1\"}]}");
        const SiteSearchFormatResult r = formatSiteSearchJson(body, QStringLiteral("http://h"));
        QVERIFY(r.recognized);
        QCOMPARE(r.hits.size(), 1);
        QCOMPARE(r.hits.at(0).title, QStringLiteral("Clean Title"));
        QCOMPARE(r.hits.at(0).link, QStringLiteral("http://h/rest/api/content/1"));
        QCOMPARE(r.hits.at(0).summary, QStringLiteral("部署 & 发布 说明"));
    }

    void formatSiteSearchJsonFlatItemsAndFallback()
    {
        const QByteArray items = QByteArrayLiteral(
            "{\"items\":[{\"title\":\"A\",\"url\":\"/a\",\"description\":\"d\"},"
            "{\"title\":\"B\",\"html_url\":\"https://x/b\",\"summary\":\"s\"}]}");
        const SiteSearchFormatResult r = formatSiteSearchJson(items, QStringLiteral("http://h"));
        QVERIFY(r.recognized);
        QCOMPARE(r.hits.size(), 2);
        QCOMPARE(r.hits.at(0).link, QStringLiteral("http://h/a"));
        QCOMPARE(r.hits.at(0).summary, QStringLiteral("d"));
        QCOMPARE(r.hits.at(1).link, QStringLiteral("https://x/b"));
        // maxHits 截断
        QCOMPARE(formatSiteSearchJson(items, QStringLiteral("http://h"), 1).hits.size(), 1);
        // 空数组：识别为列表形态但无候选
        const SiteSearchFormatResult empty = formatSiteSearchJson(QByteArrayLiteral("{\"results\":[]}"));
        QVERIFY(empty.recognized);
        QVERIFY(empty.hits.isEmpty());
        // 非列表形态 → 交调用方回退原文
        QVERIFY(!formatSiteSearchJson(QByteArrayLiteral("<html>登录</html>")).recognized);
        QVERIFY(!formatSiteSearchJson(QByteArrayLiteral("{\"title\":\"single\"}")).recognized);
    }

    void siteSearchHitsToTextFormats()
    {
        SiteSearchFormatResult r;
        r.recognized = true;
        SiteSearchHit a;
        a.title = QStringLiteral("标题一");
        a.link = QStringLiteral("http://h/p/1");
        a.summary = QStringLiteral("摘要一");
        SiteSearchHit b;
        b.link = QStringLiteral("http://h/p/2");
        r.hits << a << b;
        const QString txt = siteSearchHitsToText(r);
        QVERIFY(txt.contains(QStringLiteral("1. 标题一")));
        QVERIFY(txt.contains(QStringLiteral("链接：http://h/p/1")));
        QVERIFY(txt.contains(QStringLiteral("摘要：摘要一")));
        QVERIFY(txt.contains(QStringLiteral("2. (无标题)")));
    }

    void resolveSiteSchemePrefersLiteralAndSiteScheme()
    {
        QCOMPARE(resolveSiteScheme(QStringLiteral("{scheme}://{host}/search?q={query}"),
                                   QStringLiteral("http")), QStringLiteral("http"));
        QCOMPARE(resolveSiteScheme(QStringLiteral("http://{host}/x"), QStringLiteral("https")),
                 QStringLiteral("http"));
        QCOMPARE(resolveSiteScheme(QStringLiteral("https://{host}"), QStringLiteral("http")),
                 QStringLiteral("https"));
        QCOMPARE(resolveSiteScheme(QStringLiteral("{scheme}://{host}"), QString()), QStringLiteral("https"));
        QCOMPARE(resolveSiteScheme(QStringLiteral("  HTTP://{host}"), QStringLiteral("https")),
                 QStringLiteral("http"));
    }

    void expandSearchUrlEncodesQuery()
    {
        const QString u = expandSearchUrl(QStringLiteral("{scheme}://{host}/rest/api/search?cql={query}"),
                                          QStringLiteral("http"),
                                          QStringLiteral("wiki.example.com"),
                                          QStringLiteral("部署 文档"));
        QCOMPARE(u, QStringLiteral("http://wiki.example.com/rest/api/search?cql=%E9%83%A8%E7%BD%B2%20%E6%96%87%E6%A1%A3"));
    }

    void expandSiteApiTemplateParam()
    {
        const QUrl page(QStringLiteral("http://h/pages/viewpage.action?pageId=12345"));
        const SiteApiUrlResult r = expandSiteApiTemplate(
            QStringLiteral("{scheme}://{host}/rest/api/content/{param:pageId}?expand=body.storage"), page);
        QVERIFY(r.error.isEmpty());
        QCOMPARE(r.url, QStringLiteral("http://h/rest/api/content/12345?expand=body.storage"));
        // 缺省参数为空
        const SiteApiUrlResult r2 = expandSiteApiTemplate(
            QStringLiteral("{scheme}://{host}/x?a={param:missing}"), page);
        QVERIFY(r2.error.isEmpty());
        QCOMPARE(r2.url, QStringLiteral("http://h/x?a="));
        // 未识别占位符 → 报错
        const SiteApiUrlResult r3 = expandSiteApiTemplate(
            QStringLiteral("{scheme}://{host}/{bogus}"), page);
        QVERIFY(r3.url.isEmpty());
        QVERIFY(!r3.error.isEmpty());
        // {seg:N} / {title} / {path}
        const QUrl doc(QStringLiteral("https://h/a/b%20c/My+Page.html?x=1&y=2"));
        const SiteApiUrlResult r4 = expandSiteApiTemplate(
            QStringLiteral("{scheme}://{host}/{seg:0}/{title}?q={query}"), doc);
        QVERIFY(r4.error.isEmpty());
        QCOMPARE(r4.url, QStringLiteral("https://h/a/My%20Page?q=x=1&y=2"));
        // 无占位符原样返回
        const SiteApiUrlResult r5 = expandSiteApiTemplate(QStringLiteral("http://h/plain"), page);
        QVERIFY(r5.error.isEmpty());
        QCOMPARE(r5.url, QStringLiteral("http://h/plain"));
    }

    // ---- T-1012：ConversationFormat 纯函数层（拆分后可独立单测）----
    void convFormatUtf8Prefix()
    {
        QCOMPARE(utf8PrefixLen(QByteArray("abc")), 3);
        // "汉" = 3 字节；截掉最后 1 字节落在字符中间 → 回退到完整字符边界
        const QByteArray han = QString::fromUtf8("汉").toUtf8();
        QCOMPARE(utf8PrefixLen(han.left(2)), 0);
        QCOMPARE(utf8PrefixLen(han), 3);
    }
    void convFormatClipSummary()
    {
        QCOMPARE(clipSummary(QStringLiteral("短"), 10), QStringLiteral("短"));
        const QString longS = QStringLiteral("abcdefghij");
        QCOMPARE(clipSummary(longS, 4), QStringLiteral("abcd…"));
    }
    void convFormatSearchSnippet()
    {
        const QString content = QStringLiteral("line1\nline2 关键词 line3");
        const QString s = searchSnippet(content, QStringLiteral("关键词"));
        QVERIFY(!s.contains('\n'));
        QVERIFY(s.contains(QStringLiteral("关键词")));
    }
    void convFormatNormalizePath()
    {
        QCOMPARE(normalizeLocalPath(QStringLiteral("file:///C:/a/b.txt")), QStringLiteral("C:/a/b.txt"));
        QCOMPARE(normalizeLocalPath(QStringLiteral("C:/a//b.txt")), QStringLiteral("C:/a/b.txt"));
    }
    void convFormatExtLists()
    {
        QVERIFY(imageExts().contains(QStringLiteral("png")));
        QVERIFY(docExts().contains(QStringLiteral("docx")));
        QVERIFY(binaryExts().contains(QStringLiteral("zip")));
        QVERIFY(looksLikeTextExt(QStringLiteral("md")));
        QVERIFY(!looksLikeTextExt(QStringLiteral("png")));
    }
    void convFormatClassifyMissing()
    {
        bool isImage = true; QString err;
        const QJsonObject m = classifyOnePath(QStringLiteral("C:/no/such/file.xyz"), &isImage, &err);
        QCOMPARE(m.value("kind").toString(), QStringLiteral("missing"));
        QVERIFY(!isImage);
        QVERIFY(!err.isEmpty());
    }
    // T-1021（D-131）：出站消息归一化——全部 system 合并为一条置顶（vLLM/Qwen3 只收单条且最前）
    void convFormatNormalizeOutgoing()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        auto usr = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("user"); m.content = t; return m; };
        auto asst = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("assistant"); m.content = t; return m; };
        auto toolMsg = [](const QString &t) {
            ChatMessage m; m.role = QStringLiteral("tool"); m.content = t; m.toolCallId = QStringLiteral("c1"); return m;
        };

        // ① 末尾 system（飞书桥场景）→ 合并置顶，只剩一条 system
        {
            QList<ChatMessage> in;
            in << sys(QStringLiteral("主系统提示")) << usr(QStringLiteral("查询本月工时"))
               << sys(QStringLiteral("飞书上下文：本月工时 168h"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            QCOMPARE(out.size(), 2);
            QCOMPARE(out.first().role, QStringLiteral("system"));
            QCOMPARE(out.at(1).role, QStringLiteral("user"));
            int sysCount = 0;
            for (const ChatMessage &m : out)
                if (m.role == QStringLiteral("system")) ++sysCount;
            QCOMPARE(sysCount, 1);
            QVERIFY(out.first().content.contains(QStringLiteral("主系统提示")));
            QVERIFY(out.first().content.contains(QStringLiteral("飞书上下文")));
        }
        // ② 两条 system 都在开头 → 合并成一条（vLLM 两条开头也 400）
        {
            QList<ChatMessage> in;
            in << sys(QStringLiteral("A")) << sys(QStringLiteral("B")) << usr(QStringLiteral("hi"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            QCOMPARE(out.size(), 2);
            QCOMPARE(out.first().role, QStringLiteral("system"));
            QCOMPARE(out.first().content, QStringLiteral("A\nB"));
            QCOMPARE(out.at(1).content, QStringLiteral("hi"));
        }
        // ③ 无 system → 原样返回，user/assistant/tool 顺序与条数不变
        {
            QList<ChatMessage> in;
            in << usr(QStringLiteral("u1")) << asst(QStringLiteral("a1")) << toolMsg(QStringLiteral("r1"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            QCOMPARE(out.size(), 3);
            QCOMPARE(out.at(0).role, QStringLiteral("user"));
            QCOMPARE(out.at(1).role, QStringLiteral("assistant"));
            QCOMPARE(out.at(2).role, QStringLiteral("tool"));
            QCOMPARE(out.at(2).toolCallId, QStringLiteral("c1"));
        }
        // ④ 空 system 丢弃（不造空消息）；空白 system 也不算内容
        {
            QList<ChatMessage> in;
            in << sys(QStringLiteral("  ")) << usr(QStringLiteral("hi"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            QCOMPARE(out.size(), 1);
            QCOMPARE(out.first().role, QStringLiteral("user"));
        }
        // ⑤ 空列表 → 空
        QVERIFY(normalizeOutgoingMessages(QList<ChatMessage>()).isEmpty());
        // ⑥ 多条 system 在中间/末尾混排 → 全部合并置顶，其余顺序不变
        {
            QList<ChatMessage> in;
            in << usr(QStringLiteral("u1")) << sys(QStringLiteral("S1"))
               << asst(QStringLiteral("a1")) << sys(QStringLiteral("S2"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            QCOMPARE(out.size(), 3);
            QCOMPARE(out.at(0).role, QStringLiteral("system"));
            QCOMPARE(out.at(0).content, QStringLiteral("S1\nS2"));
            QCOMPARE(out.at(1).content, QStringLiteral("u1"));
            QCOMPARE(out.at(2).content, QStringLiteral("a1"));
        }
    }
    // T-1021（D-131）：system 上下文并入——有 system 并首条，无 system 最前插一条，空文本原样
    void convFormatAppendSystemContext()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        auto usr = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("user"); m.content = t; return m; };

        // ① 已有 system 在最前 → 并进首条（换行连接），条数不变
        {
            QList<ChatMessage> in;
            in << sys(QStringLiteral("主系统提示")) << usr(QStringLiteral("查询本月工时"));
            const QList<ChatMessage> out = appendSystemContext(in, QStringLiteral("飞书上下文：本月工时 168h"));
            QCOMPARE(out.size(), 2);
            QCOMPARE(out.first().role, QStringLiteral("system"));
            QCOMPARE(out.first().content, QStringLiteral("主系统提示\n飞书上下文：本月工时 168h"));
            QCOMPARE(out.at(1).content, QStringLiteral("查询本月工时"));
        }
        // ② 无 system → 最前补一条，其余顺序不变
        {
            QList<ChatMessage> in;
            in << usr(QStringLiteral("u1"));
            const QList<ChatMessage> out = appendSystemContext(in, QStringLiteral("上下文"));
            QCOMPARE(out.size(), 2);
            QCOMPARE(out.at(0).role, QStringLiteral("system"));
            QCOMPARE(out.at(0).content, QStringLiteral("上下文"));
            QCOMPARE(out.at(1).content, QStringLiteral("u1"));
        }
        // ③ 空/空白文本 → 原样返回（不造空 system）
        {
            QList<ChatMessage> in;
            in << usr(QStringLiteral("u1"));
            const QList<ChatMessage> out = appendSystemContext(in, QStringLiteral("  "));
            QCOMPARE(out.size(), 1);
            QCOMPARE(out.at(0).role, QStringLiteral("user"));
        }
    }
    // T-1022（D-132）：思考标签切分四态——闭合/只有闭合/未闭合/无标签 + 前后缀拼接
    void convFormatSplitThinkOut()
    {
        // ① 闭合：thinking 在标签之间，answer 是标签外文本
        {
            const ThinkSplit r = splitThinkOut(QStringLiteral("<think>先查工时再回答</think>本月工时 168 小时"));
            QVERIFY(r.hasThink);
            QCOMPARE(r.thinking, QStringLiteral("先查工时再回答"));
            QCOMPARE(r.answer, QStringLiteral("本月工时 168 小时"));
        }
        // ② 只有闭合标签（未见起始标签）：之前全部是思考，之后是正文
        {
            const ThinkSplit r = splitThinkOut(QStringLiteral("推理过程</think>正文"));
            QVERIFY(r.hasThink);
            QCOMPARE(r.thinking, QStringLiteral("推理过程"));
            QCOMPARE(r.answer, QStringLiteral("正文"));
        }
        // ③ 只有起始标签（流式未闭合中间态）：全部是思考，answer 为空（正常中间态）
        {
            const ThinkSplit r = splitThinkOut(QStringLiteral("<think>还在想"));
            QVERIFY(r.hasThink);
            QCOMPARE(r.thinking, QStringLiteral("还在想"));
            QVERIFY(r.answer.isEmpty());
        }
        // ④ 无标签：原样返回，不裁剪
        {
            const ThinkSplit r = splitThinkOut(QStringLiteral("  纯正文 <b>x</b>  "));
            QVERIFY(!r.hasThink);
            QVERIFY(r.thinking.isEmpty());
            QCOMPARE(r.answer, QStringLiteral("  纯正文 <b>x</b>  "));
        }
        // ⑤ 标签外有前后缀：answer = 前缀 + 后缀（trimmed）
        {
            const ThinkSplit r = splitThinkOut(QStringLiteral("前言<think>想</think>后记"));
            QVERIFY(r.hasThink);
            QCOMPARE(r.thinking, QStringLiteral("想"));
            QCOMPARE(r.answer, QStringLiteral("前言后记"));
        }
    }
    // T-1022（D-132）：落盘最终形态——思考进 reasoning、content 只留正文；只有思考时回退正文
    void convFormatFinalizeAssistantOutput()
    {
        // ① 正常：content=正文，reasoning=思考
        {
            const ThinkFinal f = finalizeAssistantOutput(QStringLiteral("<think>思考段</think>正文段"),
                                                         QString());
            QCOMPARE(f.content, QStringLiteral("正文段"));
            QCOMPARE(f.reasoning, QStringLiteral("思考段"));
        }
        // ② 已有 reasoning（reasoning 字段链路）→ 换行合并，不覆盖
        {
            const ThinkFinal f = finalizeAssistantOutput(QStringLiteral("<think>思考段</think>正文段"),
                                                         QStringLiteral("已有思考"));
            QCOMPARE(f.content, QStringLiteral("正文段"));
            QCOMPARE(f.reasoning, QStringLiteral("已有思考\n思考段"));
        }
        // ③ 只有思考没有正文：content 回退为思考（不落空回复），reasoning 不重复记
        {
            const ThinkFinal f = finalizeAssistantOutput(QStringLiteral("<think>只有思考</think>"),
                                                         QString());
            QCOMPARE(f.content, QStringLiteral("只有思考"));
            QVERIFY(f.reasoning.isEmpty());
        }
        // ④ 无标签：原样保留（content=raw，reasoning=existing）
        {
            const ThinkFinal f = finalizeAssistantOutput(QStringLiteral("无标签正文"),
                                                         QStringLiteral("r"));
            QCOMPARE(f.content, QStringLiteral("无标签正文"));
            QCOMPARE(f.reasoning, QStringLiteral("r"));
        }
    }
    // T-1024（D-134）：步骤时间线兜底/清洗——有 steps 用 steps；旧消息由 reasoning+tools 组装；都空为空
    void convFormatNormalizeSteps()
    {
        // ① 有 steps：清洗未知 kind、缺省 ms 归零、tool 缺 ok 视为成功
        {
            QJsonArray raw;
            QJsonObject a;
            a.insert(QStringLiteral("kind"), QStringLiteral("think"));
            a.insert(QStringLiteral("text"), QStringLiteral("想一下"));
            a.insert(QStringLiteral("ms"), 1200);
            raw.append(a);
            QJsonObject b;
            b.insert(QStringLiteral("kind"), QStringLiteral("tool"));
            b.insert(QStringLiteral("name"), QStringLiteral("read_file"));
            b.insert(QStringLiteral("args"), QStringLiteral("{}"));
            b.insert(QStringLiteral("result"), QStringLiteral("ok"));
            b.insert(QStringLiteral("ok"), false);
            b.insert(QStringLiteral("ms"), -5);
            raw.append(b);
            QJsonObject c;
            c.insert(QStringLiteral("kind"), QStringLiteral("tool"));
            c.insert(QStringLiteral("name"), QStringLiteral("list_tasks"));
            raw.append(c);
            QJsonObject d;
            d.insert(QStringLiteral("kind"), QStringLiteral("unknown"));
            raw.append(d);
            const QJsonArray out = normalizeSteps(raw, QStringLiteral("旧思考"), QJsonArray());
            QCOMPARE(out.size(), 3);
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("think"));
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("ms")).toInt(), 1200);
            QCOMPARE(out.at(1).toObject().value(QStringLiteral("ok")).toBool(), false);
            QCOMPARE(out.at(1).toObject().value(QStringLiteral("ms")).toInt(), 0);
            QCOMPARE(out.at(2).toObject().value(QStringLiteral("ok")).toBool(), true);
            QCOMPARE(out.at(2).toObject().value(QStringLiteral("ms")).toInt(), 0);
        }
        // ② 旧消息：无 steps → reasoning 组 1 个 think 步 + 每条 tools 组 1 个 tool 步（ms=0）
        {
            QJsonArray tools;
            QJsonObject t;
            t.insert(QStringLiteral("name"), QStringLiteral("web_read"));
            t.insert(QStringLiteral("args"), QStringLiteral("{\"url\":\"x\"}"));
            t.insert(QStringLiteral("result"), QStringLiteral("r"));
            t.insert(QStringLiteral("ok"), true);
            tools.append(t);
            const QJsonArray out = normalizeSteps(QJsonArray(), QStringLiteral("旧思考"), tools);
            QCOMPARE(out.size(), 2);
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("think"));
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("旧思考"));
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("ms")).toInt(), 0);
            QCOMPARE(out.at(1).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("tool"));
            QCOMPARE(out.at(1).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("web_read"));
            QCOMPARE(out.at(1).toObject().value(QStringLiteral("ms")).toInt(), 0);
        }
        // ③ 都没有：空数组（不造空步骤）
        {
            const QJsonArray out = normalizeSteps(QJsonArray(), QStringLiteral("   "), QJsonArray());
            QVERIFY(out.isEmpty());
        }
        // ④ 只有 tools 没有 reasoning：只出 tool 步（不造空 think 步）
        {
            QJsonArray tools;
            QJsonObject t;
            t.insert(QStringLiteral("name"), QStringLiteral("read_file"));
            tools.append(t);
            const QJsonArray out = normalizeSteps(QJsonArray(), QString(), tools);
            QCOMPARE(out.size(), 1);
            QCOMPARE(out.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("tool"));
        }
    }
    // T-1024（D-134）：步骤时间线顺序与封口——思考→工具→思考、mergeReasoning 不重复、用时封顶
    void toolLoopStepsOrderAndSeal()
    {
        ToolLoopController loop(nullptr);
        // reasoning 字段链路：增量累积 → sealLiveThink 封口成一步（并入兼容字段）
        loop.appendReasoning(QStringLiteral("r1 "));
        loop.appendReasoning(QStringLiteral("r2"));
        loop.sealLiveThink(true);
        QCOMPARE(loop.pendingSteps().size(), 1);
        QCOMPARE(loop.pendingSteps().at(0).toObject().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("think"));
        QCOMPARE(loop.pendingSteps().at(0).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("r1 r2"));
        QCOMPARE(loop.pendingReasoning(), QStringLiteral("r1 r2"));
        // 空思考不产生步骤
        loop.appendThinkStep(QStringLiteral("   "), 100, true);
        loop.sealLiveThink(true);
        QCOMPARE(loop.pendingSteps().size(), 1);
        // 中途工具轮次：<think> 封口（mergeReasoning=true）→ 工具步接在后面
        loop.sealStreamingThink(QStringLiteral("<think>t2 思考</think>答案"), true);
        QJsonObject tool;
        tool.insert(QStringLiteral("name"), QStringLiteral("read_file"));
        tool.insert(QStringLiteral("args"), QStringLiteral("{}"));
        tool.insert(QStringLiteral("result"), QStringLiteral("done"));
        tool.insert(QStringLiteral("ok"), true);
        loop.appendToolStep(tool, 400);
        QCOMPARE(loop.pendingSteps().size(), 3);
        QCOMPARE(loop.pendingSteps().at(1).toObject().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("think"));
        QCOMPARE(loop.pendingSteps().at(1).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("t2 思考"));
        QCOMPARE(loop.pendingSteps().at(2).toObject().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("tool"));
        QCOMPARE(loop.pendingSteps().at(2).toObject().value(QStringLiteral("ms")).toInt(), 400);
        QCOMPARE(loop.pendingToolSteps().size(), 1);
        QCOMPARE(loop.pendingReasoning(), QStringLiteral("r1 r2\nt2 思考"));
        // 无标签且无 live 缓冲：不产生步骤
        loop.sealStreamingThink(QStringLiteral("plain answer"), true);
        QCOMPARE(loop.pendingSteps().size(), 3);
        // 用时封顶（1 小时）与负值归零
        loop.appendThinkStep(QStringLiteral("long"), 999999999, false);
        QCOMPARE(loop.pendingSteps().last().toObject().value(QStringLiteral("ms")).toInt(), 3600 * 1000);
        loop.appendThinkStep(QStringLiteral("neg"), -5, false);
        QCOMPARE(loop.pendingSteps().last().toObject().value(QStringLiteral("ms")).toInt(), 0);
        // 新一轮清空
        loop.clearTurnMeta();
        QVERIFY(loop.pendingSteps().isEmpty());
        QVERIFY(loop.pendingToolSteps().isEmpty());
        QVERIFY(loop.pendingReasoning().isEmpty());
    }

    // ---- T-1033（D-138）：流式复读尾部检测——正例命中 / 负例不误报 ----
    void convFormatRepeatTail()
    {
        // 正例①：≥20 字单行块连续 6 次
        const QString line = QStringLiteral("我正在读取目录并查看其中的文件列表并等待结果返回");
        QVERIFY(line.size() >= 20);
        RepeatTail r = detectRepeatTail(line.repeated(6));
        QVERIFY(r.repeated);
        QVERIFY(r.repeatCount >= 3);
        QVERIFY(r.blockLen > 0);
        // 正例②：小周期（单字/双字）——需跨度足够大
        QVERIFY(detectRepeatTail(QString(QStringLiteral("哈")).repeated(300)).repeated);
        QVERIFY(detectRepeatTail(QStringLiteral("ab").repeated(200)).repeated);
        // 正例③：较大块（约 60 字）连续 3 次
        QString big;
        for (int i = 0; i < 6; ++i)
            big += QStringLiteral("这一段是用来凑长度的说明文字第%1句，").arg(i);
        QVERIFY(big.size() >= 60);
        QVERIFY(detectRepeatTail(big + big + big).repeated);
        // 正例④：多行块（2 行一块）连续 ≥3 次
        const QString ml = QStringLiteral("第一行：读取文件 A 的内容如下说明\n第二行：继续查看目录里其余的文件");
        QVERIFY(detectRepeatTail((ml + QLatin1Char('\n')).repeated(4)).repeated);
        // 负例①：只重复 2 次（未达阈值）
        QVERIFY(!detectRepeatTail(line + line).repeated);
        // 负例②：正常多行不同内容
        QString normal;
        for (int i = 0; i < 20; ++i)
            normal += QStringLiteral("第 %1 条不同内容，各不相同。\n").arg(i);
        QVERIFY(!detectRepeatTail(normal).repeated);
        // 负例③：分隔线 / 表格短行重复不误报
        QVERIFY(!detectRepeatTail(QStringLiteral("结果如下：\n") + QStringLiteral("------\n").repeated(20)).repeated);
        QVERIFY(!detectRepeatTail(QStringLiteral("| 名称 | 值 |\n") + QStringLiteral("| a | b |\n").repeated(5)).repeated);
        // 负例④：短文本不够阈值
        QVERIFY(!detectRepeatTail(QStringLiteral("好的好的")).repeated);
        QVERIFY(!detectRepeatTail(QString()).repeated);
    }

    // ---- T-1033（D-138）：伪工具调用识别——各形态命中 / 讲解文字与未知工具不误报 ----
    void convFormatPseudoToolCall()
    {
        const QStringList tools = {QStringLiteral("list_dir"), QStringLiteral("read_file"),
                                   QStringLiteral("list_tasks")};
        // ① <tool_call> 标签
        QVERIFY(looksLikePseudoToolCall(
            QStringLiteral("<tool_call>{\"name\":\"list_dir\",\"arguments\":{}}</tool_call>"), tools));
        // ② 括号标记 + 已知工具名
        QVERIFY(looksLikePseudoToolCall(
            QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）"), tools));
        QVERIFY(looksLikePseudoToolCall(QStringLiteral("（下一步）read_file"), tools));
        // ③ 已知工具名 + 括号参数
        QVERIFY(looksLikePseudoToolCall(QStringLiteral("list_dir (path: \"C:/tmp\")"), tools));
        // ④ JSON 形态
        QVERIFY(looksLikePseudoToolCall(
            QStringLiteral("{\"name\":\"read_file\",\"arguments\":{\"path\":\"a.txt\"}}"), tools));
        QVERIFY(looksLikePseudoToolCall(
            QStringLiteral("好的，{\"tool_calls\":[{\"name\":\"list_tasks\"}]}"), tools));
        // 负例①：未知工具名 + 括号标记不触发
        QVERIFY(!looksLikePseudoToolCall(QStringLiteral("（执行）unknown_tool (path: \"x\")"), tools));
        QVERIFY(!looksLikePseudoToolCall(QStringLiteral("{\"name\":\"not_a_tool\",\"arguments\":{}}"), tools));
        // 负例②：普通讲解性文字不触发
        QVERIFY(!looksLikePseudoToolCall(
            QStringLiteral("工具调用（function calling）会生成 tool_calls 字段，"
                           "每个调用包含 name 与 arguments 两个键；这里的 list_dir 只是举例说明，不是真的操作。"),
            tools));
        // 负例③：已知工具名但没成调用形态
        QVERIFY(!looksLikePseudoToolCall(QStringLiteral("list_dir 是列出目录的工具，用来查看文件。"), tools));
        // 负例④：无工具名列表时普通文字不触发
        QVERIFY(!looksLikePseudoToolCall(QStringLiteral("（执行）list_dir (path: \"x\")"), QStringList()));
        QVERIFY(!looksLikePseudoToolCall(QStringLiteral("普通正常回答，没有任何工具调用。"), tools));
    }

    // ---- T-1033（D-138）：工具调用签名归一化——键序/空白差异等价、工具名与参数区分 ----
    void convFormatToolSignature()
    {
        QCOMPARE(canonicalJsonArgs(QStringLiteral("{\"b\":1, \"a\":2}")),
                 canonicalJsonArgs(QStringLiteral("{\"a\": 2, \"b\": 1}")));
        QCOMPARE(canonicalJsonArgs(QStringLiteral("  {\"x\":{\"d\":1,\"c\":[2,1]}}  ")),
                 canonicalJsonArgs(QStringLiteral("{\"x\":{\"c\":[2,1],\"d\":1}}")));
        QCOMPARE(canonicalJsonArgs(QString()), QStringLiteral("{}"));
        QCOMPARE(canonicalJsonArgs(QStringLiteral("  not json ")), QStringLiteral("not json"));
        QVERIFY(canonicalJsonArgs(QStringLiteral("{\"a\":1}")) != canonicalJsonArgs(QStringLiteral("{\"a\":2}")));
        QCOMPARE(toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{\"b\":1,\"a\":2}")),
                 toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{\"a\":2,\"b\":1}")));
        QVERIFY(toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{}"))
                != toolCallSignature(QStringLiteral("read_file"), QStringLiteral("{}")));
        QVERIFY(toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{}"))
                != toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{\"path\":\"x\"}")));
    }

    // ---- T-1033（D-138）：同签名熔断（阈值 3）与继续后预算重置 / 轮数上限仍为 20 ----
    void toolLoopRepeatFuse()
    {
        CapabilityBus bus;
        QAtomicInt handlerCalls(0);
        CapabilityBus::ToolSpec spec;
        spec.name = QStringLiteral("list_tasks");
        spec.title = QStringLiteral("查任务");
        spec.description = QStringLiteral("d");
        spec.handler = [&handlerCalls](const QJsonObject &) {
            handlerCalls.fetchAndAddOrdered(1);
            QJsonObject r;
            r.insert(QStringLiteral("ok"), true);
            r.insert(QStringLiteral("result"), QStringLiteral("任务列表"));
            return r;
        };
        bus.registerTool(spec);

        ToolLoopController loop(&bus);
        int nextChatId = 100;
        int activeReq = 1;
        QList<int> chatIds;
        loop.setBusy([](bool) {});
        loop.setError([](const QString &) {});
        loop.setToolsJson([]() { return QJsonArray(); });
        loop.setStreamingClear([]() {});
        loop.setContext(QList<ChatMessage>{ChatMessage{QStringLiteral("user"), QStringLiteral("查任务"), {}, {}, {}}});
        loop.setChat([&](const QList<ChatMessage> &, const QJsonArray &) {
            const int id = ++nextChatId;
            chatIds.append(id);
            return id;
        });
        QObject::connect(&loop, &ToolLoopController::activeRequestChanged, &loop,
                         [&activeReq](int id) { activeReq = id; });
        auto toolCall = [](const QString &args) {
            ToolCall tc;
            tc.id = QStringLiteral("c");
            tc.name = QStringLiteral("list_tasks");
            tc.arguments = args;
            return tc;
        };
        auto feed = [&](const QString &args) {
            loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(args)}, activeReq);
            QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0 || loop.toolLimitReached(), 2000);
        };
        // 第 1 次：执行；第 2 次（同签名）：执行；第 3 次（同签名）：熔断、不执行该批
        feed(QStringLiteral("{}"));
        QTRY_VERIFY_WITH_TIMEOUT(handlerCalls.loadAcquire() == 1, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0, 2000);
        feed(QStringLiteral("{}"));
        QTRY_VERIFY_WITH_TIMEOUT(handlerCalls.loadAcquire() == 2, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0, 2000);
        loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(QStringLiteral("{}"))}, activeReq);
        QVERIFY(loop.toolLimitReached());
        QCOMPARE(loop.toolLimitReason(), QStringLiteral("repeat"));
        QTest::qWait(80);
        QCOMPARE(handlerCalls.loadAcquire(), 2);   // 熔断的那批不执行
        // 继续：计数清零、重新给预算（原行为保留）
        QVERIFY(loop.continueToolLoop());
        QVERIFY(!loop.toolLimitReached());
        QVERIFY(loop.toolLimitReason().isEmpty());
        activeReq = chatIds.isEmpty() ? 0 : chatIds.last();
        QVERIFY(activeReq != 0);
        // 继续后：同签名再调 2 次不熔断（阈值 3 重新计数），第 3 次才熔断
        loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(QStringLiteral("{}"))}, activeReq);
        QTRY_VERIFY_WITH_TIMEOUT(handlerCalls.loadAcquire() == 3, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0, 2000);
        loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(QStringLiteral("{}"))}, activeReq);
        QTRY_VERIFY_WITH_TIMEOUT(handlerCalls.loadAcquire() == 4, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0, 2000);
        QVERIFY(!loop.toolLimitReached());
        loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(QStringLiteral("{}"))}, activeReq);
        QVERIFY(loop.toolLimitReached());
        QCOMPARE(loop.toolLimitReason(), QStringLiteral("repeat"));
        // 轮数上限仍为 20：不同参数（签名各异）连喂 20 轮，第 21 次触发 rounds
        loop.cancel();
        activeReq = 1;
        handlerCalls.storeRelease(0);
        for (int i = 0; i < 20; ++i) {
            loop.onToolCalls(activeReq,
                             QList<ToolCall>{toolCall(QStringLiteral("{\"page\":%1}").arg(i))},
                             activeReq);
            QTRY_VERIFY_WITH_TIMEOUT(activeReq != 0, 2000);
        }
        QCOMPARE(handlerCalls.loadAcquire(), 20);
        QVERIFY(!loop.toolLimitReached());
        loop.onToolCalls(activeReq, QList<ToolCall>{toolCall(QStringLiteral("{\"page\":99}"))},
                         activeReq);
        QVERIFY(loop.toolLimitReached());
        QCOMPARE(loop.toolLimitReason(), QStringLiteral("rounds"));
        // 模拟注入：reached=true → rounds；false → 原因清空
        loop.injectToolLimitForTest(false);
        QVERIFY(!loop.toolLimitReached());
        QVERIFY(loop.toolLimitReason().isEmpty());
        loop.injectToolLimitForTest(true);
        QVERIFY(loop.toolLimitReached());
        QCOMPARE(loop.toolLimitReason(), QStringLiteral("rounds"));
    }

    // ---- T-1038（D-143）：上下文治理——历史预算裁剪 + 较早消息摘要压缩 ----
    // ① 无治理：条数 ≤ 上限 且 总字符 ≤ 预算 → 原样返回（不截断、不摘要、计数为 0）
    void contextBudgetNoop()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        auto usr = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("user"); m.content = t; return m; };
        auto asst = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("assistant"); m.content = t; return m; };
        QList<ChatMessage> in;
        in << sys(QStringLiteral("系统提示")) << usr(QStringLiteral("你好")) << asst(QStringLiteral("在的"));
        const ContextBudgetResult r = applyContextBudget(in);
        QCOMPARE(r.messages.size(), 3);
        QCOMPARE(r.messages.at(0).role, QStringLiteral("system"));
        QCOMPARE(r.messages.at(0).content, QStringLiteral("系统提示"));
        QCOMPARE(r.messages.at(1).content, QStringLiteral("你好"));
        QCOMPARE(r.messages.at(2).content, QStringLiteral("在的"));
        QCOMPARE(r.keptCount, 2);
        QCOMPARE(r.droppedCount, 0);
        QCOMPARE(r.clippedCount, 0);
        QVERIFY(!r.messages.at(0).content.contains(QStringLiteral("摘要")));
        // 正好等于上限（20 条、12000 字符）也走 noop
        QList<ChatMessage> edge;
        edge << sys(QStringLiteral("S"));
        for (int i = 0; i < 20; ++i)
            edge << usr(QString(600, QLatin1Char('x')));   // 20 × 600 = 12000
        const ContextBudgetResult re = applyContextBudget(edge);
        QCOMPARE(re.keptCount, 20);
        QCOMPARE(re.droppedCount, 0);
        QCOMPARE(re.clippedCount, 0);
        QCOMPARE(re.messages.size(), 21);
    }

    // ② 超条数上限：只留最近 N 条（默认 20），更早的整条丢弃并计入摘要条数
    void contextBudgetCountCap()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        QList<ChatMessage> in;
        in << sys(QStringLiteral("S"));
        for (int i = 0; i < 40; ++i) {
            ChatMessage m;
            m.role = (i % 2 == 0) ? QStringLiteral("user") : QStringLiteral("assistant");
            m.content = QStringLiteral("消息%1").arg(i);
            in << m;
        }
        const ContextBudgetResult r = applyContextBudget(in);
        QCOMPARE(r.keptCount, 20);
        QCOMPARE(r.droppedCount, 20);
        QCOMPARE(r.messages.size(), 21);                      // 1 system + 20 历史
        QCOMPARE(r.messages.at(0).role, QStringLiteral("system"));
        QVERIFY(r.messages.at(0).content.contains(QStringLiteral("较早 20 条已省略")));
        QCOMPARE(r.messages.at(1).content, QStringLiteral("消息20"));   // 更早的 0..19 被丢
        QCOMPARE(r.messages.last().content, QStringLiteral("消息39"));
        // 自定义上限 N=5：保留最近 5 条、丢 35 条
        ContextBudget b;
        b.maxMessages = 5;
        const ContextBudgetResult r5 = applyContextBudget(in, b);
        QCOMPARE(r5.keptCount, 5);
        QCOMPARE(r5.droppedCount, 35);
        QCOMPARE(r5.messages.size(), 6);
        QCOMPARE(r5.messages.at(1).content, QStringLiteral("消息35"));
    }

    // ③ 超字符预算：从倒数第二条由近到远累计；单条超 3000 截头并附说明；放不下的整条丢弃
    void contextBudgetCharCap()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        // (a) 单条超单条上限 → 截头 + 说明（在总预算已被触发的路径上生效）
        {
            ContextBudget b;
            b.maxTotalChars = 5000;   // 5000 + 4 字符 > 预算 → 不再 noop
            QList<ChatMessage> in;
            in << sys(QStringLiteral("S"));
            ChatMessage usr;
            usr.role = QStringLiteral("user");
            usr.content = QString(5000, QLatin1Char('a'));
            ChatMessage asst;
            asst.role = QStringLiteral("assistant");
            asst.content = QStringLiteral("短答");
            in << usr << asst;
            const ContextBudgetResult r = applyContextBudget(in, b);
            QCOMPARE(r.clippedCount, 1);
            QCOMPARE(r.droppedCount, 0);
            QCOMPARE(r.keptCount, 2);
            const QString kept = r.messages.at(1).content;
            QVERIFY(kept.startsWith(QString(3000, QLatin1Char('a'))));
            QVERIFY(kept.contains(QStringLiteral("5000")));
            QVERIFY(kept.contains(QStringLiteral("3000")));
            QVERIFY(kept.size() > 3000);
            QCOMPARE(r.messages.last().content, QStringLiteral("短答"));
        }
        // (b) 总字符预算：4000 预算下，两条 3000 字符的较早消息只能留更近那条，更早整条丢弃
        {
            ContextBudget b;
            b.maxTotalChars = 4000;
            QList<ChatMessage> in;
            in << sys(QStringLiteral("S"));
            ChatMessage m0; m0.role = QStringLiteral("user"); m0.content = QString(3000, QLatin1Char('a'));
            ChatMessage m1; m1.role = QStringLiteral("assistant"); m1.content = QString(3000, QLatin1Char('b'));
            ChatMessage m2; m2.role = QStringLiteral("user"); m2.content = QStringLiteral("最后一条");
            in << m0 << m1 << m2;
            const ContextBudgetResult r = applyContextBudget(in, b);
            QCOMPARE(r.clippedCount, 0);
            QCOMPARE(r.keptCount, 2);
            QCOMPARE(r.droppedCount, 1);
            QCOMPARE(r.messages.at(1).content, QString(3000, QLatin1Char('b')));
            QCOMPARE(r.messages.last().content, QStringLiteral("最后一条"));
            QVERIFY(r.messages.at(0).content.contains(QStringLiteral("较早 1 条已省略")));
        }
        // (c) 预算耗尽：无任何较早消息放得下时全部丢弃，仅剩 system + 最后一条
        {
            ContextBudget b;
            b.maxTotalChars = 50;
            QList<ChatMessage> in;
            in << sys(QStringLiteral("S"));
            ChatMessage m0; m0.role = QStringLiteral("user"); m0.content = QString(100, QLatin1Char('a'));
            ChatMessage m1; m1.role = QStringLiteral("assistant"); m1.content = QString(100, QLatin1Char('b'));
            ChatMessage m2; m2.role = QStringLiteral("user");
            m2.content = QStringLiteral("最后一条很长很长") + QString(80, QLatin1Char('c'));
            in << m0 << m1 << m2;
            const ContextBudgetResult r = applyContextBudget(in, b);
            QCOMPARE(r.keptCount, 1);
            QCOMPARE(r.droppedCount, 2);
            QCOMPARE(r.messages.size(), 2);
            QCOMPARE(r.messages.last().content, m2.content);   // 最后一条原样
        }
    }

    // ④ 最近一条硬豁免：64KB 附件注入不受总预算与单条上限影响
    void contextBudgetKeepsLast()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        QList<ChatMessage> in;
        in << sys(QStringLiteral("S"));
        for (int i = 0; i < 30; ++i) {
            ChatMessage m;
            m.role = (i % 2 == 0) ? QStringLiteral("user") : QStringLiteral("assistant");
            m.content = QString(2000, QLatin1Char('x'));
            in << m;
        }
        ChatMessage last;
        last.role = QStringLiteral("user");
        last.content = QStringLiteral("看看这个文件\n") + QString(65536, QLatin1Char('L'));
        in << last;
        ContextBudget b;
        b.maxTotalChars = 100;   // 极端小预算：最后一条仍必须原样
        const ContextBudgetResult r = applyContextBudget(in, b);
        QCOMPARE(r.messages.last().role, QStringLiteral("user"));
        QCOMPARE(r.messages.last().content, last.content);
        QVERIFY(r.messages.last().content.endsWith(QString(65536, QLatin1Char('L'))));
        QCOMPARE(r.messages.last().content.size(), last.content.size());
        QVERIFY(r.droppedCount >= 30);   // 较早消息全部因预算不足被丢
        // 最后一条带图片路径也必须原样保留（含 imagePaths）
        ChatMessage lastImg;
        lastImg.role = QStringLiteral("user");
        lastImg.content = QStringLiteral("看图");
        lastImg.imagePaths << QStringLiteral("C:/tmp/a.png");
        QList<ChatMessage> in2;
        in2 << sys(QStringLiteral("S")) << lastImg;
        const ContextBudgetResult r2 = applyContextBudget(in2, b);
        QCOMPARE(r2.messages.last().imagePaths, lastImg.imagePaths);
        QCOMPARE(r2.messages.last().content, lastImg.content);
    }

    // ⑤ 摘要生成：单行前缀 `用户: …` / `助手: …`、每条 ≤120 字符、总 ≤1200 字符、空内容跳过
    void contextBudgetSummary()
    {
        auto sys = [](const QString &t) { ChatMessage m; m.role = QStringLiteral("system"); m.content = t; return m; };
        QList<ChatMessage> in;
        in << sys(QStringLiteral("S"));
        // 25 条较长历史（trigger 条数上限 20 → 丢 5 条）+ 空内容消息
        for (int i = 0; i < 30; ++i) {
            ChatMessage m;
            m.role = (i % 2 == 0) ? QStringLiteral("user") : QStringLiteral("assistant");
            m.content = QStringLiteral("第%1条\n").arg(i) + QString(300, QLatin1Char('w'));
            in << m;
        }
        const ContextBudgetResult r = applyContextBudget(in);
        QCOMPARE(r.droppedCount, 10);
        const QString sysC = r.messages.at(0).content;
        const int headPos = sysC.indexOf(QStringLiteral("根据更早对话整理的摘要"));
        QVERIFY(headPos >= 0);
        QVERIFY(sysC.contains(QStringLiteral("较早 10 条已省略")));
        const QString block = sysC.mid(headPos);
        const QStringList lines = block.split(QLatin1Char('\n'));
        QVERIFY(lines.size() >= 2);
        QVERIFY(lines.at(0).contains(QStringLiteral("较早 10 条已省略")));
        for (int i = 1; i < lines.size(); ++i) {
            QVERIFY2(lines.at(i).startsWith(QStringLiteral("用户: "))
                         || lines.at(i).startsWith(QStringLiteral("助手: ")),
                     qPrintable(lines.at(i)));
            QVERIFY2(lines.at(i).size() <= 120, qPrintable(QString::number(lines.at(i).size())));
        }
        // 摘要整段 ≤ 1200 字符
        QVERIFY(block.size() <= 1200);
        // 从最近被丢弃者往回取：最早被丢的 0 号不应出现，最后被丢的 9 号应出现
        QVERIFY(lines.join(QLatin1Char('\n')).contains(QStringLiteral("第9条")));
        QVERIFY(!lines.join(QLatin1Char('\n')).contains(QStringLiteral("第0条")));
        // 空内容跳过：最靠近丢弃边界的空 assistant 消息不进摘要
        {
            ContextBudget b;
            b.maxMessages = 1;   // 只留最新一条 → 前两条整条丢弃，空内容的 assistant 不进摘要
            QList<ChatMessage> e;
            e << sys(QStringLiteral("S"));
            ChatMessage u0; u0.role = QStringLiteral("user"); u0.content = QStringLiteral("要保留的历史");
            ChatMessage a1; a1.role = QStringLiteral("assistant"); a1.content = QString();
            ChatMessage u2; u2.role = QStringLiteral("user"); u2.content = QStringLiteral("最新一条");
            e << u0 << a1 << u2;
            const ContextBudgetResult rr = applyContextBudget(e, b);
            QCOMPARE(rr.droppedCount, 2);
            const QString sc = rr.messages.at(0).content;
            QVERIFY(sc.contains(QStringLiteral("用户: 要保留的历史")));
            QVERIFY(!sc.contains(QStringLiteral("助手: ")));
        }
    }

    // ⑥ 摘要并入首条系统消息末尾：出站恰好一条 system 且置顶；多条 system 合为一条
    void contextBudgetMergedSystem()
    {
        QList<ChatMessage> in;
        ChatMessage s1; s1.role = QStringLiteral("system"); s1.content = QStringLiteral("主系统提示");
        ChatMessage s2; s2.role = QStringLiteral("system"); s2.content = QStringLiteral("补充上下文");
        in << s1 << s2;
        for (int i = 0; i < 25; ++i) {
            ChatMessage m;
            m.role = (i % 2 == 0) ? QStringLiteral("user") : QStringLiteral("assistant");
            m.content = QStringLiteral("历史%1").arg(i);
            in << m;
        }
        const ContextBudgetResult r = applyContextBudget(in);
        QCOMPARE(r.droppedCount, 5);
        int sysCount = 0;
        for (int i = 0; i < r.messages.size(); ++i) {
            if (r.messages.at(i).role == QLatin1String("system")) {
                ++sysCount;
                QCOMPARE(i, 0);   // 恰好一条且置顶
            }
        }
        QCOMPARE(sysCount, 1);
        const QString c = r.messages.at(0).content;
        QVERIFY(c.startsWith(QStringLiteral("主系统提示\n补充上下文")));
        QVERIFY(c.contains(QStringLiteral("根据更早对话整理的摘要（较早 5 条已省略）")));
        QCOMPARE(r.messages.at(1).role, QStringLiteral("assistant"));
        QCOMPARE(r.messages.at(1).content, QStringLiteral("历史5"));
        // 无 system 输入 + 无丢弃 → 不凭空造 system
        {
            QList<ChatMessage> only;
            ChatMessage u; u.role = QStringLiteral("user"); u.content = QStringLiteral("你好");
            only << u;
            const ContextBudgetResult r0 = applyContextBudget(only);
            QCOMPARE(r0.messages.size(), 1);
            QCOMPARE(r0.messages.at(0).role, QStringLiteral("user"));
        }
    }

    // ⑦ 摘要整段 1200 字符上限：行数很多时从最近被丢弃者往回取，超出预算的较旧行舍弃
    void contextBudgetSummaryBudget()
    {
        ChatMessage sys; sys.role = QStringLiteral("system"); sys.content = QStringLiteral("S");
        QList<ChatMessage> in;
        in << sys;
        for (int i = 0; i < 60; ++i) {
            ChatMessage m;
            m.role = QStringLiteral("user");
            m.content = QStringLiteral("第%1条消息 ").arg(i) + QString(300, QLatin1Char('q'));
            in << m;
        }
        const ContextBudgetResult r = applyContextBudget(in);
        QCOMPARE(r.droppedCount, 40);
        const QString sysC = r.messages.at(0).content;
        const int headPos = sysC.indexOf(QStringLiteral("根据更早对话整理的摘要"));
        QVERIFY(headPos >= 0);
        const QString block = sysC.mid(headPos);
        QVERIFY2(block.size() <= 1200, qPrintable(QString::number(block.size())));
        const QStringList lines = block.split(QLatin1Char('\n'));
        QVERIFY(lines.size() < 40);
        // 最近被丢的 39 号一定有；最早的 0 号因预算不足被舍弃
        QVERIFY(block.contains(QStringLiteral("第39条消息")));
        QVERIFY(!block.contains(QStringLiteral("第0条消息")));
    }

    // ⑧ 边界：空输入 / 只有 system / 单条历史 / 默认预算常量
    void contextBudgetEdges()
    {
        {
            const ContextBudgetResult r = applyContextBudget(QList<ChatMessage>());
            QVERIFY(r.messages.isEmpty());
            QCOMPARE(r.keptCount, 0);
            QCOMPARE(r.droppedCount, 0);
        }
        {
            ChatMessage sys; sys.role = QStringLiteral("system"); sys.content = QStringLiteral("只有系统");
            const ContextBudgetResult r = applyContextBudget(QList<ChatMessage>{sys});
            QCOMPARE(r.messages.size(), 1);
            QCOMPARE(r.messages.at(0).content, QStringLiteral("只有系统"));
            QCOMPARE(r.keptCount, 0);
        }
        {
            ChatMessage u; u.role = QStringLiteral("user"); u.content = QStringLiteral("单条");
            const ContextBudgetResult r = applyContextBudget(QList<ChatMessage>{u});
            QCOMPARE(r.messages.size(), 1);
            QCOMPARE(r.messages.at(0).content, QStringLiteral("单条"));
            QCOMPARE(r.keptCount, 1);
        }
        const ContextBudget d;
        QCOMPARE(d.maxMessages, 20);
        QCOMPARE(d.maxTotalChars, 12000);
        QCOMPARE(d.maxSingleChars, 3000);
        QCOMPARE(d.maxSummaryChars, 1200);
        QCOMPARE(d.maxSummaryLineChars, 120);
    }
};

QTEST_MAIN(UnitTests)
#include "unit_tests.moc"
