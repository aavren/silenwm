#pragma once

#include "silenwm/common/config.hpp"
#include <QObject>

namespace silenwm {

class ConfigManager : public QObject {
    Q_OBJECT

public:
    explicit ConfigManager(QObject* parent = nullptr);
    ~ConfigManager() override = default;

    bool load();
    bool save();
    Config& get() { return config_; }
    const Config& get() const { return config_; }

signals:
    void config_changed();

private:
    Config config_;
};

}  // namespace silenwm