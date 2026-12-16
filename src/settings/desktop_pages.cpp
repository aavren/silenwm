#include "window.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/shell/theme.hpp"

#include <QComboBox>
#include <QCheckBox>
#include <QIcon>
#include <QLineEdit>
#include <QListWidget>
#include <QSpinBox>
#include <QUrl>
#include <QDesktopServices>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFontComboBox>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLockFile>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace silenwm {
namespace {

QJsonObject defaults() {
    const auto text = QByteArray::fromStdString(Json::writeString(Json::StreamWriterBuilder{}, settings_values(Config{})));
    return QJsonDocument::fromJson(text).object();
}

void omit(QJsonObject& object, std::initializer_list<const char*> names) {
    for (auto name : names) object.remove(name);
}

QJsonObject themeValues(QJsonObject appearance) {
    omit(appearance, {"wallpaper", "wallpaper_mode", "output_wallpapers"});
    return appearance;
}

QJsonObject portableSettings(const QJsonObject& current) {
    QJsonObject result;
    for (auto key : {"appearance", "layout", "workspaces", "mouse", "window_management", "window_rules",
                    "panel", "dock", "animations", "keybindings", "screenshots", "notifications"}) {
        auto group = current.value(key).toObject();
        if (key == std::string_view("appearance")) group = themeValues(group);
        if (key == std::string_view("mouse")) omit(group, {"acceleration"});
        if (key == std::string_view("workspaces")) omit(group, {"per_monitor", "persistent"});
        if (key == std::string_view("panel")) omit(group, {"width", "auto_hide", "output"});
        if (key == std::string_view("dock")) omit(group, {"pinned_apps"});
        if (key == std::string_view("animations")) omit(group, {"easing"});
        if (key == std::string_view("window_management"))
            omit(group, {"click_to_focus", "border_width", "animate", "animation_duration"});
        if (key == std::string_view("keybindings")) {
            for (const auto& name : group.keys())
                if (name == "custom" || name.endsWith("_command")) group.remove(name);
        }
        if (!group.isEmpty()) result.insert(key, group);
    }
    return result;
}

QJsonObject loadObject(const QString& path, bool& ok, qint64 limit = 16000) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit) { ok = false; return {}; }
    const auto doc = QJsonDocument::fromJson(file.read(limit + 1));
    ok = doc.isObject();
    return doc.object();
}

bool saveObject(const QString& path, const QJsonObject& object) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const auto data = QJsonDocument(object).toJson();
    return file.write(data) == data.size() && file.commit();
}

QString nocturneConfigPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/nocturne";
}

QString nocturneExecutable() {
    auto executable = QStandardPaths::findExecutable("nocturne-launcher");
    if (executable.isEmpty()) {
        const auto local = QDir::homePath() + "/.local/bin/nocturne-launcher";
        if (QFileInfo(local).isExecutable()) executable = local;
    }
    return executable;
}

QStringList installedThemes(bool cursor) {
    auto locations = QIcon::themeSearchPaths();
    if (cursor) {
        locations.append(qEnvironmentVariable("XCURSOR_PATH").split(':', Qt::SkipEmptyParts));
        locations.append(QDir::homePath() + "/.icons");
        locations.append("/usr/share/icons");
    }
    QStringList names;
    for (auto path : locations) {
        if (path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
        const QDir folder(path);
        for (const auto& name : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto candidate = folder.filePath(name + (cursor ? "/cursors" : "/index.theme"));
            if (cursor ? QFileInfo(candidate).isDir() : QFileInfo(candidate).isFile()) names.append(name);
        }
    }
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    return names;
}

QJsonObject readTheme(const QString& path, bool& ok) {
    auto data = loadObject(path, ok);
    const auto allowed = themeValues(defaults().value("appearance").toObject());
    for (const auto& key : data.keys()) {
        if (!allowed.contains(key) || data.value(key).type() != allowed.value(key).type()) { ok = false; break; }
        if (allowed.value(key).isString() && allowed.value(key).toString().startsWith('#') &&
            !Color::try_from_hex(data.value(key).toString().toStdString())) { ok = false; break; }
    }
    if (data.isEmpty()) ok = false;
    return ok ? data : QJsonObject{};
}

} // namespace

void SettingsWindow::overview() {
    const auto open = [this](const QString& title, const QString& text, int category) {
        auto* button = new QPushButton("Open", content_);
        row(title, text, button);
        connect(button, &QPushButton::clicked, this, [this, category] { navigation_->setCurrentRow(category); });
    };
    open("Style", "Choose a theme or customize individual colors.", Style);
    open("Wallpaper", "Switch wallpapers without restarting your session.", Wallpaper);
    open("Displays", "Arrange and test connected displays.", Displays);
    auto* exportButton = new QPushButton("Export", content_);
    auto* importButton = new QPushButton("Import", content_);
    auto* reset = new QPushButton("Reset preferences", content_);
    row("Export settings", "Export portable preferences, excluding commands, wallpapers and hardware arrangements.", exportButton);
    row("Import settings", "Apply portable preferences after validation.", importButton);
    row("Reset preferences", "Restore the portable preferences to their defaults.", reset);
    connect(exportButton, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, "Export settings", "silenwm-settings.json", "JSON files (*.json)");
        if (!path.isEmpty() && !saveObject(path, portableSettings(config_))) status("Could not export settings.");
    });
    connect(importButton, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Import settings", {}, "JSON files (*.json)");
        if (path.isEmpty()) return;
        bool ok;
        const auto changes = loadObject(path, ok);
        if (!ok || changes.isEmpty() || changes != portableSettings(changes)) { status("This settings file contains unsupported fields."); return; }
        send({{"command", "set_settings"}, {"changes", changes}});
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Reset desktop preferences", "Restore portable preferences to defaults?") == QMessageBox::Yes)
            send({{"command", "set_settings"}, {"changes", portableSettings(defaults())}});
    });
}

void SettingsWindow::fontPicker(const QString& label, const QString& key, bool fixed) {
    auto* family = new QFontComboBox(content_);
    family->setMaximumWidth(250);
    if (fixed) family->setFontFilters(QFontComboBox::MonospacedFonts);
    row(label, {}, family);
    bind("appearance", key, [family](const QJsonValue& value) {
        const QSignalBlocker blocker(family);
        family->setEnabled(value.isString());
        family->setCurrentFont(QFont(value.toString()));
    });
    connect(family, &QFontComboBox::activated, this, [this, family, key] {
        change("appearance", key, family->currentFont().family());
    });
}

void SettingsWindow::themePicker(const QString& label, const QString& key, bool cursor) {
    QList<QPair<QString, QString>> options{{"System default", {}}};
    for (const auto& theme : installedThemes(cursor)) options.emplaceBack(theme, theme);
    select(label, "Applications with their own theme may need to reopen.", "appearance", key, options);
}

void SettingsWindow::fontSizePicker(const QString& label, const QString& key) {
    auto* size = new QComboBox(content_);
    size->addItem("Interface default", 0);
    for (int pixels = 9; pixels <= 24; ++pixels)
        size->addItem(QString("%1 px").arg(pixels), pixels);
    row(label, {}, size);
    bind("appearance", key, [size](const QJsonValue& field) {
        const QSignalBlocker blocker(size);
        size->setEnabled(field.isDouble());
        size->setCurrentIndex(size->findData(field.toInt()));
    });
    connect(size, &QComboBox::activated, this, [this, size, key] {
        change("appearance", key, size->currentData().toInt());
    });
}

void SettingsWindow::appearance() {
    themes();
    const QList<QPair<QString, QString>> colors{
        {"Desktop fallback", "background"}, {"Panel background", "panel_background"},
        {"Dock background", "dock_background"}, {"Menu background", "menu_background"},
        {"Settings background", "settings_background"}, {"Elevated surfaces", "elevated"},
        {"Primary text", "primary_text"}, {"Secondary text", "secondary_text"}, {"Accent", "accent"},
        {"Selected items", "selected"}, {"Hover surface", "hover"}, {"Focused window border", "focused_border"},
        {"Unfocused window border", "unfocused_border"}, {"Separators", "separator"}
    };
    for (const auto& [label, key] : colors) color(label, key);
    fontPicker("Interface font", "font_family");
    fontPicker("Monospace font", "monospace", true);
    integer("Interface font size", {}, "appearance", "font_size", 9, 20, " px");
    fontSizePicker("Settings font size", "settings_font_size");
    fontSizePicker("Panel font size", "panel_font_size");
    themePicker("Icon theme", "icon_theme", false);
    themePicker("Cursor theme", "cursor_theme", true);
    integer("Cursor size", {}, "appearance", "cursor_size", 12, 96, " px");
    integer("Focused border thickness", {}, "appearance", "border_width", 0, 32, " px");
    integer("Unfocused border thickness", {}, "appearance", "inactive_border_width", 0, 32, " px");
    integer("Inner gaps", {}, "layout", "inner_gap", 0, 256, " px");
    integer("Outer gaps", {}, "layout", "outer_gap", 0, 256, " px");
    toggle("Shell animations", "Hover feedback and overlay fades.", "animations", "shell");
    toggle("Window animations", "Animate compositor-managed window movement.", "animations", "enabled");
    integer("Window animation duration", {}, "animations", "duration", 0, 2000, " ms");
}

void SettingsWindow::themes() {
    auto dark = themeValues(defaults().value("appearance").toObject());
    auto obsidian = dark;
    obsidian.insert("panel_background", "#08090A");
    obsidian.insert("dock_background", "#101113");
    obsidian.insert("menu_background", "#111214");
    obsidian.insert("settings_background", "#08090A");
    auto graphite = dark;
    graphite.insert("panel_background", "#17191B");
    graphite.insert("dock_background", "#202225");
    graphite.insert("menu_background", "#202225");
    graphite.insert("settings_background", "#17191B");
    const auto apply = [this](const QJsonObject& values) {
        send({{"command", "set_settings"}, {"changes", QJsonObject{{"appearance", values}}}});
    };
    auto* builtin = new QComboBox(content_);
    builtin->addItem("Silen Dark", dark);
    builtin->addItem("Obsidian", obsidian);
    builtin->addItem("Graphite", graphite);
    builtin->setCurrentIndex(-1);
    row("Built-in themes", "Choose a preset to apply it immediately.", builtin);
    connect(builtin, &QComboBox::activated, this, [builtin, apply] { apply(builtin->currentData().toJsonObject()); });
    auto* reset = new QPushButton("Reset style to defaults", content_);
    row("Restore style", {}, reset);
    connect(reset, &QPushButton::clicked, this, [apply, dark] { apply(dark); });
    auto* manage = new QPushButton("Manage themes", content_);
    row("Custom themes", "Save, preview and exchange appearance preferences.", manage);
    connect(manage, &QPushButton::clicked, this, [this, apply] {
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/silenwm/themes";
        if (!QDir().mkpath(directory)) { status("Could not open the themes directory."); return; }
        const QDir files(directory);
        QDialog dialog(this);
        dialog.setWindowTitle("Custom Silen themes");
        auto* layout = new QVBoxLayout(&dialog);
        auto* choices = new QComboBox(&dialog);
        auto* feedback = new QLabel(&dialog);
        feedback->setWordWrap(true);
        layout->addWidget(choices);
        layout->addWidget(feedback);
        const auto refresh = [&] {
            choices->clear();
            for (const auto& name : files.entryList({"*.json"}, QDir::Files | QDir::NoSymLinks))
                choices->addItem(QFileInfo(name).completeBaseName(), files.filePath(name));
        };
        const auto namePrompt = [&](const QString& title) {
            bool ok;
            const auto name = QInputDialog::getText(&dialog, title, "Theme name", QLineEdit::Normal, {}, &ok).trimmed();
            if (!ok || name.isEmpty()) return QString{};
            if (name.size() > 64 || name.startsWith('.') || name.contains('/') || name.contains('\\')) {
                feedback->setText("Choose a short name without path separators.");
                return QString{};
            }
            return files.filePath(name + ".json");
        };
        const auto button = [&](const QString& label, const auto& action) {
            auto* control = new QPushButton(label, &dialog);
            layout->addWidget(control);
            connect(control, &QPushButton::clicked, &dialog, action);
        };
        const auto selected = [&] { return choices->currentData().toString(); };
        button("Save current theme", [&] {
            const auto path = namePrompt("Save current theme");
            if (path.isEmpty()) return;
            if (QFileInfo::exists(path) && QMessageBox::question(&dialog, "Replace theme", "Replace this saved theme?") != QMessageBox::Yes)
                return;
            if (!saveObject(path, themeValues(config_.value("appearance").toObject()))) feedback->setText("Could not save this theme.");
            else refresh();
        });
        button("Preview or apply", [&] {
            bool ok;
            const auto data = readTheme(selected(), ok);
            if (!ok) { feedback->setText("Choose a valid saved theme."); return; }
            QDialog preview(&dialog);
            preview.setWindowTitle(choices->currentText());
            auto* arrangement = new QVBoxLayout(&preview);
            auto* example = new QLabel("Silen Settings\nPreview of the selected theme", &preview);
            auto* accept = new QPushButton("Apply", &preview);
            arrangement->addWidget(example);
            arrangement->addWidget(accept);
            AppearanceConfig sample;
            for (const auto& [key, member] : appearance_colors)
                if (const auto color = Color::try_from_hex(data.value(key).toString().toStdString())) sample.*member = *color;
            sample.font_family = data.value("font_family").toString("sans-serif").toStdString();
            sample.font_size = qBound(9, data.value("font_size").toInt(12), 20);
            const ShellTheme theme(sample, false);
            preview.setStyleSheet(theme.widgetStyle());
            preview.setFont(theme.font(ShellTheme::Text::Body));
            connect(accept, &QPushButton::clicked, &preview, [&] { apply(data); preview.accept(); });
            preview.exec();
        });
        button("Rename theme", [&] {
            if (selected().isEmpty()) return;
            const auto path = namePrompt("Rename theme");
            if (path.isEmpty()) return;
            if (!QFile::rename(selected(), path)) feedback->setText("Could not rename this theme.");
            else refresh();
        });
        button("Delete theme", [&] {
            if (selected().isEmpty() ||
                QMessageBox::question(&dialog, "Delete theme", "Delete the selected saved theme?") != QMessageBox::Yes) return;
            if (!QFile::remove(selected())) feedback->setText("Could not delete this theme.");
            else refresh();
        });
        button("Import theme", [&] {
            const auto source = QFileDialog::getOpenFileName(&dialog, "Import theme", {}, "JSON files (*.json)");
            if (source.isEmpty()) return;
            bool ok;
            const auto data = readTheme(source, ok);
            if (!ok) { feedback->setText("This theme contains invalid or unsupported properties."); return; }
            const auto target = namePrompt("Name imported theme");
            if (target.isEmpty()) return;
            if (QFileInfo::exists(target) || !saveObject(target, data)) feedback->setText("Could not save the imported theme.");
            else refresh();
        });
        button("Export theme", [&] {
            bool ok;
            const auto data = readTheme(selected(), ok);
            if (!ok) return;
            const auto path = QFileDialog::getSaveFileName(&dialog, "Export theme", {}, "JSON files (*.json)");
            if (!path.isEmpty() && !saveObject(path, data)) feedback->setText("Could not export this theme.");
        });
        refresh();
        dialog.exec();
    });
}

void SettingsWindow::launcher() {
    const auto executable = nocturneExecutable();
    row("Nocturne", executable.isEmpty() ? "Installation required. Run just install from the SilenWM repository."
                                         : executable + "\nThe SilenWM installer targets Nocturne 0.2.0.");
    auto* shortcut = new QLabel(content_);
    row("Launcher shortcut", "Edit the binding on the Keyboard shortcuts page.", shortcut);
    bind("keybindings", "launcher", [shortcut](const QJsonValue& field) { shortcut->setText(field.toString()); });
    auto* open = new QPushButton("Open Nocturne", content_);
    open->setEnabled(!executable.isEmpty());
    row("Launch", {}, open);
    connect(open, &QPushButton::clicked, this, [this] { send({{"command", "open_launcher"}}); });

    const auto directory = nocturneConfigPath();
    const auto path = directory + "/launcher.json";
    auto* folder = new QPushButton("Open configuration folder", content_);
    row("Nocturne configuration", "Changes are read the next time Nocturne opens.", folder);
    connect(folder, &QPushButton::clicked, this, [this, directory] {
        if (!QDir().mkpath(directory) || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
            status("Could not open the Nocturne configuration directory.");
    });
    bool valid = true;
    const auto stored = QFileInfo::exists(path) ? loadObject(path, valid) : QJsonObject{};
    if (!valid) { row("Configuration error", "Fix the invalid launcher.json before editing it here."); return; }
    const auto write = [this, directory, path](const QString& key, const QJsonValue& field) {
        if (!QDir().mkpath(directory)) { status("Could not create the Nocturne configuration directory."); return; }
        QLockFile lock(path + ".lock");
        if (!lock.tryLock(0)) { status("The Nocturne configuration is busy."); return; }
        bool ok = true;
        auto data = QFileInfo::exists(path) ? loadObject(path, ok) : QJsonObject{};
        if (!ok) { status("Nocturne configuration changed and is invalid."); return; }
        data.insert(key, field);
        if (!saveObject(path, data)) status("Could not save Nocturne configuration.");
        else status("Saved Nocturne preferences for its next launch.");
    };
    const auto combo = [&](const QString& label, const QString& key, QStringList values, const QString& fallback) {
        auto* input = new QComboBox(content_);
        const auto current = stored.value(key).toString(fallback);
        if (!values.contains(current)) values.prepend(current);
        input->addItems(values);
        input->setCurrentText(current);
        row(label, {}, input);
        connect(input, &QComboBox::textActivated, this, [write, key](const QString& item) { write(key, item); });
    };
    combo("Nocturne theme", "theme", {"matte", "catppuccin", "tokyo", "nord", "gruvbox", "everforest", "rosepine"}, "matte");
    combo("Nocturne icon theme", "icon_theme", installedThemes(false), "Adwaita");
    auto* max = new QSpinBox(content_);
    max->setRange(1, 200);
    max->setValue(stored.value("max_results").toInt(30));
    max->setKeyboardTracking(false);
    row("Maximum search results", {}, max);
    connect(max, &QSpinBox::valueChanged, this, [write](int count) { write("max_results", count); });
    auto* descriptions = new QCheckBox(content_);
    descriptions->setChecked(stored.value("show_descriptions").toBool(true));
    row("Show descriptions", {}, descriptions);
    connect(descriptions, &QCheckBox::toggled, this, [write](bool on) { write("show_descriptions", on); });
    auto* terminal = new QLineEdit(stored.value("terminal").toString("kitty"), content_);
    terminal->setMaxLength(128);
    row("Terminal executable", "Used by Nocturne's fallback launch path.", terminal);
    connect(terminal, &QLineEdit::editingFinished, this, [write, terminal] {
        if (!terminal->text().trimmed().isEmpty()) write("terminal", terminal->text().trimmed());
    });
}

void SettingsWindow::screenshots() {
    const QList<QPair<QString, QString>> choices{{"Select a region", "region"}, {"Capture the focused output", "monitor"},
        {"Capture the focused window area", "window"}, {"Capture all connected outputs", "all"}};
    for (const auto& [label, mode] : choices) {
        auto* capture = new QPushButton("Capture", content_);
        row(label, mode == "window" ? "Captures the visible pixels inside the focused window's rectangle." : QString{}, capture);
        connect(capture, &QPushButton::clicked, this, [this, mode] { send({{"command", "screenshot"}, {"mode", mode}}); });
    }
    auto* shortcut = new QLabel(content_);
    row("Region shortcut", "Change this binding on the Keyboard shortcuts page.", shortcut);
    bind("keybindings", "screenshot", [shortcut](const QJsonValue& field) { shortcut->setText(field.toString()); });
    toggle("Copy PNG to clipboard", "The compositor retains the image until the clipboard changes.", "screenshots", "clipboard");
    toggle("Show notification", "Show a Silen banner after a successful capture.", "screenshots", "notification");
    if (!QStandardPaths::findExecutable("canberra-gtk-play").isEmpty())
        toggle("Play camera sound", {}, "screenshots", "sound");
    else row("Camera sound", "Unavailable without canberra-gtk-play.");
    toggle("Save screenshot files", "When file saving is off, screenshots go to the clipboard.", "screenshots", "save");
    auto* directory = new QPushButton("Choose directory", content_);
    row("Screenshot directory", "Defaults to ~/Pictures/Screenshots.", directory);
    bind("screenshots", "directory", [directory](const QJsonValue& field) {
        const auto path = field.toString();
        const auto name = QFileInfo(path).fileName();
        directory->setText(path.isEmpty() ? QStringLiteral("Choose directory") : (name.isEmpty() ? path : name));
        directory->setToolTip(path);
        directory->setEnabled(field.isString());
    });
    connect(directory, &QPushButton::clicked, this, [this] {
        const auto directory = QFileDialog::getExistingDirectory(this, "Screenshot directory", QDir::homePath());
        if (!directory.isEmpty()) change("screenshots", "directory", directory);
    });
    auto* format = new QLineEdit(content_);
    row("Filename format", "Use strftime fields such as %Y or %H. SilenWM appends .png.", format);
    bind("screenshots", "filename", [format](const QJsonValue& field) { if (!format->hasFocus()) format->setText(field.toString()); });
    connect(format, &QLineEdit::editingFinished, this, [this, format] { change("screenshots", "filename", format->text()); });
}

void SettingsWindow::notifications() {
    toggle("Show notification banners", {}, "notifications", "visible");
    toggle("Do Not Disturb", "Retain incoming items in history and suppress banners.", "notifications", "do_not_disturb");
    integer("Default timeout", "Used when an application requests the server default.", "notifications", "timeout",
        1000, 30000, " ms");
    select("Banner position", {}, "notifications", "position",
        {{"Top right", "top-right"}, {"Top left", "top-left"}, {"Bottom right", "bottom-right"}, {"Bottom left", "bottom-left"}});
    auto* history = new QLabel(content_);
    history->setTextFormat(Qt::PlainText);
    history->setWordWrap(true);
    history->setText("Loading notification history…");
    auto* refresh = new QPushButton("Refresh history", content_);
    row("Session history", {}, refresh);
    page_->addWidget(history);
    const auto load = [history] {
        auto msg = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                  "org.freedesktop.Notifications", "GetSilenHistory");
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 3000), history);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, history, [history](auto* reply) {
            const QDBusPendingReply<QStringList> result = *reply;
            reply->deleteLater();
            history->setText(result.isError() ? "The Silen notification service is unavailable on this session bus."
                : result.value().isEmpty() ? "No notifications in this session." : result.value().join("\n\n"));
        });
    };
    connect(refresh, &QPushButton::clicked, this, load);
    load();
}

void SettingsWindow::session() {
    auto* exit = new QPushButton("Log out of SilenWM", content_);
    row("End this desktop session", "Running applications in this SilenWM session will close.", exit);
    connect(exit, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Log out", "End this SilenWM session?") == QMessageBox::Yes)
            send({{"command", "quit"}});
    });
    row("Session capabilities", "The panel session menu shows system power actions when systemd-logind authorizes them.");
}

} // namespace silenwm
