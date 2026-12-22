#include "AttachmentIntake.h"
#include "integration/ConversationFormat.h"
#include "interfaces/TextCatalog.h"
#include "platform/DataPaths.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QMimeData>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>

namespace DeskMate {

AttachmentIntake::AttachmentIntake(QObject *parent)
    : QObject(parent)
{
}

void AttachmentIntake::fail(const QString &msg) const
{
    if (m_errorSink)
        m_errorSink(msg);
}

QVariantList AttachmentIntake::classifyPaths(const QStringList &paths) const
{
    QVariantList out;
    QStringList seen;
    for (const QString &raw : paths) {
        const QString path = normalizeLocalPath(raw);
        if (path.isEmpty() || seen.contains(path))
            continue;
        seen.append(path);
        bool isImg = false;
        QString err;
        QJsonObject meta = classifyOnePath(path, &isImg, &err);
        meta.insert(QStringLiteral("error"), err);
        out.append(meta.toVariantMap());
    }
    return out;
}

QJsonArray AttachmentIntake::classifyFileMeta(const QStringList &paths, QStringList *errorsOut) const
{
    QJsonArray arr;
    for (const QString &raw : paths) {
        const QString path = normalizeLocalPath(raw);
        if (path.isEmpty())
            continue;
        bool isImg = false;
        QString err;
        QJsonObject meta = classifyOnePath(path, &isImg, &err);
        if (isImg)
            continue;
        if (!err.isEmpty()) {
            if (errorsOut)
                errorsOut->append(err);
            continue;
        }
        arr.append(meta);
    }
    return arr;
}

bool AttachmentIntake::validateImages(const QStringList &imagePaths, QStringList *validOut) const
{
    if (imagePaths.size() > kMaxImageCount) {
        fail(Text::Conv::kImgTooMany.arg(kMaxImageCount));
        return false;
    }
    for (const QString &p : imagePaths) {
        QFileInfo fi(p);
        if (!fi.exists() || !fi.isFile()) {
            fail(Text::Conv::kImgMissing.arg(p));
            return false;
        }
        if (fi.size() > kMaxImageBytes) {
            fail(Text::Conv::kImgTooLarge
                     .arg(fi.size() / 1024 / 1024)
                     .arg(kMaxImageBytes / 1024 / 1024));
            return false;
        }
        if (validOut)
            validOut->append(fi.absoluteFilePath());
    }
    return true;
}

bool AttachmentIntake::validateAttachments(const QStringList &filePaths, QJsonArray *filesOut) const
{
    if (filePaths.isEmpty())
        return true;
    QStringList uniq;
    for (const QString &p : filePaths) {
        const QString c = normalizeLocalPath(p);
        if (!c.isEmpty() && !uniq.contains(c))
            uniq.append(c);
    }
    if (uniq.size() > kMaxAttachFiles) {
        fail(Text::Conv::kAttachTooMany.arg(kMaxAttachFiles));
        return false;
    }
    QStringList errs;
    QJsonArray arr = classifyFileMeta(uniq, &errs);
    if (!errs.isEmpty()) {
        fail(errs.first());
        return false;
    }
    if (filesOut)
        *filesOut = arr;
    return true;
}

QString AttachmentIntake::saveClipboardImage()
{
    const QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return QString();
    const QMimeData *mime = clip->mimeData();
    if (!mime)
        return QString();

    if (mime->hasUrls()) {
        for (const QUrl &u : mime->urls()) {
            if (!u.isLocalFile())
                continue;
            const QString local = u.toLocalFile();
            QFileInfo fi(local);
            if (!fi.exists() || !fi.isFile())
                continue;
            const QString suffix = fi.suffix().toLower();
            static const QStringList kImageSuffix = {
                QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")
            };
            if (!kImageSuffix.contains(suffix))
                continue;
            if (fi.size() > kMaxImageBytes) {
                fail(Text::Conv::kImgTooLargeUse
                         .arg(fi.size() / 1024 / 1024)
                         .arg(kMaxImageBytes / 1024 / 1024));
                return QString();
            }
            return fi.absoluteFilePath();
        }
    }

    if (!clip->mimeData()->hasImage())
        return QString();
    const QImage img = clip->image();
    if (img.isNull())
        return QString();

    QImage scaled = img;
    const int kMaxSide = 2048;
    if (img.width() > kMaxSide || img.height() > kMaxSide)
        scaled = img.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QDir tmpDir(DataPaths::imagesDir());
    if (!tmpDir.exists() && !tmpDir.mkpath(QStringLiteral("."))) {
        fail(Text::Conv::kImgTmpDirFail);
        return QString();
    }
    const QString path = tmpDir.filePath(
        QStringLiteral("paste-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));
    QImageWriter writer(path, "png");
    if (!writer.write(scaled)) {
        fail(Text::Conv::kImgSaveFail.arg(writer.errorString()));
        return QString();
    }
    const QFileInfo out(path);
    if (out.size() > kMaxImageBytes) {
        QFile::remove(path);
        fail(Text::Conv::kImgPasteTooLarge
                 .arg(out.size() / 1024 / 1024)
                 .arg(kMaxImageBytes / 1024 / 1024));
        return QString();
    }
    return path;
}

bool AttachmentIntake::clipboardHasImage() const
{
    const QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return false;
    const QMimeData *mime = clip->mimeData();
    if (!mime)
        return false;
    if (mime->hasImage())
        return true;
    if (mime->hasUrls()) {
        static const QStringList kImageSuffix = {
            QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
            QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")
        };
        for (const QUrl &u : mime->urls()) {
            if (!u.isLocalFile())
                continue;
            const QFileInfo fi(u.toLocalFile());
            if (fi.exists() && fi.isFile() && kImageSuffix.contains(fi.suffix().toLower()))
                return true;
        }
    }
    return false;
}

void AttachmentIntake::copyTextToClipboard(const QString &text)
{
    if (text.isEmpty())
        return;
    if (QClipboard *clip = QGuiApplication::clipboard())
        clip->setText(text, QClipboard::Clipboard);
}

} // namespace DeskMate