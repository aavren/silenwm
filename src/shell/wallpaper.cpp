#include "silenwm/shell/wallpaper.hpp"
#include "silenwm/common/settings.hpp"

#include <QCryptographicHash>
#include <QFile>

#include <sys/stat.h>
#include <QDir>
#include <QFileInfo>
#include <QImageIOHandler>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>

namespace silenwm {

QByteArray wallpaperStamp(const QString& path) {
    struct stat source{};
    if (stat(QFile::encodeName(path).constData(), &source) != 0 || !S_ISREG(source.st_mode)) return {};
    return QByteArray::number(source.st_ino) + ':' + QByteArray::number(source.st_size) + ':' +
           QByteArray::number(source.st_ctim.tv_sec) + ':' + QByteArray::number(source.st_ctim.tv_nsec);
}

QStringList discoverWallpapers(const QString& directory) {
    QStringList filters{"*.png", "*.jpeg", "*.jpg", "*.webp"};
    for (const auto& format : QImageReader::supportedImageFormats()) {
        if (format != "svg" && format != "svgz" && format != "pdf") filters.append("*." + QString::fromLatin1(format));
    }
    const QDir folder(directory);
    QStringList paths;
    for (const auto& entry : folder.entryList(filters, QDir::Files | QDir::Readable | QDir::NoSymLinks,
                                              QDir::Name | QDir::IgnoreCase))
        paths.append(folder.filePath(entry));
    return paths;
}

QImage readWallpaper(const QString& path, QSize limit) {
    if (!is_user_wallpaper(path.toStdString()) || !QFileInfo(path).isFile()) return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const auto source = reader.size();
    if (source.isEmpty()) return {};
    // The handler scales before applying the file's orientation.
    const bool rotated = reader.transformation() & QImageIOHandler::TransformationRotate90;
    if (rotated) limit.transpose();
    auto target = source.scaled(limit, Qt::KeepAspectRatio).boundedTo(source);
    target = target.expandedTo({1, 1});
    // Downscale through the image handler where supported and cap decoded allocation.
    reader.setScaledSize(target);
    auto image = reader.read();
    return image.isNull() ? QImage{} : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage wallpaperThumbnail(const QString& path) {
    const auto stamp = wallpaperStamp(path);
    if (stamp.isEmpty()) return {};
    const auto key = QStringLiteral("2:") + QString::fromLatin1(stamp);
    const auto hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/wallpapers";
    const auto file = cache + '/' + QString::fromLatin1(hash) + ".png";
    QImage thumbnail(file);
    if (!thumbnail.isNull() && thumbnail.text("SilenWM-Source") == key) return thumbnail;
    thumbnail = readWallpaper(path, {312, 200});
    if (thumbnail.isNull() || !QDir().mkpath(cache)) return thumbnail;
    thumbnail.setText("SilenWM-Source", key);
    QSaveFile output(file);
    if (output.open(QIODevice::WriteOnly) && thumbnail.save(&output, "PNG")) output.commit();
    return thumbnail;
}

void paintWallpaper(QPainter& painter, QSize bounds, const QImage& image, const QString& mode) {
    if (image.isNull()) return;
    auto size = bounds;
    if (mode == "center") size = image.size();
    else if (mode == "fit") size = image.size().scaled(bounds, Qt::KeepAspectRatio);
    else if (mode != "stretch") size = image.size().scaled(bounds, Qt::KeepAspectRatioByExpanding);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QPoint topLeft((bounds.width() - size.width()) / 2, (bounds.height() - size.height()) / 2);
    painter.drawImage(QRect(topLeft, size), image);
}

} // namespace silenwm
