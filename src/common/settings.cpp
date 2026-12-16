#include "silenwm/common/settings.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/terminal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <variant>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

namespace silenwm {
namespace {

struct EditLock {
    int fd = -1;
    ~EditLock() { if (fd >= 0) close(fd); }
};

Json::Value json(const toml::node& node) {
    if (auto* table = node.as_table()) {
        Json::Value result(Json::objectValue);
        for (const auto& [key, value] : *table) result[std::string(key.str())] = json(value);
        return result;
    }
    if (auto* array = node.as_array()) {
        Json::Value result(Json::arrayValue);
        for (const auto& element : *array) result.append(json(element));
        return result;
    }
    if (auto* value = node.as_string()) return value->get();
    if (auto* value = node.as_boolean()) return value->get();
    if (auto* value = node.as_integer()) return Json::Int64(value->get());
    if (auto* value = node.as_floating_point()) return value->get();
    return {};
}

bool one_of(const Json::Value& field, std::initializer_list<std::string_view> values) {
    return field.isString() && std::ranges::find(values, field.asString()) != values.end();
}

bool bounded(const Json::Value& field, double low, double high) {
    return field.isNumeric() && std::isfinite(field.asDouble()) &&
        field.asDouble() >= low && field.asDouble() <= high;
}

bool simple_string(const Json::Value& value, size_t max = 4096) {
    return value.isString() && value.asString().size() <= max &&
           value.asString().find('\0') == std::string::npos;
}

bool wallpaper(const Json::Value& value) {
    if (!simple_string(value)) return false;
    const auto path = value.asString();
    return path.empty() || (is_user_wallpaper(path) && std::filesystem::is_regular_file(path));
}

bool valid(std::string_view group, std::string_view key, const Json::Value& value, const Json::Value& baseline) {
    if (group == "appearance") {
        if (key == "wallpaper") return wallpaper(value);
        if (key == "wallpaper_mode") return one_of(value, {"fill", "fit", "center", "stretch"});
        if (key == "output_wallpapers") {
            if (!value.isObject() || value.size() > 32) return false;
            for (const auto& output : value.getMemberNames()) {
                const auto& path = value[output];
                if (output.empty() || output.size() > 128 ||
                    (!wallpaper(path) && path != baseline[output])) return false;
            }
            return true;
        }
        if (key == "font_family" || key == "monospace") return simple_string(value, 128) && !value.asString().empty();
        if (key == "icon_theme" || key == "cursor_theme") return simple_string(value, 128) &&
            value.asString().find('/') == std::string::npos;
        if (key == "cursor_size") return value.isInt() && bounded(value, 12, 96);
        if (key == "panel_font_size" || key == "settings_font_size")
            return value.isInt() && (value.asInt() == 0 || bounded(value, 9, 24));
        if (key == "font_size") return value.isInt() && bounded(value, 9, 20);
        if (key == "border_width" || key == "inactive_border_width") return value.isInt() && bounded(value, 0, 32);
        return simple_string(value, 9) && Color::try_from_hex(value.asString()).has_value();
    }
    if (group == "layout") {
        if (key == "mode") return one_of(value, {"tiling", "vertical", "grid", "monocle", "floating"});
        if (key == "master_ratio") return bounded(value, .1, .9);
        return value.isInt() && bounded(value, 0, 256);
    }
    if (group == "mouse") {
        if (key == "sensitivity") return bounded(value, -1, 1);
        if (key == "scroll_method") return one_of(value, {"default", "edge", "two-finger", "button", "none"});
        if (key == "acceleration_profile") return one_of(value, {"default", "adaptive", "flat"});
        return baseline.isBool() && value.isBool();
    }
    if (group == "workspaces") {
        if (key == "wrap") return value.isBool();
        if (key == "count" || key == "default_workspace") return value.isInt() && bounded(value, 1, 32);
        if (key != "names" || !value.isArray() || value.size() > 32) return false;
        return std::ranges::all_of(value, [](const auto& name) { return simple_string(name, 96); });
    }
    if (group == "window_management") {
        if (key == "floating_width" || key == "floating_height") return value.isInt() && bounded(value, 0, 16384);
        if (key == "snap_distance") return value.isInt() && bounded(value, 0, 64);
        return (key == "focus_follows_mouse" || key == "center_floating" || key == "focus_wrap") && value.isBool();
    }
    if (group == "window_rules") {
        if (key != "rules" || !value.isArray() || value.size() > 48) return false;
        for (const auto& rule : value) {
            if (!rule.isObject() || !one_of(rule["match"], {"app_id", "class", "title"}) ||
                !simple_string(rule["pattern"], 160) || rule["pattern"].asString().empty()) return false;
            for (const auto& field : rule.getMemberNames()) {
                const auto& item = rule[field];
                if (field == "match" || field == "pattern") continue;
                if (field == "placement" && one_of(item, {"default", "floating", "tiled"})) continue;
                if (field == "output" && simple_string(item, 128)) continue;
                if (field == "workspace" && item.isInt() && bounded(item, 0, 32)) continue;
                if ((field == "width" || field == "height") && item.isInt() && bounded(item, 0, 16384)) continue;
                if ((field == "x" || field == "y") && item.isInt() && bounded(item, -32768, 32767)) continue;
                if ((field == "fullscreen" || field == "ignore_focus") && item.isBool()) continue;
                return false;
            }
        }
        return true;
    }
    if (group == "notifications") {
        if (key == "visible" || key == "do_not_disturb") return value.isBool();
        if (key == "timeout") return value.isInt() && bounded(value, 1000, 30000);
        return key == "position" && one_of(value, {"top-left", "top-right", "bottom-left", "bottom-right"});
    }
    if (group == "screenshots") {
        if (key == "clipboard" || key == "save" || key == "notification" || key == "sound") return value.isBool();
        if (key == "directory") return simple_string(value) &&
            (value.asString().empty() || std::filesystem::path(value.asString()).is_absolute());
        return key == "filename" && simple_string(value, 96) && !value.asString().empty() &&
            value.asString().find_first_of("/\\\r\n") == std::string::npos;
    }
    if (group == "animations") {
        if (key == "duration") return value.isInt() && bounded(value, 0, 2000);
        return (key == "enabled" || key == "shell") && value.isBool();
    }
    if (group == "panel") {
        if (key == "opacity") return value.isInt() && bounded(value, 25, 100);
        if (key == "height") return value.isInt() && bounded(value, 16, 80);
        if (key == "clock_format" || key == "date_format") return simple_string(value, 32) && !value.asString().empty();
        if (key == "workspace_style") return one_of(value, {"filled", "underline", "dots", "rectangles", "names"});
        if (key == "position") return one_of(value, {"top", "bottom", "left", "right"});
        if (key == "output") return simple_string(value, 128);
        if (key != "modules") return baseline.isBool() && key != "auto_hide" && value.isBool();
    }
    if (group == "dock") {
        if (key == "position") return one_of(value, {"left", "right"});
        if (key == "icon_size") return value.isInt() && bounded(value, 16, 40);
        if (key == "opacity") return value.isInt() && bounded(value, 25, 100);
        if (key == "radius") return value.isInt() && bounded(value, 0, 12);
        if (key == "spacing") return value.isInt() && bounded(value, 4, 24);
        if (key == "indicator") return one_of(value, {"dots", "line", "none"});
        if (key != "pinned_apps") return baseline.isBool() && value.isBool();
    }
    if (group == "keybindings") {
        if (key == "terminal_command") return value.isString() && valid_terminal_preference(value.asString());
        if (key != "custom") return !key.ends_with("_command") && simple_string(value, 128);
        if (!value.isObject() || value.size() > 64) return false;
        for (const auto& shortcut : value.getMemberNames()) {
            if (shortcut.size() > 128 || !simple_string(value[shortcut], 1024) ||
                value[shortcut].asString().empty()) return false;
        }
        return true;
    }
    if (group == "startup" && key == "delays") {
        if (!value.isObject() || value.size() > 128) return false;
        for (const auto& command : value.getMemberNames()) {
            if (command.empty() || command.size() > 1024 || !value[command].isInt() ||
                !bounded(value[command], 0, 300)) return false;
        }
        return true;
    }
    if (group == "startup" || (group == "panel" && key == "modules") ||
        (group == "dock" && key == "pinned_apps")) {
        if (!value.isArray() || value.size() > 128) return false;
        std::set<std::string> seen;
        for (const auto& item : value) {
            if (!simple_string(item, 1024) || item.asString().empty() ||
                !seen.insert(item.asString()).second) return false;
        }
        return true;
    }
    return false;
}

using TomlValue = std::variant<bool, std::string, int64_t, double, toml::table, toml::array>;

TomlValue toml_value(const Json::Value& value) {
    if (value.isBool()) return value.asBool();
    if (value.isString()) return value.asString();
    if (value.isInt64() && value.type() != Json::realValue) return value.asInt64();
    if (value.isNumeric()) return value.asDouble();
    if (value.isObject()) {
        toml::table table;
        for (const auto& key : value.getMemberNames())
            std::visit([&](auto entry) { table.insert(key, std::move(entry)); }, toml_value(value[key]));
        return table;
    }
    toml::array array;
    for (const auto& element : value)
        std::visit([&](auto entry) { array.push_back(std::move(entry)); }, toml_value(element));
    return array;
}

std::string canonical_shortcut(std::string spec) {
    std::ranges::transform(spec, spec.begin(), [](unsigned char ch) { return std::tolower(ch); });
    std::set<std::string> mods;
    xkb_keysym_t key = XKB_KEY_NoSymbol;
    while (true) {
        const auto split = spec.find('+');
        auto part = spec.substr(0, split);
        if (part == "ctrl") part = "control";
        if (part == "meta" || part == "logo" || part == "win") part = "super";
        if (part == "mod1") part = "alt";
        if (part == "control" || part == "super" || part == "alt" || part == "shift") {
            if (!mods.insert(part).second) return {};
        } else {
            if (part == "enter") part = "return";
            if (part == "esc") part = "escape";
            if (part == "del") part = "delete";
            if (part == "pageup") part = "page_up";
            if (part == "pagedown") part = "page_down";
            if (key != XKB_KEY_NoSymbol) return {};
            key = xkb_keysym_to_lower(xkb_keysym_from_name(part.c_str(), XKB_KEYSYM_CASE_INSENSITIVE));
            if (key == XKB_KEY_NoSymbol) return {};
        }
        if (split == std::string::npos) break;
        spec.erase(0, split + 1);
    }
    if (key == XKB_KEY_NoSymbol || mods.empty()) return {};
    std::string result;
    for (const auto& mod : mods) result += mod + '+';
    return result + std::to_string(key);
}

void check_shortcuts(const Json::Value& keys, const Json::Value& previous) {
    std::map<std::string, std::pair<std::string, bool>> used;
    auto check = [&](const std::string& name, const std::string& spec, bool changed) {
        if (spec.empty()) return;
        const auto normalized = canonical_shortcut(spec);
        if (normalized.empty()) {
            if (changed) throw std::runtime_error("Invalid shortcut for " + name);
            return;
        }
        const auto [it, inserted] = used.try_emplace(normalized, name, changed);
        if (!inserted && (changed || it->second.second))
            throw std::runtime_error("Shortcut conflict: " + name + " and " + it->second.first);
    };
    for (const auto& name : keys.getMemberNames()) {
        if (name == "custom" || name.ends_with("_command")) continue;
        check(name, keys[name].asString(), keys[name] != previous[name]);
    }
    for (const auto& spec : keys["custom"].getMemberNames())
        check(spec, spec, !previous["custom"].isMember(spec));
}

} // namespace

std::filesystem::path wallpaper_directory() {
    const auto* home = std::getenv("HOME");
    return home && home[0] == '/' ? std::filesystem::path(home) / "Pictures/Wallpapers" : std::filesystem::path{};
}

bool is_user_wallpaper(const std::filesystem::path& path) {
    const auto folder = wallpaper_directory();
    if (folder.empty() || !path.is_absolute() || path.parent_path() != folder) return false;
    std::error_code error;
    const auto source = std::filesystem::weakly_canonical(path, error);
    if (error) return false;
    return source.parent_path() == std::filesystem::weakly_canonical(folder, error) && !error;
}

Json::Value settings_values(const Config& config) {
    auto result = json(ConfigManager::serialize(config));
    result.removeMember("general");
    result.removeMember("monitors");
    result["mouse"] = result["input"]["mouse"];
    result["keyboard"] = result["input"]["keyboard"];
    result.removeMember("input");
    return result;
}

bool decode_settings_snapshot(const Json::Value& settings, Config& config) {
    if (!settings.isObject() || !settings["appearance"].isObject() ||
        !settings["panel"].isObject() || !settings["dock"].isObject()) return false;
    auto encoded = settings;
    encoded["input"]["mouse"] = settings["mouse"];
    if (settings["keyboard"].isObject()) encoded["input"]["keyboard"] = settings["keyboard"];
    encoded.removeMember("mouse");
    encoded.removeMember("keyboard");
    const auto table = std::get<toml::table>(toml_value(encoded));
    ConfigManager manager;
    Config candidate;
    if (!manager.parse(table, candidate)) return false;
    config = std::move(candidate);
    return true;
}

namespace {

template <class Edit, class Validate>
bool edit_config(ConfigManager& manager, std::string& error, Edit edit, Validate validate) {
    try {
        auto target = manager.get().config_path;
        if (std::filesystem::is_symlink(target)) target = std::filesystem::canonical(target);
        std::filesystem::create_directories(target.parent_path().empty() ? "." : target.parent_path());
        EditLock lock{open((target.string() + ".lock").c_str(), O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_RDWR, 0600)};
        if (lock.fd < 0 || flock(lock.fd, LOCK_EX | LOCK_NB) < 0)
            throw std::runtime_error("The configuration is busy or read-only");
        const bool file_exists = std::filesystem::exists(target);
        const auto original = file_exists ? toml::parse_file(target.string()) : ConfigManager::serialize(manager.get());
        auto table = original;
        Config previous;
        if (!manager.parse(table, previous)) throw std::runtime_error("Existing configuration is invalid");
        edit(table, previous);
        Config candidate;
        if (!manager.parse(table, candidate)) throw std::runtime_error("Updated configuration is invalid");
        validate(candidate, previous);
        candidate.config_path = manager.get().config_path;
        if (file_exists && table == original) {
            if (manager.load_from(candidate.config_path)) return true;
            error = "Could not read the current configuration";
            return false;
        }
        return manager.commit(table, std::move(candidate), error);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

} // namespace

bool save_monitor_rule(ConfigManager& manager, const MonitorConfig::MonitorRule& rule, std::string& error) {
    return edit_config(manager, error, [&rule](toml::table& table, const Config&) {
        if (!table.contains("monitors")) table.insert("monitors", toml::table{});
        auto* monitors = table["monitors"].as_table();
        if (!monitors) throw std::runtime_error("Invalid monitors section");
        if (!monitors->contains("rules")) monitors->insert("rules", toml::array{});
        auto* rules = (*monitors)["rules"].as_array();
        if (!rules) throw std::runtime_error("Invalid monitor rules");
        toml::table* entry = nullptr;
        for (auto& item : *rules) {
            auto* configured = item.as_table();
            if (!configured || (*configured)["name"].value_or("") != rule.name) continue;
            const auto identity = (*configured)["identity"].value_or(std::string_view{});
            if (identity == rule.identity) {
                entry = configured;
                break;
            }
            if (identity.empty()) entry = configured;
        }
        if (!entry) {
            rules->push_back(toml::table{{"name", rule.name}});
            entry = rules->back().as_table();
        }
        if (!rule.identity.empty()) entry->insert_or_assign("identity", rule.identity);
        entry->insert_or_assign("x", rule.x);
        entry->insert_or_assign("y", rule.y);
        entry->insert_or_assign("width", rule.width);
        entry->insert_or_assign("height", rule.height);
        entry->insert_or_assign("refresh_mhz", rule.refresh_rate);
        entry->insert_or_assign("scale", static_cast<double>(rule.scale));
        entry->insert_or_assign("transform", rule.transform);
        entry->insert_or_assign("enabled", true);
        if (rule.adaptive_sync) entry->insert_or_assign("adaptive_sync", *rule.adaptive_sync);
    }, [](const Config&, const Config&) {});
}

bool update_settings(ConfigManager& manager, const Json::Value& changes, std::string& error) {
    return edit_config(manager, error, [&changes](toml::table& table, const Config& previous) {
        if (!changes.isObject() || changes.empty()) throw std::runtime_error("Expected a nonempty changes object");
        auto current = settings_values(previous);
        for (const auto& group : changes.getMemberNames()) {
            if (!changes[group].isObject() || !current[group].isObject())
                throw std::runtime_error("Unsupported settings section " + group);
            auto* scope = &table;
            if (group == "mouse") {
                if (!table.contains("input")) table.insert("input", toml::table{});
                scope = table["input"].as_table();
                if (!scope) throw std::runtime_error("Invalid input section");
            }
            auto* section = (*scope)[group].as_table();
            if (!section && !scope->contains(group)) section = scope->insert(group, toml::table{}).first->second.as_table();
            if (!section) throw std::runtime_error("Invalid settings section " + group);
            for (const auto& key : changes[group].getMemberNames()) {
                const auto& value = changes[group][key];
                if (!current[group].isMember(key) || !valid(group, key, value, current[group][key])) {
                    throw std::runtime_error("Invalid or unsupported setting " + group + "." + key);
                }
                std::visit([section, &key](auto entry) { section->insert_or_assign(key, std::move(entry)); }, toml_value(value));
            }
        }
    }, [&changes](const Config& next, const Config& previous) {
        if (changes.isMember("workspaces") && changes["workspaces"].isMember("default_workspace") &&
            changes["workspaces"]["default_workspace"].asInt() > next.workspaces.count)
            throw std::runtime_error("The default workspace exceeds the workspace count");
        if (changes.isMember("screenshots") && !next.screenshots.clipboard && !next.screenshots.save)
            throw std::runtime_error("Choose clipboard, file saving, or both for screenshots");
        if (changes.isMember("keybindings"))
            check_shortcuts(settings_values(next)["keybindings"], settings_values(previous)["keybindings"]);
    });
}

} // namespace silenwm
