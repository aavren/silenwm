#include "silenwm/settings/window_management_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QColorDialog>
#include <QPushButton>
#include <QHBoxLayout>
#include <QLabel>

namespace silenwm {

WindowManagementPage::WindowManagementPage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Border width
    border_width_ = new QSpinBox();
    border_width_->setRange(0, 20);
    border_width_->setSuffix(" px");
    layout->addRow("Border Width:", border_width_);

    // Border color focused
    border_color_focused_ = new QPushButton();
    border_color_focused_->setFixedSize(40, 24);
    connect(border_color_focused_, &QPushButton::clicked, [this]() {
        QColor color = QColorDialog::getColor(border_color_focused_->property("color").value<QColor>(), this);
        if (color.isValid()) {
            border_color_focused_->setProperty("color", color);
            border_color_focused_->setStyleSheet("background-color: " + color.name());
        }
    });
    layout->addRow("Border Color (Focused):", border_color_focused_);

    // Border color unfocused
    border_color_unfocused_ = new QPushButton();
    border_color_unfocused_->setFixedSize(40, 24);
    connect(border_color_unfocused_, &QPushButton::clicked, [this]() {
        QColor color = QColorDialog::getColor(border_color_unfocused_->property("color").value<QColor>(), this);
        if (color.isValid()) {
            border_color_unfocused_->setProperty("color", color);
            border_color_unfocused_->setStyleSheet("background-color: " + color.name());
        }
    });
    layout->addRow("Border Color (Unfocused):", border_color_unfocused_);

    // Border color urgent
    border_color_urgent_ = new QPushButton();
    border_color_urgent_->setFixedSize(40, 24);
    connect(border_color_urgent_, &QPushButton::clicked, [this]() {
        QColor color = QColorDialog::getColor(border_color_urgent_->property("color").value<QColor>(), this);
        if (color.isValid()) {
            border_color_urgent_->setProperty("color", color);
            border_color_urgent_->setStyleSheet("background-color: " + color.name());
        }
    });
    layout->addRow("Border Color (Urgent):", border_color_urgent_);

    // Floating border width
    floating_border_width_ = new QSpinBox();
    floating_border_width_->setRange(0, 20);
    floating_border_width_->setSuffix(" px");
    layout->addRow("Floating Border Width:", floating_border_width_);

    // Smart gaps
    smart_gaps_ = new QCheckBox();
    layout->addRow("Smart Gaps:", smart_gaps_);

    // Smart borders
    smart_borders_ = new QCheckBox();
    layout->addRow("Smart Borders:", smart_borders_);

    // Focus follows mouse
    focus_follows_mouse_ = new QCheckBox();
    layout->addRow("Focus Follows Mouse:", focus_follows_mouse_);

    // Click to focus
    click_to_focus_ = new QCheckBox();
    layout->addRow("Click to Focus:", click_to_focus_);

    // Warp mouse on focus
    warp_mouse_ = new QCheckBox();
    layout->addRow("Warp Mouse on Focus:", warp_mouse_);

    setLayout(layout);
}

void WindowManagementPage::load_config(const Config& config) {
    const auto& win = config.window;
    border_width_->setValue(win.border_width);
    border_color_focused_->setProperty("color", QColor(QString::fromStdString(win.border_color_focused)));
    border_color_focused_->setStyleSheet("background-color: " + QString::fromStdString(win.border_color_focused));
    border_color_unfocused_->setProperty("color", QColor(QString::fromStdString(win.border_color_unfocused)));
    border_color_unfocused_->setStyleSheet("background-color: " + QString::fromStdString(win.border_color_unfocused));
    border_color_urgent_->setProperty("color", QColor(QString::fromStdString(win.border_color_urgent)));
    border_color_urgent_->setStyleSheet("background-color: " + QString::fromStdString(win.border_color_urgent));
    floating_border_width_->setValue(win.floating_border_width);
    smart_gaps_->setChecked(win.smart_gaps);
    smart_borders_->setChecked(win.smart_borders);
    focus_follows_mouse_->setChecked(win.focus_follows_mouse);
    click_to_focus_->setChecked(win.click_to_focus);
    warp_mouse_->setChecked(win.warp_mouse);
}

void WindowManagementPage::save_config(Config& config) {
    auto& win = config.window;
    win.border_width = border_width_->value();
    win.border_color_focused = border_color_focused_->property("color").value<QColor>().name().toStdString();
    win.border_color_unfocused = border_color_unfocused_->property("color").value<QColor>().name().toStdString();
    win.border_color_urgent = border_color_urgent_->property("color").value<QColor>().name().toStdString();
    win.floating_border_width = floating_border_width_->value();
    win.smart_gaps = smart_gaps_->isChecked();
    win.smart_borders = smart_borders_->isChecked();
    win.focus_follows_mouse = focus_follows_mouse_->isChecked();
    win.click_to_focus = click_to_focus_->isChecked();
    win.warp_mouse = warp_mouse_->isChecked();
}

QString WindowManagementPage::page_name() const {
    return "Window Management";
}

QIcon WindowManagementPage::page_icon() const {
    return QIcon::fromTheme("preferences-system-windows");
}

}  // namespace silenwm