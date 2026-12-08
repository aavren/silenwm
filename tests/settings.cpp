#include "silenwm/common/settings.hpp"
#include "silenwm/shell/wallpaper.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>

using namespace silenwm;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    require(directory.isValid(), "temporary test directory");
    qputenv("HOME", directory.path().toUtf8());
    qputenv("XDG_CACHE_HOME", (directory.path() + "/cache").toUtf8());
    const auto config = std::filesystem::path(directory.path().toStdString()) / "config.toml";
    std::ofstream(config) << "[custom]\nanswer = 42\n\n[layout]\nmode = 'vertical'\n";
    ConfigManager manager;
    require(manager.load_from(config), "load original config");
    require(manager.get().input.mouse.acceleration_profile == "flat", "missing acceleration preference defaults to flat");
    require(!Color::try_from_hex("#FZ0011"), "reject partially parsed hex color");
    const auto folder = QString::fromStdString(wallpaper_directory().string());
    require(QDir().mkpath(folder), "create wallpaper directory");
    const auto imagePath = folder + "/Sample.PNG";
    QImage original(624, 312, QImage::Format_RGB32);
    original.fill(Qt::red);
    require(original.save(imagePath, "PNG"), "write PNG fixture");
    std::ofstream((folder + "/ignore.txt").toStdString()) << "not an image";
    require(discoverWallpapers(folder) == QStringList{imagePath}, "discover wallpaper formats case-insensitively");
    require(wallpaperThumbnail(imagePath).size() == QSize(312, 156), "scaled thumbnail");
    require(wallpaperThumbnail(imagePath).pixelColor(20, 20) == QColor(Qt::red), "cached thumbnail");
    for (const auto& size : {QSize(200, 600), QSize(1600, 100)}) {
        const auto path = folder + "/Aspect.png";
        QImage fixture(size, QImage::Format_RGB32);
        fixture.fill(Qt::red);
        {
            QPainter painter(&fixture);
            painter.fillRect(0, size.height() * 3 / 4, size.width(), size.height() / 4, Qt::blue);
        }
        require(fixture.save(path), "write wallpaper aspect ratio fixture");
        const auto preview = wallpaperThumbnail(path);
        require(preview.size() == size.scaled({312, 200}, Qt::KeepAspectRatio), "contain thumbnail with full aspect ratio");
        require(preview.pixelColor(preview.width() / 2, 0) == QColor(Qt::red) &&
                preview.pixelColor(preview.width() / 2, preview.height() - 1) == QColor(Qt::blue),
                "thumbnail includes both ends of the original image");
    }
    const auto broken = folder + "/Broken.png";
    std::ofstream(broken.toStdString()) << "invalid PNG";
    require(wallpaperThumbnail(broken).isNull(), "corrupted wallpaper has no thumbnail");
    original.fill(Qt::green);
    require(original.save(imagePath, "PNG"), "rewrite source image");
    require(wallpaperThumbnail(imagePath).pixelColor(20, 20) == QColor(Qt::green), "invalidate changed thumbnail");
    original.fill(Qt::red);
    require(original.save(imagePath, "PNG"), "restore source image");
    require(is_user_wallpaper(imagePath.toStdString()) && !is_user_wallpaper("/tmp/image.png"), "confine wallpapers");

    Json::Value changes;
    changes["appearance"]["wallpaper"] = imagePath.toStdString();
    changes["appearance"]["wallpaper_mode"] = "fit";
    changes["layout"]["inner_gap"] = 17;
    changes["layout"]["master_ratio"] = .75;
    changes["startup"]["disabled"].append("command");
    struct stat before{}, after{};
    require(stat(config.c_str(), &before) == 0, "stat original");
    std::string error;
    if (!update_settings(manager, changes, error)) throw std::runtime_error(error);
    require(manager.get().valid, "live edits retain valid configuration");
    Config snapshot;
    require(decode_settings_snapshot(settings_values(manager.get()), snapshot) &&
            snapshot.valid && snapshot.layout.inner_gap == 17 &&
            snapshot.appearance.wallpaper == imagePath.toStdString(),
            "shell decodes the compositor's accepted snapshot without reopening TOML");
    require(stat(config.c_str(), &after) == 0 && before.st_ino != after.st_ino, "replace config atomically");
    require((after.st_mode & 0777) == 0600, "user-only config permissions");
    const auto file = toml::parse_file(config.string());
    require(file["custom"]["answer"].value_or(0) == 42, "keep unrelated configuration");
    require(file["layout"]["mode"].value_or(std::string{}) == "vertical", "keep unrelated settings");
    ConfigManager resumed;
    require(resumed.load_from(config), "reload persisted config");
    require(resumed.get().appearance.wallpaper == imagePath.toStdString(), "persist wallpaper selection");
    require(resumed.get().layout.inner_gap == 17, "persist integer settings");
    require(resumed.get().startup.disabled == std::vector<std::string>{"command"}, "persist startup selection");
    require(resumed.get().keybindings.terminal_command == "auto", "fresh configuration detects a terminal");
    require(update_settings(manager, changes, error), "accept repeated settings");
    require(stat(config.c_str(), &before) == 0 && before.st_ino == after.st_ino,
            "repeated settings avoid replacing the config file");

    const auto invalid = config.parent_path() / "invalid.toml";
    std::ofstream(invalid) << "[invalid syntax";
    qputenv("SILENWM_CONFIG", invalid.c_str());
    ConfigManager recovery;
    require(recovery.load() && !recovery.get().valid && recovery.get().config_path == invalid &&
            recovery.get().input.mouse.acceleration_profile == "flat", "damaged config starts with safe defaults");
    require(!update_settings(recovery, changes, error), "a settings write preserves a corrupted config for repair");
    std::ofstream(invalid) << "[input.mouse]\nacceleration_profile = 'adaptive'\n";
    require(recovery.reload() && recovery.get().valid &&
            recovery.get().input.mouse.acceleration_profile == "adaptive", "recover and preserve explicitly enabled acceleration");
    qunsetenv("SILENWM_CONFIG");

    changes = Json::Value(Json::objectValue);
    changes["layout"]["inner_gap"] = -1;
    require(!update_settings(manager, changes, error), "reject invalid range");
    require(stat(config.c_str(), &before) == 0 && before.st_ino == after.st_ino, "failed writes leave the config");
    require(manager.get().layout.inner_gap == 17, "failed update leaves runtime values");
    changes = Json::Value(Json::objectValue);
    changes["keybindings"]["terminal_command"] = "kitty --config custom";
    require(!update_settings(manager, changes, error), "terminal picker only accepts registered emulators");
    changes["keybindings"]["terminal_command"] = "kitty";
    require(update_settings(manager, changes, error) && manager.get().keybindings.terminal_command == "kitty",
            "terminal selection persists through settings IPC");
    changes = Json::Value(Json::objectValue);
    changes = Json::Value(Json::objectValue);
    changes["keybindings"]["launcher"] = "Meta+Q";
    require(!update_settings(manager, changes, error) && error.find("conflict") != std::string::npos,
            "detect equivalent shortcut combinations");
    changes["keybindings"]["launcher"] = "Super+Ctrl+Space";
    changes["keybindings"]["custom"]["Super+Alt+T"] = "false";
    require(update_settings(manager, changes, error), "store shortcut commands without invoking them");
    changes = Json::Value(Json::objectValue);
    changes["appearance"]["wallpaper"] = "/tmp/outside.png";
    require(!update_settings(manager, changes, error), "reject wallpapers outside the user directory");

    QImage output(50, 50, QImage::Format_RGB32);
    output.fill(Qt::black);
    {
        QPainter painter(&output);
        paintWallpaper(painter, output.size(), readWallpaper(imagePath, {4096, 4096}), "fit");
    }
    require(output.pixelColor(25, 25) == QColor(Qt::red), "render fit");
    require(output.pixelColor(0, 0) == QColor(Qt::black), "keep fallback in fit margins");
    require(QFile::remove(imagePath), "remove selected wallpaper");
    require(readWallpaper(imagePath, {4096, 4096}).isNull(), "missing image returns the fallback");
    require(settings_values(manager.get())["appearance"]["wallpaper"].asString() == imagePath.toStdString(),
            "a temporarily missing image does not erase the selection");
    changes = Json::Value(Json::objectValue);
    changes["appearance"]["panel_background"] = "#141618";
    changes["appearance"]["cursor_size"] = 36;
    changes["window_rules"]["rules"][0]["match"] = "app_id";
    changes["window_rules"]["rules"][0]["pattern"] = "org.example.App";
    changes["window_rules"]["rules"][0]["placement"] = "floating";
    changes["window_rules"]["rules"][0]["workspace"] = 2;
    changes["screenshots"]["save"] = true;
    require(update_settings(manager, changes, error), "persist style, screenshot preferences and window rules");
    require(manager.get().appearance.panel_background.to_hex() == "#141618", "apply style immediately");
    require(manager.get().appearance.cursor_size == 36, "apply cursor size in configuration");
    require(manager.get().window_rules.at(0).workspace == 2, "retain typed window rules");
    require(manager.get().screenshots.save, "retain screenshot export preferences");
    require(manager.get().keybindings.screenshot == "Super+Shift+S", "register default screenshot binding");
    require(manager.get().keybindings.launcher_command == "nocturne-launcher", "use official default launcher");
    changes = Json::Value(Json::objectValue);
    changes["keybindings"]["launcher"] = "Shift+Meta+S";
    require(!update_settings(manager, changes, error), "detect a conflict with the screenshot shortcut");
    changes["keybindings"].clear();
    changes.removeMember("keybindings");
    changes["appearance"]["wallpaper"] = "";
    const auto away = config.string() + ".real";
    std::filesystem::rename(config, away);
    std::filesystem::create_symlink(config.filename(), config);
    changes["appearance"]["wallpaper"] = "";
    require(!update_settings(manager, changes, error), "failed filesystem target keeps live settings");
    require(!manager.get().appearance.wallpaper.empty(), "preserve live selection after a failed write");
    return 0;
}
