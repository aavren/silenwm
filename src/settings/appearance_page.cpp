#include "silenwm/settings/appearance_page.hpp"
#include "silenwm/settings/settings_page.hpp"
#include "silenwm/common/config.hpp"
#include <QVBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QFormLayout>
#include <QPushButton>
#include <QColorDialog>
#include <QFontDatabase>
#include <QComboBox>
#include <QSpinBox>

namespace silenwm {

AppearancePage::AppearancePage(QWidget* parent)
    : SettingsPage(parent) {
    setup_ui();
}

void AppearancePage::setup_ui() {
    setup_scroll_area();

    auto* content = findChild<QWidget*>();
    auto* layout = qobject_cast<QVBoxLayout*>(content->layout());

    // Colors group
    auto* colors_group = new QGroupBox("Colors");
    auto* colors_layout = new QFormLayout(colors_group);
    colors_layout->setLabelAlignment(Qt::AlignRight);
    colors_layout->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    colors_layout->setSpacing(12);

    auto create_color_row = [this, colors_layout](const QString& label, QColor initial, std::function<void(QColor)> callback) {
        auto* btn = new QPushButton();
        btn->setFixedSize(48, 28);
        btn->setStyleSheet(QString("background-color: %1; border: 1px solid #2A2D3A; border-radius: 4px;").arg(initial.name()));
        connect(btn, &QPushButton::clicked, [btn, callback]() {
            QColor color = QColorDialog::getColor(btn->property("color").value<QColor>(), nullptr, "Select Color", QColorDialog::ShowAlphaChannel);
            if (color.isValid()) {
                btn->setProperty("color", color);
                btn->setStyleSheet(QString("background-color: %1; border: 1px solid #2A2D3A; border-radius: 4px;").arg(color.name(QColor::HexArgb)));
                callback(color);
            }
        });
        btn->setProperty("color", initial);
        colors_layout->addRow(label, btn);
        return btn;
    };

    focused_border_btn_ = create_color_row("Focused Border", QColor("#8B83B8"), [this](QColor c) { emit config_changed(); });
    unfocused_border_btn_ = create_color_row("Unfocused Border", QColor("#626B80"), [this](QColor c) { emit config_changed(); });
    background_btn_ = create_color_row("Background", QColor("#0A0B10"), [this](QColor c) { emit config_changed(); });
    surface_btn_ = create_color_row("Surface", QColor("#171923"), [this](QColor c) { emit config_changed(); });
    accent_btn_ = create_color_row("Accent", QColor("#8B83B8"), [this](QColor c) { emit config_changed(); });
    primary_text_btn_ = create_color_row("Primary Text", QColor("#C5CEDB"), [this](QColor c) { emit config_changed(); });
    secondary_text_btn_ = create_color_row("Secondary Text", QColor("#626B80"), [this](QColor c) { emit config_changed(); });

    layout->addWidget(colors_group);

    // Borders group
    auto* borders_group = new QGroupBox("Borders");
    auto* borders_layout = new QFormLayout(borders_group);
    borders_layout->setLabelAlignment(Qt::AlignRight);
    borders_layout->setSpacing(12);

    border_width_ = new QSpinBox();
    border_width_->setRange(0, 32);
    border_width_->setValue(2);
    connect(border_width_, QOverload<int>::of(&QSpinBox::valueChanged), [this](int) { emit config_changed(); });
    borders_layout->addRow("Border Width:", border_width_);

    layout->addWidget(borders_group);

    // Typography group
    auto* typography_group = new QGroupBox("Typography");
    auto* typography_layout = new QFormLayout(typography_group);
    typography_layout->setLabelAlignment(Qt::AlignRight);
    typography_layout->setSpacing(12);

    font_family_ = new QComboBox();
    font_family_->addItems(QFontDatabase::families());
    font_family_->setCurrentText("Inter");
    connect(font_family_, &QComboBox::currentTextChanged, [this](const QString&) { emit config_changed(); });
    typography_layout->addRow("Font Family:", font_family_);

    font_size_ = new QSpinBox();
    font_size_->setRange(8, 24);
    font_size_->setValue(13);
    font_size_->setSuffix(" px");
    connect(font_size_, QOverload<int>::of(&QSpinBox::valueChanged), [this](int) { emit config_changed(); });
    typography_layout->addRow("Font Size:", font_size_);

    layout->addWidget(typography_group);

    layout->addStretch();
}

void AppearancePage::load_config(const Config& config) {
    border_width_->setValue(config.appearance.border_width);

    auto set_button_color = [](QPushButton* btn, const Color& color) {
        QColor qcolor(color.r * 255, color.g * 255, color.b * 255, color.a * 255);
        btn->setProperty("color", qcolor);
        btn->setStyleSheet(QString("background-color: %1; border: 1px solid #2A2D3A; border-radius: 4px;").arg(qcolor.name(QColor::HexArgb)));
    };

    set_button_color(focused_border_btn_, config.appearance.focused_border);
    set_button_color(unfocused_border_btn_, config.appearance.unfocused_border);
    set_button_color(background_btn_, config.appearance.background);
    set_button_color(surface_btn_, config.appearance.surface);
    set_button_color(accent_btn_, config.appearance.accent);
    set_button_color(primary_text_btn_, config.appearance.primary_text);
    set_button_color(secondary_text_btn_, config.appearance.secondary_text);

    font_family_->setCurrentText("Inter");  // Would load from config
    font_size_->setValue(13);  // Would load from config
}

void AppearancePage::save_config(Config& config) {
    config.appearance.border_width = border_width_->value();

    auto get_button_color = [](QPushButton* btn) -> Color {
        QColor qcolor = btn->property("color").value<QColor>();
        return Color{
            qcolor.redF(),
            qcolor.greenF(),
            qcolor.blueF(),
            qcolor.alphaF()
        };
    };

    config.appearance.focused_border = get_button_color(focused_border_btn_);
    config.appearance.unfocused_border = get_button_color(unfocused_border_btn_);
    config.appearance.background = get_button_color(background_btn_);
    config.appearance.surface = get_button_color(surface_btn_);
    config.appearance.accent = get_button_color(accent_btn_);
    config.appearance.primary_text = get_button_color(primary_text_btn_);
    config.appearance.secondary_text = get_button_color(secondary_text_btn_);
}

void AppearancePage::apply_changes() {
    // Apply appearance changes immediately
    // Would notify compositor via IPC
    emit config_changed();
}

}  // namespace silenwm