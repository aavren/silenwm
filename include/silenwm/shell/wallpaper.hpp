#pragma once

#include <QImage>
#include <QStringList>

class QPainter;

namespace silenwm {

QByteArray wallpaperStamp(const QString& path);
QStringList discoverWallpapers(const QString& directory);
QImage readWallpaper(const QString& path, QSize limit);
QImage wallpaperThumbnail(const QString& path);
void paintWallpaper(QPainter& painter, QSize bounds, const QImage& image, const QString& mode);

} // namespace silenwm
