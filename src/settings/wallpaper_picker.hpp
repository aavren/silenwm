#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>
#include <functional>

class QComboBox;
class QListView;

namespace silenwm {

class WallpaperModel;

class WallpaperPicker : public QWidget {
public:
    using Commit = std::function<void(const QString&, const QJsonValue&)>;
    WallpaperPicker(Commit commit, QWidget* parent = nullptr);
    void synchronize(const QJsonObject& appearance, const QJsonArray& outputs);

private:
    void highlight();
    Commit commit_;
    WallpaperModel* model_;
    QComboBox* outputs_;
    QListView* grid_;
    QJsonObject appearance_;
};

} // namespace silenwm
