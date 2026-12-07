#include "silenwm/settings/mouse_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QLabel>

namespace silenwm {

MousePage::MousePage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Acceleration profile
    accel_profile_ = new QComboBox();
    accel_profile_->addItem("Flat", "flat");
    accel_profile_->addItem("Adaptive", "adaptive");
    layout->addRow("Acceleration Profile:", accel_profile_);

    // Acceleration speed
    accel_speed_ = new QDoubleSpinBox();
    accel_speed_->setRange(-1.0, 1.0);
    accel_speed_->setSingleStep(0.05);
    accel_speed_->setDecimals(2);
    layout->addRow("Acceleration Speed:", accel_speed_);

    // Scroll method
    scroll_method_ = new QComboBox();
    scroll_method_->addItem("Two Finger", "two_finger");
    scroll_method_->addItem("Edge", "edge");
    scroll_method_->addItem("Button", "button");
    layout->addRow("Scroll Method:", scroll_method_);

    // Natural scroll
    natural_scroll_ = new QCheckBox();
    layout->addRow("Natural Scroll:", natural_scroll_);

    // Tap to click
    tap_to_click_ = new QCheckBox();
    layout->addRow("Tap to Click:", tap_to_click_);

    // Tap and drag
    tap_and_drag_ = new QCheckBox();
    layout->addRow("Tap and Drag:", tap_and_drag_);

    // Disable while typing
    disable_while_typing_ = new QCheckBox();
    layout->addRow("Disable While Typing:", disable_while_typing_);

    // Left handed
    left_handed_ = new QCheckBox();
    layout->addRow("Left Handed:", left_handed_);

    // Mouse sensitivity
    sensitivity_ = new QSpinBox();
    sensitivity_->setRange(1, 100);
    sensitivity_->setSuffix(" %");
    layout->addRow("Sensitivity:", sensitivity_);

    // Double click interval
    double_click_interval_ = new QSpinBox();
    double_click_interval_->setRange(100, 1000);
    double_click_interval_->setSuffix(" ms");
    layout->addRow("Double Click Interval:", double_click_interval_);

    setLayout(layout);
}

void MousePage::load_config(const Config& config) {
    const auto& mouse = config.input.mouse;
    accel_profile_->setCurrentIndex(accel_profile_->findData(QString::fromStdString(mouse.accel_profile)));
    accel_speed_->setValue(mouse.accel_speed);
    scroll_method_->setCurrentIndex(scroll_method_->findData(QString::fromStdString(mouse.scroll_method)));
    natural_scroll_->setChecked(mouse.natural_scroll);
    tap_to_click_->setChecked(mouse.tap_to_click);
    tap_and_drag_->setChecked(mouse.tap_and_drag);
    disable_while_typing_->setChecked(mouse.disable_while_typing);
    left_handed_->setChecked(mouse.left_handed);
    sensitivity_->setValue(mouse.sensitivity);
    double_click_interval_->setValue(mouse.double_click_interval);
}

void MousePage::save_config(Config& config) {
    auto& mouse = config.input.mouse;
    mouse.accel_profile = accel_profile_->currentData().toString().toStdString();
    mouse.accel_speed = static_cast<float>(accel_speed_->value());
    mouse.scroll_method = scroll_method_->currentData().toString().toStdString();
    mouse.natural_scroll = natural_scroll_->isChecked();
    mouse.tap_to_click = tap_to_click_->isChecked();
    mouse.tap_and_drag = tap_and_drag_->isChecked();
    mouse.disable_while_typing = disable_while_typing_->isChecked();
    mouse.left_handed = left_handed_->isChecked();
    mouse.sensitivity = sensitivity_->value();
    mouse.double_click_interval = double_click_interval_->value();
}

QString MousePage::page_name() const {
    return "Mouse";
}

QIcon MousePage::page_icon() const {
    return QIcon::fromTheme("input-mouse");
}

}  // namespace silenwm