#pragma once

#include "silenwm/settings/settings_page.hpp"
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QListWidget>

namespace silenwm {

class PanelPage : public SettingsPage {
    Q_OBJECT

public:
    explicit PanelPage(QWidget* parent = nullptr);

    void load_config(const Config& config) override;
    void save_config(Config& config) override;
    void apply_changes() override;

private:
    void setup_ui();

    QComboBox* position_combo_ = nullptr;
    QSpinBox* height_spin_ = nullptr;
    QSpinBox* width_spin_ = nullptr;
    QCheckBox* visible_check_ = nullptr;
    QCheckBox* auto_hide_check_ = nullptr;
    QListWidget* modules_list_ = nullptr;
};

}  // namespace silenwm