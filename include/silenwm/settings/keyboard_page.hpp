#pragma once

#include "silenwm/settings/settings_page.hpp"
#include <QLineEdit>
#include <QSpinBox>
#include <QTableWidget>

namespace silenwm {

class KeyboardPage : public SettingsPage {
    Q_OBJECT

public:
    explicit KeyboardPage(QWidget* parent = nullptr);

    void load_config(const Config& config) override;
    void save_config(Config& config) override;
    void apply_changes() override;

private:
    void setup_ui();
    void setup_keybindings_table();
    void add_keybinding_row(const QString& action, const QString& keys);

    QLineEdit* layout_edit_ = nullptr;
    QLineEdit* variant_edit_ = nullptr;
    QLineEdit* options_edit_ = nullptr;
    QSpinBox* repeat_rate_ = nullptr;
    QSpinBox* repeat_delay_ = nullptr;
    QTableWidget* keybindings_table_ = nullptr;
};

}  // namespace silenwm