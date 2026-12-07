#include "silenwm/panel/audio_indicator.hpp"
#include <QMenu>
#include <QSlider>
#include <QWidgetAction>
#include <QVBoxLayout>
#include <QLabel>
#include <QProcess>

namespace silenwm {

AudioIndicator::AudioIndicator(QWidget* parent)
    : QPushButton(parent) {
    setObjectName("audioIndicator");
    setFixedSize(32, 32);
    setCursor(Qt::PointingHandCursor);
    setCheckable(true);

    setup_menu();
    update_volume();

    connect(this, &QPushButton::clicked, [this](bool checked) {
        if (checked) {
            volume_menu_->popup(mapToGlobal(rect().bottomLeft()));
        } else {
            volume_menu_->hide();
        }
    });
}

void AudioIndicator::setup_menu() {
    volume_menu_ = new QMenu(this);
    volume_menu_->setAttribute(Qt::WA_TranslucentBackground);
    volume_menu_->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);

    auto* widget = new QWidget();
    auto* layout = new QVBoxLayout(widget);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(4);

    auto* label = new QLabel("Volume");
    label->setAlignment(Qt::AlignCenter);
    layout->addWidget(label);

    volume_slider_ = new QSlider(Qt::Horizontal);
    volume_slider_->setRange(0, 100);
    volume_slider_->setValue(volume_);
    connect(volume_slider_, &QSlider::valueChanged, [this](int value) {
        volume_ = value;
        update_volume();
        // In real implementation, use PipeWire/WirePlumber to set volume
        QProcess::execute("wpctl", {"set-volume", "@DEFAULT_AUDIO_SINK@", QString::number(value / 100.0)});
    });
    layout->addWidget(volume_slider_);

    auto* mute_btn = new QPushButton(muted_ ? "Unmute" : "Mute");
    connect(mute_btn, &QPushButton::clicked, [this, mute_btn]() {
        muted_ = !muted_;
        mute_btn->setText(muted_ ? "Unmute" : "Mute");
        update_volume();
        QProcess::execute("wpctl", {"set-mute", "@DEFAULT_AUDIO_SINK@", muted_ ? "1" : "0"});
    });
    layout->addWidget(mute_btn);

    auto* action = new QWidgetAction(this);
    action->setDefaultWidget(widget);
    volume_menu_->addAction(action);

    connect(volume_menu_, &QMenu::aboutToHide, [this]() {
        setChecked(false);
    });
}

void AudioIndicator::update_volume() {
    // In real implementation, query PipeWire for actual volume
    // For now, use placeholder

    QString icon;
    if (muted_ || volume_ == 0) {
        icon = "󰝟";
    } else if (volume_ < 30) {
        icon = "󰕿";
    } else if (volume_ < 70) {
        icon = "󰖀";
    } else {
        icon = "󰕾";
    }

    setText(icon);
    setToolTip(QString("Volume: %1%").arg(volume_));
}

}  // namespace silenwm