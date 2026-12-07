#include "background.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/shell/wallpaper.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QPainter>
#include <QtConcurrentRun>

namespace silenwm {

Background::Background() {
    debounce_.setSingleShot(true);
    debounce_.setInterval(100);
    QObject::connect(&fileWatcher_, &QFileSystemWatcher::directoryChanged, &debounce_,
                     [this] { debounce_.start(); });
    QObject::connect(&fileWatcher_, &QFileSystemWatcher::fileChanged, &debounce_, [this] {
        watchKey_.clear();
        debounce_.start();
    });
    QObject::connect(&debounce_, &QTimer::timeout, &debounce_, [this] { refresh(); });
    QObject::connect(&decode_, &QFutureWatcherBase::finished, &decode_, [this] {
        decoding_ = false;
        if (pending_) {
            pending_ = false;
            watchKey_.clear();
            refresh();
            return;
        }
        images_ = decode_.result();
        for (auto& [name, surface] : surfaces_) surface.window->redraw();
    });
}

void Background::update(const AppearanceConfig& config, const QJsonArray& outputs) {
    const auto mode = QString::fromStdString(config.wallpaper_mode);
    const bool modeChanged = mode_ != mode;
    mode_ = mode;
    std::map<QString, QString> paths;
    for (const auto& item : outputs) {
        const auto name = item.toObject().value("name").toString();
        if (name.isEmpty()) continue;
        const auto override = config.output_wallpapers.find(name.toStdString());
        const auto path = QString::fromStdString(override == config.output_wallpapers.end()
                                                 ? config.wallpaper : override->second);
        if (!path.isEmpty()) paths.emplace(name, path);
    }
    bool changed = std::erase_if(surfaces_, [&](const auto& entry) { return !paths.contains(entry.first); }) > 0;
    for (const auto& [name, path] : paths) {
        auto [it, inserted] = surfaces_.try_emplace(name);
        auto& surface = it->second;
        if (inserted) {
            surface.window = std::make_unique<LayerWindow>(
                LayerWindow::Options{LayerWindow::Role::Background, Qt::TopEdge, 0, name},
                LayerWindow::Callbacks{[this, name](QPainter& painter, QSize size) {
                    const auto current = surfaces_.find(name);
                    if (current == surfaces_.end()) return;
                    const auto image = images_.find(current->second.path);
                    if (image != images_.end()) paintWallpaper(painter, size, image->second.image, mode_);
                }, {}, {}, {}, {}, {}, [] {}});
            if (!surface.window->start()) { surfaces_.erase(it); continue; }
        }
        if (surface.path != path) {
            surface.path = path;
            changed = true;
        }
        if (modeChanged) surface.window->redraw();
    }
    if (changed) refresh();
}

void Background::refresh() {
    QStringList paths;
    for (const auto& [name, surface] : surfaces_) paths.append(surface.path);
    paths.removeDuplicates();
    paths.sort();
    const auto folder = QString::fromStdString(wallpaper_directory().string());
    if (!paths.isEmpty() && QFileInfo(folder).isDir() && !fileWatcher_.directories().contains(folder))
        fileWatcher_.addPath(folder);
    const auto oldFiles = fileWatcher_.files();
    for (const auto& path : oldFiles) if (!paths.contains(path)) fileWatcher_.removePath(path);
    QByteArray key;
    std::map<QString, QByteArray> sources;
    for (const auto& path : paths) {
        const auto stamp = wallpaperStamp(path);
        if (!stamp.isEmpty() && !fileWatcher_.files().contains(path)) fileWatcher_.addPath(path);
        key += path.toUtf8() + '\0' + stamp + '\0';
        sources.emplace(path, stamp);
    }
    if (watchKey_ == key) return;
    if (decoding_) { pending_ = true; return; }
    decoding_ = true;
    watchKey_ = key;
    decode_.setFuture(QtConcurrent::run([sources = std::move(sources), cached = images_] {
        Images decoded;
        for (const auto& [path, stamp] : sources) {
            if (stamp.isEmpty()) continue;
            const auto existing = cached.find(path);
            if (existing != cached.end() && existing->second.stamp == stamp)
                decoded.emplace(path, existing->second);
            else
                decoded.emplace(path, CachedImage{stamp, readWallpaper(path, {4096, 4096})});
        }
        return decoded;
    }));
}

} // namespace silenwm
