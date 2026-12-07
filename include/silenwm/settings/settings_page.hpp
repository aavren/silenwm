#pragma once

#include <QWidget>
#include "silenwm/common/config.hpp"

namespace silenwm {

class SettingsPage : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPage(QWidget* parent = nullptr) : QWidget(parent) {}
    ~SettingsPage() override = default;

    virtual void load_config(const Config& config) = 0;
    virtual void save_config(Config& config) = 0;
    virtual void apply_changes() = 0;

protected:
    void setup_scroll_area();

signals:
    void config_changed();
};

}  // namespace silenwm