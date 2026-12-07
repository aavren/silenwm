#pragma once

#include "silenwm/settings/settings_page.hpp"
#include <QColor>
#include <QComboBox>
#include <QSpinBox>
#include <QLineEdit>

namespace silenwm {

class AppearancePage : public SettingsPage {
    Q_OBJECT

public:
    explicit AppearancePage(QWidget* parent = nullptr);

    void load_config(const Config& config) override;
    void save_config(Config& config) override;
    void apply_changes() override;

private:
    void setup_ui();
    void create_color_button(const QString& label, QColor color, std::function<void(QColor)> callback);

    QSpinBox* border_width_ = nullptr;
    QPushButton* focused_border_btn_ = nullptr;
    QPushButton* unfocused_border_btn_ = nullptr;
    QPushButton* background_btn_ = nullptr;
    QPushButton* surface_btn_ = nullptr;
    QPushButton* accent_btn_ = nullptr;
    QPushButton* primary_text_btn_ = nullptr;
    QPushButton* secondary_text_btn_ = nullptr;
    QComboBox* font_family_ = nullptr;
    QSpinBox* font_size_ = nullptr;
};

}  // namespace silenwm