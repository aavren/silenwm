#pragma once

#include "silenwm/shell/layer_window.hpp"

#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QImage>
#include <QJsonArray>
#include <QTimer>
#include <map>

namespace silenwm {

struct AppearanceConfig;

class Background {
public:
    Background();
    void update(const AppearanceConfig& config, const QJsonArray& outputs);

private:
    struct Surface {
        QString path;
        std::unique_ptr<LayerWindow> window;
    };
    void refresh();
    std::map<QString, Surface> surfaces_;
    struct CachedImage {
        QByteArray stamp;
        QImage image;
    };
    using Images = std::map<QString, CachedImage>;
    Images images_;
    QFileSystemWatcher fileWatcher_;
    QTimer debounce_;
    QString mode_;
    QByteArray watchKey_;
    QFutureWatcher<Images> decode_;
    bool decoding_ = false;
    bool pending_ = false;
};

} // namespace silenwm
