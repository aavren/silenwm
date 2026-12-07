#pragma once

#include "silenwm/common/config.hpp"

#include <json/json.h>
#include <filesystem>
#include <string>

namespace silenwm {

class ConfigManager;
struct Config;

std::filesystem::path wallpaper_directory();
bool is_user_wallpaper(const std::filesystem::path& path);
Json::Value settings_values(const Config& config);
bool decode_settings_snapshot(const Json::Value& settings, Config& config);
bool save_monitor_rule(ConfigManager& manager, const MonitorConfig::MonitorRule& rule, std::string& error);
bool update_settings(ConfigManager& manager, const Json::Value& changes, std::string& error);

} // namespace silenwm
