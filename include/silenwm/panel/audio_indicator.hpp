#pragma once

#include <QPushButton>
#include <QSlider>
#include <QMenu>

namespace silenwm {

class AudioIndicator : public QPushButton {
    Q_OBJECT

public:
    explicit AudioIndicator(QWidget* parent = nullptr);

private:
    void setup_menu();
    void update_volume();
    QMenu* volume_menu_ = nullptr;
    QSlider* volume_slider_ = nullptr;
    bool muted_ = false;
    int volume_ = 100;
};

}  // namespace silenwm