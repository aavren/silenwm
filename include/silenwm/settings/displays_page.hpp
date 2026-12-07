#pragma once

#include "silenwm/settings/settings_page.hpp"
#include <QTableWidget>

namespace silenwm {

class DisplaysPage : public SettingsPage {
    Q_OBJECT

public:
    explicit DisplaysPage(QWidget* parent = nullptr);

    void load_config(const Config& config) override;
    void save_config(Config& config) override;
    void apply_changes() override;

private:
    void setup_ui();
    void refresh_displays();
    void apply_display_config(int row);

    QTableWidget* display_table_ = nullptr;
    QPushButton* refresh_btn_ = nullptr;
    QPushButton* apply_btn_ = nullptr;
};

}  // namespace silenwm