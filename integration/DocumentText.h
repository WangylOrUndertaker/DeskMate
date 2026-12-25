#ifndef DOCUMENTTEXT_H
#define DOCUMENTTEXT_H

#include <QByteArray>
#include <QString>

namespace DeskMate {

// T-1035 / D-140：办公文档正文抽取（docx / xlsx / pptx / pdf）。
//
// 纯 QtCore，无第三方依赖（ZIP 解压与 PDF FlateDecode 用本文件内的 inflate 实现）。
// 放 integration 层：不依赖 core/features，可被 features/localfiles 与
// features/conversation（附件嵌入）直接调用，也可无头单测。
//
// 错误分四类，调用方按 result 字段区分（error 已是可直接展示的中文）：
//   · encrypted → 加密文档（PDF /Encrypt；OOXML 加密容器不是 ZIP，按损坏/加密报）
//   · noText    → 没有文字层（扫描件/纯图片 PDF）
//   · 损坏/格式不符 → 非 ZIP、非 PDF、缺关键部件
//   · 旧版二进制格式（.doc/.xls/.ppt）→ 如实不支持
struct DocumentTextResult
{
    bool ok = false;
    bool encrypted = false;
    bool noText = false;
    bool truncated = false;   // 超过 maxBytes 被截断
    QString text;
    QString error;            // 可直接展示给用户的中文原因
};

// 扩展名（小写、不带点）是否属于文档抽取范围：docx/xlsx/pptx/pdf/doc/xls/ppt
bool isDocumentSuffix(const QString &suffixLower);
// 旧版二进制格式（.doc/.xls/.ppt）：仅报不支持，不抽取
bool isLegacyDocSuffix(const QString &suffixLower);
// 展示名：Word 文档 / Excel 表格 / PowerPoint 演示 / PDF 文档
QString documentKindName(const QString &suffixLower);

// 从字节流抽取正文（供单测与自测直接构造最小样本）。
DocumentTextResult extractDocumentBytes(const QByteArray &bytes,
                                        const QString &suffixLower,
                                        qint64 maxBytes = 4 * 1024 * 1024);

// 从文件抽取正文（读盘后委托 extractDocumentBytes）。
DocumentTextResult extractDocumentText(const QString &path,
                                       const QString &suffixLower,
                                       qint64 maxBytes = 4 * 1024 * 1024);

// 原始 deflate（无 zlib 头）解压（单测覆盖 inflate 实现）。
bool inflateRawForTest(const QByteArray &in, QByteArray *out, int maxOut = 16 * 1024 * 1024);

} // namespace DeskMate

#endif // DOCUMENTTEXT_H
