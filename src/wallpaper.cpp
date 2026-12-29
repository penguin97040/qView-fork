#include "wallpaper.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>

namespace {
// The value of MAX_PATH on Windows, which includes the terminating null
const int MaxPathLength = 260;
} // namespace

QString Wallpaper::prepare(const QString &imagePath, const QString &outputDir, int vectorSize)
{
    QImageReader reader(imagePath);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);

    const QByteArray format = reader.format();
    const bool isTransformed = reader.transformation() != QImageIOHandler::TransformationNone;

    if (format == "svg" || format == "svgz") {
        const QSize size = reader.size();
        if (size.isValid())
            reader.setScaledSize(size.scaled(vectorSize, vectorSize, Qt::KeepAspectRatio));
    }

    // Decode even if the original file will be used, so that corrupt files are rejected
    const QImage image = reader.read();
    if (image.isNull())
        return {};

    const bool isNativeFormat =
            format == "jpg" || format == "jpeg" || format == "png" || format == "bmp";
    const QString nativePath = QDir::toNativeSeparators(QFileInfo(imagePath).absoluteFilePath());
    if (isNativeFormat && !isTransformed && nativePath.length() < MaxPathLength)
        return imagePath;

    QDir dir(outputDir);
    if (!dir.mkpath("."))
        return {};

    const QString timestamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz");
    QString fileName = "wallpaper-" + timestamp + ".png";
    for (int i = 1; dir.exists(fileName); i++)
        fileName = "wallpaper-" + timestamp + "-" + QString::number(i) + ".png";

    const QString target = dir.absoluteFilePath(fileName);
    if (!image.save(target, "PNG")) {
        QFile::remove(target);
        return {};
    }

    // Only remove older copies once the new one has been saved
    const QStringList oldFiles = dir.entryList({ "wallpaper-*.png" }, QDir::Files);
    for (const auto &oldFile : oldFiles) {
        if (oldFile != fileName)
            dir.remove(oldFile);
    }

    return target;
}
