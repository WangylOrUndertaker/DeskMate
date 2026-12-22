#ifndef CONVERSATIONFORMAT_H
#define CONVERSATIONFORMAT_H

#include <QString>
#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <QByteArray>

namespace DeskMate {

// T-1012：对话扩展拆出的纯函数层（消息格式 + 附件分类），仅 QtCore/interfaces，可无头单测。
// ConversationExtension 经 using 引入，行为不变；独立成单元后可单独测试/修改，缩小热点。

// 消息时间/日期格式
QString prettyTime(const QString &iso);
QString dateGroupLabel(const QDate &d);
QString timeBadgeLabel(const QDateTime &local);

// 附件分类（纯按扩展名 + 存在性，不读内容）
const QStringList &imageExts();
const QStringList &docExts();
const QStringList &binaryExts();
bool looksLikeTextExt(const QString &ext);
QString normalizeLocalPath(const QString &raw);
QJsonObject classifyOnePath(const QString &rawPath, bool *isImage, QString *errorOut);
int utf8PrefixLen(const QByteArray &raw);
QString attachmentContextFor(const QJsonArray &files, int maxTextBytes);

// 摘要
QString clipSummary(const QString &s, int maxLen);
QString searchSnippet(const QString &content, const QString &keyword);

} // namespace DeskMate

#endif // CONVERSATIONFORMAT_H
