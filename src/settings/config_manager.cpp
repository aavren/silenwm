#include "silenwm/settings/config_manager.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include <QStandardPaths>
#include <QDir>
#include <QFile>

namespace silenwm {

ConfigManager::ConfigManager(QObject* parent)
    : QObject(parent) {}

bool ConfigManager::load() {
    // Use the common config manager
    silenwm::ConfigManager mgr;
    if (!mgr.load()) {
        return false;
    }

    config_ = mgr.get();
    return true;
}

bool ConfigManager::save() {
    silenwm::ConfigManager mgr;
    mgr.get_mutable() = config_;
    return mgr.save();
}

}  // namespace silenwm