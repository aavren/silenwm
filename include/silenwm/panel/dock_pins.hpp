#pragma once

#include <QStringList>

namespace silenwm {

struct Config;

class DockPins {
public:
    DockPins(QString path, QStringList configured);
    static QString statePath(const Config& config);

    const QString& path() const { return path_; }
    QStringList items() const;
    bool setPinned(const QString& desktopId, bool pinned) const;

private:
    QString path_;
    QStringList configured_;
};

} // namespace silenwm
