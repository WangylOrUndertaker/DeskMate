#ifndef ATTACHMENTINTAKE_H
#define ATTACHMENTINTAKE_H

#include <QObject>
#include <QJsonArray>
#include <QVariantList>
#include <QString>
#include <QStringList>
#include <functional>

namespace DeskMate {

class AttachmentIntake : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxImageCount = 10;
    static constexpr int kMaxAttachFiles = 20;
    static constexpr qint64 kMaxAttachTextBytes = 64 * 1024;
    static constexpr qint64 kMaxImageBytes = 10 * 1024 * 1024;

    using ErrorSink = std::function<void(const QString &)>;

    explicit AttachmentIntake(QObject *parent = nullptr);

    void setErrorSink(ErrorSink s) { m_errorSink = std::move(s); }

    QVariantList classifyPaths(const QStringList &paths) const;
    QJsonArray classifyFileMeta(const QStringList &paths, QStringList *errorsOut) const;

    bool validateImages(const QStringList &imagePaths, QStringList *validOut) const;
    bool validateAttachments(const QStringList &filePaths, QJsonArray *filesOut) const;

    QString saveClipboardImage();
    bool clipboardHasImage() const;
    void copyTextToClipboard(const QString &text);

private:
    void fail(const QString &msg) const;
    ErrorSink m_errorSink;
};

} // namespace DeskMate

#endif // ATTACHMENTINTAKE_H