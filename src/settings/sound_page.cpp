#include "silenwm/settings/sound_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QSlider>
#include <QLabel>
#include <QHBoxLayout>
#include <QPushButton>

namespace silenwm {

SoundPage::SoundPage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Master volume
    master_volume_ = new QSlider(Qt::Horizontal);
    master_volume_->setRange(0, 150);
    master_volume_->setValue(100);
    master_volume_label_ = new QLabel("100%");
    connect(master_volume_, &QSlider::valueChanged, [this](int value) {
        master_volume_label_->setText(QString::number(value) + "%");
    });
    auto* vol_layout = new QHBoxLayout();
    vol_layout->addWidget(master_volume_);
    vol_layout->addWidget(master_volume_label_);
    layout->addRow("Master Volume:", vol_layout);

    // Mute
    mute_ = new QCheckBox();
    layout->addRow("Mute:", mute_);

    // Default sink
    default_sink_ = new QComboBox();
    default_sink_->addItem("Auto", "auto");
    layout->addRow("Default Sink:", default_sink_);

    // Default source
    default_source_ = new QComboBox();
    default_source_->addItem("Auto", "auto");
    layout->addRow("Default Source:", default_source_);

    // Volume step
    volume_step_ = new QSpinBox();
    volume_step_->setRange(1, 20);
    volume_step_->setSuffix(" %");
    layout->addRow("Volume Step:", volume_step_);

    // Flat volumes
    flat_volumes_ = new QCheckBox();
    layout->addRow("Flat Volumes:", flat_volumes_);

    setLayout(layout);
}

void SoundPage::load_config(const Config& config) {
    const auto& sound = config.sound;
    master_volume_->setValue(sound.master_volume);
    mute_->setChecked(sound.mute);
    default_sink_->setCurrentIndex(default_sink_->findData(QString::fromStdString(sound.default_sink)));
    default_source_->setCurrentIndex(default_source_->findData(QString::fromStdString(sound.default_source)));
    volume_step_->setValue(sound.volume_step);
    flat_volumes_->setChecked(sound.flat_volumes);
}

void SoundPage::save_config(Config& config) {
    auto& sound = config.sound;
    sound.master_volume = master_volume_->value();
    sound.mute = mute_->isChecked();
    sound.default_sink = default_sink_->currentData().toString().toStdString();
    sound.default_source = default_source_->currentData().toString().toStdString();
    sound.volume_step = volume_step_->value();
    sound.flat_volumes = flat_volumes_->isChecked();
}

QString SoundPage::page_name() const {
    return "Sound";
}

QIcon SoundPage::page_icon() const {
    return QIcon::fromTheme("audio-card");
}

}  // namespace silenwm