#include "window.hpp"
#include "service_pages.hpp"
#include "wallpaper_picker.hpp"

#include "silenwm/common/config.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/panel/dock_pins.hpp"
#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/theme.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QFileInfo>
#include <QFile>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QVBoxLayout>

namespace silenwm {
namespace {

const QStringList pages{"Appearance", "Displays", "Window management", "Workspaces", "Keyboard shortcuts",
    "Panel and dock", "Mouse and touchpad", "Network", "Audio", "Startup applications", "About"};
const QStringList descriptions{
    "Choose a desktop background and adjust the shell typography, borders and spacing.",
    "Inspect connected outputs and their current settings.",
    "Choose how windows tile, float and receive focus.",
    "Set how many workspaces are available on each output.",
    "Edit the shortcuts used by the compositor.",
    "Choose what the top panel and application dock show.",
    "Adjust the libinput features available on connected devices.",
    "Inspect interfaces and manage connections through NetworkManager.",
    "Manage devices through the PulseAudio-compatible server.",
    "Choose applications to start when SilenWM begins.",
    "Inspect the running SilenWM build and system hardware."
};

QLabel* detail(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setProperty("detail", true);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QString shellQuote(QString text) {
    return "'" + text.replace("'", "'\\''") + "'";
}

QString fromProc(const QString& path, const QByteArray& key) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    while (!file.atEnd()) {
        const auto line = file.readLine();
        if (line.startsWith(key)) return QString::fromUtf8(line.mid(line.indexOf(':') + 1).trimmed());
    }
    return {};
}

QString shortcutText(QKeySequence sequence) {
    if (sequence.isEmpty()) return {};
    auto spec = sequence.toString(QKeySequence::PortableText);
    spec.replace("Meta+", "Super+");
    if (spec.endsWith("++")) {
        spec.chop(1);
        spec += "plus";
    }
    return spec;
}

QString shortcutName(QString key) {
    if (key.isEmpty()) return key;
    key.replace('_', ' ');
    key[0] = key[0].toUpper();
    return key;
}

} // namespace

SettingsWindow::SettingsWindow()
    : ipc_({}, [this](const QJsonObject& state) { receive(state); },
           [this](const QJsonObject& reply) {
        status(reply.value("ok").toBool() ? QString{} : reply.value("error").toString());
        if (!reply.value("ok").toBool()) {
            for (const auto& sync : bindings_) sync();
            if (livePage_) livePage_();
        }
    }) {
    setWindowTitle("Silen Settings");
    resize(920, 680);
    setMinimumSize(680, 460);
    Applications::initializeIconTheme();

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto* sidebar = new QWidget(this);
    sidebar->setFixedWidth(212);
    auto* nav = new QVBoxLayout(sidebar);
    nav->setContentsMargins(16, 22, 16, 16);
    auto* title = new QLabel("Silen Settings", sidebar);
    auto font = title->font();
    font.setPixelSize(18);
    font.setBold(true);
    title->setFont(font);
    nav->addWidget(title);
    nav->addSpacing(14);
    auto* catalog = new QListWidget(sidebar);
    catalog->addItems(pages);
    nav->addWidget(catalog);
    root->addWidget(sidebar);
    auto* divider = new QFrame(this);
    divider->setProperty("separator", true);
    divider->setFixedWidth(1);
    root->addWidget(divider);

    auto* right = new QWidget(this);
    auto* area = new QVBoxLayout(right);
    area->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(right);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pageContainer_ = new QWidget(scroll);
    new QVBoxLayout(pageContainer_);
    pageContainer_->layout()->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(pageContainer_);
    area->addWidget(scroll);
    status_ = detail("Connecting to SilenWM…", right);
    status_->setContentsMargins(24, 4, 24, 10);
    area->addWidget(status_);
    root->addWidget(right, 1);
    connect(catalog, &QListWidget::currentRowChanged, this, [this, scroll](int index) {
        showPage(index);
        scroll->ensureVisible(0, 0);
    });
    updateTheme();
    catalog->setCurrentRow(0);
    ipc_.start();
}

void SettingsWindow::showPage(int category) {
    if (category < 0 || category >= pages.size()) return;
    if (category_ == 4 && category != 4 && !state_.isEmpty())
        ipc_.send({{"command", "record_shortcut"}, {"active", false}});
    category_ = category;
    bindings_.clear();
    livePage_ = {};
    delete content_;
    content_ = new QWidget(pageContainer_);
    pageContainer_->layout()->addWidget(content_);
    page_ = new QVBoxLayout(content_);
    page_->setContentsMargins(26, 22, 26, 18);
    page_->setSpacing(0);
    auto* heading = new QLabel(pages[category], content_);
    auto font = heading->font();
    font.setPixelSize(30);
    font.setWeight(QFont::DemiBold);
    heading->setFont(font);
    page_->addWidget(heading);
    page_->addSpacing(6);
    page_->addWidget(detail(descriptions[category], content_));
    page_->addSpacing(22);
    switch (category) {
    case 0: appearance(); break;
    case 1: displays(); break;
    case 2: windowManagement(); break;
    case 3: workspaces(); break;
    case 4: keyboard(); break;
    case 5: panel(); break;
    case 6: inputDevices(); break;
    case 7: page_->addWidget(networkSettings(content_)); break;
    case 8: page_->addWidget(audioSettings(content_)); break;
    case 9: startup(); break;
    case 10: about(); break;
    }
    page_->addStretch(1);
    if (livePage_) livePage_();
}

void SettingsWindow::receive(const QJsonObject& state) {
    const auto previous = config_;
    const bool pointersChanged = state_.value("pointers") != state.value("pointers");
    state_ = state;
    config_ = state.value("settings").toObject();
    if (state_.isEmpty()) status("SilenWM IPC is disconnected.");
    else if (previous.isEmpty()) status({});
    if (previous != config_) {
        updateTheme();
        for (const auto& sync : bindings_) sync();
    }
    if (pointersChanged && category_ == 6) showPage(6);
    else if (livePage_) livePage_();
}

void SettingsWindow::updateTheme() {
    auto look = config_.value("appearance").toObject();
    look.remove("wallpaper");
    look.remove("wallpaper_mode");
    look.remove("output_wallpapers");
    if (look == themed_ && !styleSheet().isEmpty()) return;
    themed_ = look;
    AppearanceConfig config;
    const auto set = [&look](Color& color, const QString& key) {
        if (const auto decoded = Color::try_from_hex(look.value(key).toString().toStdString())) color = *decoded;
    };
    set(config.surface, "surface");
    set(config.accent, "accent");
    set(config.focused_border, "focused_border");
    set(config.unfocused_border, "unfocused_border");
    set(config.primary_text, "primary_text");
    set(config.secondary_text, "secondary_text");
    config.font_size = look.value("font_size").toInt(config.font_size);
    config.font_family = look.value("font_family").toString(QString::fromStdString(config.font_family)).toStdString();
    const ShellTheme theme(config, false);
    setFont(theme.font(ShellTheme::Text::Body));
    auto colors = palette();
    colors.setColor(QPalette::Highlight, theme.selected);
    colors.setColor(QPalette::HighlightedText, theme.text);
    colors.setColor(QPalette::Link, theme.accent);
    colors.setColor(QPalette::Text, theme.text);
    colors.setColor(QPalette::ButtonText, theme.text);
    setPalette(colors);
    setStyleSheet(theme.widgetStyle());
}

void SettingsWindow::status(const QString& message) {
    status_->setText(message);
    status_->setVisible(!message.isEmpty());
}

void SettingsWindow::send(const QJsonObject& command) {
    if (!ipc_.send(command)) status("Connect to a running SilenWM session to change settings.");
}

void SettingsWindow::change(const QString& section, const QString& key, const QJsonValue& value) {
    send({{"command", "set_settings"}, {"changes", QJsonObject{{section, QJsonObject{{key, value}}}}}});
}

QJsonValue SettingsWindow::value(const QString& section, const QString& key) const {
    return config_.value(section).toObject().value(key);
}

void SettingsWindow::bind(const QString& section, const QString& key, Sync reader) {
    bindings_.append([this, section, key, reader = std::move(reader)] { reader(value(section, key)); });
    bindings_.last()();
}

void SettingsWindow::row(const QString& label, const QString& description, QWidget* control) {
    auto* separator = new QFrame(content_);
    separator->setProperty("separator", true);
    separator->setFixedHeight(1);
    page_->addWidget(separator);
    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 10, 0, 10);
    line->setSpacing(18);
    auto* labels = new QVBoxLayout;
    labels->setSpacing(3);
    auto* heading = new QLabel(label, content_);
    heading->setTextFormat(Qt::PlainText);
    labels->addWidget(heading);
    if (!description.isEmpty()) labels->addWidget(detail(description, content_));
    line->addLayout(labels, 1);
    if (control) {
        control->setAccessibleName(label);
        line->addWidget(control, 0, Qt::AlignVCenter);
    }
    page_->addLayout(line);
}

void SettingsWindow::toggle(const QString& label, const QString& description, const QString& section, const QString& key) {
    auto* control = new QCheckBox(content_);
    row(label, description, control);
    bind(section, key, [control](const QJsonValue& field) {
        const QSignalBlocker blocker(control);
        control->setEnabled(field.isBool());
        control->setChecked(field.toBool());
    });
    connect(control, &QCheckBox::toggled, this, [this, section, key](bool enabled) { change(section, key, enabled); });
}

void SettingsWindow::integer(const QString& label, const QString& description, const QString& section, const QString& key,
                             int low, int high, const QString& suffix) {
    auto* control = new QSpinBox(content_);
    control->setRange(low, high);
    control->setSuffix(suffix);
    control->setKeyboardTracking(false);
    row(label, description, control);
    bind(section, key, [control](const QJsonValue& field) {
        const QSignalBlocker blocker(control);
        control->setEnabled(field.isDouble());
        control->setValue(field.toInt());
    });
    connect(control, &QSpinBox::valueChanged, this, [this, section, key](int amount) { change(section, key, amount); });
}

void SettingsWindow::select(const QString& label, const QString& description, const QString& section, const QString& key,
                            const QList<QPair<QString, QString>>& choices) {
    auto* control = new QComboBox(content_);
    for (const auto& [title, data] : choices) control->addItem(title, data);
    row(label, description, control);
    bind(section, key, [control](const QJsonValue& field) {
        const QSignalBlocker blocker(control);
        control->setEnabled(field.isString());
        control->setCurrentIndex(control->findData(field.toString()));
    });
    connect(control, &QComboBox::activated, this, [this, control, section, key] {
        change(section, key, control->currentData().toString());
    });
}

void SettingsWindow::color(const QString& label, const QString& key) {
    auto* control = new QPushButton(content_);
    row(label, {}, control);
    bind("appearance", key, [control](const QJsonValue& field) {
        control->setEnabled(field.isString());
        control->setText(field.toString().toUpper());
    });
    connect(control, &QPushButton::clicked, this, [this, key] {
        const auto chosen = QColorDialog::getColor(QColor(value("appearance", key).toString()), this);
        if (chosen.isValid()) change("appearance", key, chosen.name());
    });
}

void SettingsWindow::appearance() {
    auto* wallpaper = new WallpaperPicker([this](const QString& key, const QJsonValue& item) {
        if (key == "all") {
            send({{"command", "set_settings"}, {"changes", QJsonObject{
                {"appearance", QJsonObject{{"wallpaper", item}, {"output_wallpapers", QJsonObject{}}}}}}});
        } else change("appearance", key, item);
    }, content_);
    page_->addWidget(wallpaper);
    livePage_ = [this, wallpaper] {
        wallpaper->setEnabled(!config_.isEmpty());
        wallpaper->synchronize(config_.value("appearance").toObject(), state_.value("outputs").toArray());
    };
    select("Wallpaper fitting", {}, "appearance", "wallpaper_mode",
           {{"Fill", "fill"}, {"Fit", "fit"}, {"Center", "center"}, {"Stretch", "stretch"}});
    integer("Window border thickness", {}, "appearance", "border_width", 0, 32, " px");
    color("Focused window border", "focused_border");
    color("Inactive window border", "unfocused_border");
    color("Desktop fallback color", "background");
    color("Shell accent", "accent");
    integer("Inner gaps", {}, "layout", "inner_gap", 0, 256, " px");
    integer("Outer gaps", {}, "layout", "outer_gap", 0, 256, " px");
    auto* family = new QFontComboBox(content_);
    family->setMaximumWidth(250);
    row("Interface font", {}, family);
    bind("appearance", "font_family", [family](const QJsonValue& field) {
        const QSignalBlocker blocker(family);
        family->setEnabled(field.isString());
        family->setCurrentFont(QFont(field.toString()));
    });
    connect(family, &QFontComboBox::activated, this, [this, family] {
        change("appearance", "font_family", family->currentFont().family());
    });
    integer("Interface font size", {}, "appearance", "font_size", 9, 20, " px");
    toggle("Shell animations", "Hover feedback and overlay fades.", "animations", "shell");
    toggle("Window animations", "Animate compositor-managed window resizing and movement.", "animations", "enabled");
    integer("Window animation duration", {}, "animations", "duration", 0, 2000, " ms");
    row("Window corner radius", "The current renderer exposes square window borders.");
    auto* reset = new QPushButton("Reset appearance", content_);
    row("Defaults", "Restore wallpaper, typography, borders, gaps and animation defaults.", reset);
    connect(reset, &QPushButton::clicked, this, [this] {
        const auto defaults = settings_values(Config{});
        const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(Json::writeString(Json::StreamWriterBuilder{}, defaults)));
        const auto root = doc.object();
        const auto layout = root.value("layout").toObject();
        auto animations = root.value("animations").toObject();
        animations.remove("easing");
        send({{"command", "set_settings"}, {"changes", QJsonObject{
            {"appearance", root.value("appearance")}, {"animations", animations},
            {"layout", QJsonObject{{"inner_gap", layout.value("inner_gap")}, {"outer_gap", layout.value("outer_gap")}}}}}});
    });
}

void SettingsWindow::windowManagement() {
    select("Default layout", {}, "layout", "mode", {{"Horizontal master stack", "tiling"},
        {"Vertical master stack", "vertical"}, {"Grid", "grid"}, {"Monocle", "monocle"}, {"Floating", "floating"}});
    auto* ratio = new QDoubleSpinBox(content_);
    ratio->setRange(10, 90);
    ratio->setDecimals(1);
    ratio->setSuffix(" %");
    ratio->setKeyboardTracking(false);
    row("Master window ratio", "Share of the tiling area reserved for the master pane.", ratio);
    bind("layout", "master_ratio", [ratio](const QJsonValue& field) {
        const QSignalBlocker blocker(ratio);
        ratio->setEnabled(field.isDouble());
        ratio->setValue(field.toDouble() * 100);
    });
    connect(ratio, &QDoubleSpinBox::valueChanged, this, [this](double percent) {
        change("layout", "master_ratio", percent / 100);
    });
    integer("Inner gaps", {}, "layout", "inner_gap", 0, 256, " px");
    integer("Outer gaps", {}, "layout", "outer_gap", 0, 256, " px");
    toggle("Focus follows pointer", {}, "window_management", "focus_follows_mouse");
    toggle("Center floating windows", {}, "window_management", "center_floating");
    integer("Window border thickness", {}, "appearance", "border_width", 0, 32, " px");
    color("Focused window border", "focused_border");
    color("Inactive window border", "unfocused_border");
    row("Floating and fullscreen", "Use the assigned shortcuts to toggle these modes. Super + drag moves or resizes floating windows.");
    row("Window rules", "Per-application rules and alternative fullscreen policies are currently unavailable.");
}

void SettingsWindow::workspaces() {
    integer("Workspaces per output", "Each connected output has its own numbered workspaces.", "workspaces", "count", 1, 32);
    toggle("Show empty workspaces", {}, "panel", "show_empty_workspaces");
    integer("Default workspace", "Initial workspace on connected outputs for the next session.",
            "workspaces", "default_workspace", 1, 32);
    auto* names = new QPushButton("Edit workspace names", content_);
    row("Workspace names", "Names appear in panel tooltips. Workspace buttons keep their numbers.", names);
    connect(names, &QPushButton::clicked, this, [this] {
        QStringList before;
        for (const auto& item : value("workspaces", "names").toArray()) before.append(item.toString());
        bool ok = false;
        const auto text = QInputDialog::getMultiLineText(this, "Workspace names",
            "Enter one name per workspace. Leave a line empty to use its number.", before.join('\n'), &ok);
        if (!ok) return;
        auto list = text.split('\n');
        while (!list.isEmpty() && list.last().trimmed().isEmpty()) list.removeLast();
        change("workspaces", "names", QJsonArray::fromStringList(list));
    });
    row("Output assignment", "Each output owns its workspace list. Dynamic assignment is currently unavailable.");
    row("Workspace shortcuts", "Edit workspace switching and window movement under Keyboard shortcuts.");
}

void SettingsWindow::keyboard() {
    const auto allDefaults = settings_values(Config{})["keybindings"];
    auto defaults = QJsonDocument::fromJson(QByteArray::fromStdString(
        Json::writeString(Json::StreamWriterBuilder{}, allDefaults))).object();
    defaults.remove("custom");
    for (const auto& key : defaults.keys()) if (key.endsWith("_command")) defaults.remove(key);
    auto* restore = new QPushButton("Restore default shortcuts", content_);
    row("Standard shortcuts", "Click Record, enter a combination with a modifier, then choose Save. Custom commands stay available.", restore);
    connect(restore, &QPushButton::clicked, this, [this, defaults] {
        send({{"command", "set_settings"}, {"changes", QJsonObject{{"keybindings", defaults}}}});
    });
    auto* customList = new QComboBox(content_);
    customList->setMinimumWidth(170);
    auto* toolbar = new QWidget(content_);
    auto* tools = new QHBoxLayout(toolbar);
    tools->setContentsMargins(0, 0, 0, 0);
    auto* add = new QPushButton("Add", toolbar);
    auto* remove = new QPushButton("Remove", toolbar);
    tools->addWidget(customList);
    tools->addWidget(add);
    tools->addWidget(remove);
    row("Custom launch commands", "Commands run only when their shortcuts are activated.", toolbar);
    bind("keybindings", "custom", [customList, remove](const QJsonValue& field) {
        const auto old = customList->currentText();
        const auto data = field.toObject();
        customList->clear();
        for (const auto& key : data.keys()) customList->addItem(key, data.value(key).toString());
        if (customList->findText(old) >= 0) customList->setCurrentText(old);
        remove->setEnabled(customList->count() > 0);
    });
    connect(remove, &QPushButton::clicked, this, [this, customList] {
        auto commands = value("keybindings", "custom").toObject();
        commands.remove(customList->currentText());
        change("keybindings", "custom", commands);
    });
    connect(add, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const auto spec = QInputDialog::getText(this, "Add shortcut", "Key combination (for example Super+Alt+T)",
                                               QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || spec.isEmpty()) return;
        auto commands = value("keybindings", "custom").toObject();
        if (commands.contains(spec)) { status("This custom shortcut already exists."); return; }
        const auto command = QInputDialog::getText(this, "Add shortcut", "Application command",
                                                   QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || command.isEmpty()) return;
        commands.insert(spec, command);
        change("keybindings", "custom", commands);
    });

    const QList<QPair<QString, QStringList>> categories{
        {"Applications", {"launcher", "terminal", "open_settings"}},
        {"Window management", {"close_window", "toggle_floating", "toggle_fullscreen",
            "focus_left", "focus_right", "focus_up", "focus_down", "move_left", "move_right", "move_up", "move_down",
            "resize_left", "resize_right", "resize_up", "resize_down"}},
        {"Session", {"reload_config", "lock_screen", "quit"}}
    };
    const auto editor = [this](const QString& key) {
        auto* line = new QWidget(content_);
        auto* layout = new QHBoxLayout(line);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* edit = new QKeySequenceEdit(line);
        edit->setMaximumSequenceLength(1);
        edit->setEnabled(false);
        edit->setMinimumWidth(145);
        auto* record = new QPushButton("Record", line);
        auto* save = new QPushButton("Save", line);
        save->setEnabled(false);
        layout->addWidget(edit);
        layout->addWidget(record);
        layout->addWidget(save);
        row(shortcutName(key), {}, line);
        bind("keybindings", key, [edit, record, save](const QJsonValue& field) {
            if (edit->isEnabled()) return;
            auto str = field.toString();
            str.replace("Super+", "Meta+");
            edit->setKeySequence(QKeySequence::fromString(str, QKeySequence::PortableText));
            record->setEnabled(field.isString());
            save->setEnabled(false);
        });
        connect(record, &QPushButton::clicked, this, [this, edit, record, save] {
            send({{"command", "record_shortcut"}, {"active", true}});
            edit->setEnabled(true);
            edit->clear();
            edit->setFocus();
            record->setEnabled(false);
            save->setEnabled(true);
            QTimer::singleShot(14000, edit, [this, edit, record, save] {
                if (!edit->isEnabled()) return;
                edit->setEnabled(false);
                record->setEnabled(true);
                save->setEnabled(false);
                for (const auto& sync : bindings_) sync();
            });
        });
        connect(save, &QPushButton::clicked, this, [this, edit, record, save, key] {
            const auto shortcut = shortcutText(edit->keySequence());
            edit->setEnabled(false);
            record->setEnabled(true);
            save->setEnabled(false);
            send({{"command", "record_shortcut"}, {"active", false}});
            change("keybindings", key, shortcut);
        });
    };
    for (const auto& [title, keys] : categories) {
        row(title, {});
        for (const auto& key : keys) editor(key);
    }
    row("Switch workspaces", {});
    for (int i = 1; i <= 9; ++i) editor("workspace_" + QString::number(i));
    row("Move windows between workspaces", {});
    for (int i = 1; i <= 9; ++i) editor("move_to_workspace_" + QString::number(i));
    row("Screenshots and screen lock", "Screenshot shortcuts require an external capture tool. Screen locking requires a configured lock program.");
}

void SettingsWindow::panel() {
    toggle("Top panel", {}, "panel", "visible");
    integer("Panel height", {}, "panel", "height", 16, 80, " px");
    select("Clock format", {}, "panel", "clock_format",
        {{"24-hour", "HH:mm"}, {"12-hour", "h:mm AP"}, {"24-hour with seconds", "HH:mm:ss"}});
    toggle("Show date", {}, "panel", "show_date");
    select("Workspace appearance", {}, "panel", "workspace_style", {{"Filled", "filled"}, {"Underline", "underline"}});
    const QList<QPair<QString, QString>> modules{{"Workspaces", "workspaces"}, {"Clock", "clock"},
        {"Network", "network"}, {"Audio", "audio"}, {"Battery", "battery"}, {"System tray", "tray"}, {"Session", "session"}};
    for (const auto& [name, id] : modules) {
        auto* enabled = new QCheckBox(content_);
        row(name, {}, enabled);
        bind("panel", "modules", [enabled, id](const QJsonValue& field) {
            const QSignalBlocker blocker(enabled);
            enabled->setEnabled(field.isArray());
            enabled->setChecked(field.toArray().contains(id));
        });
        connect(enabled, &QCheckBox::toggled, this, [this, id](bool on) {
            auto values = value("panel", "modules").toArray();
            if (on && !values.contains(id)) values.append(id);
            if (!on) for (qsizetype i = values.size(); i-- > 0;) if (values.at(i) == id) values.removeAt(i);
            change("panel", "modules", values);
        });
    }
    toggle("Show dock", {}, "dock", "visible");
    select("Dock side", {}, "dock", "position", {{"Left", "left"}, {"Right", "right"}});
    integer("Dock icon size", {}, "dock", "icon_size", 16, 40, " px");
    toggle("Automatically hide dock", {}, "dock", "auto_hide");
    auto* edit = new QPushButton("Manage pins", content_);
    row("Pinned applications", "Manage the same pins used by the dock context menu.", edit);
    connect(edit, &QPushButton::clicked, this, [this] {
        ConfigManager manager;
        if (!manager.load()) { status("Could not read the dock profile."); return; }
        QStringList configured;
        for (const auto& id : manager.get().dock.pinned_apps) configured.append(QString::fromStdString(id));
        const DockPins pins(DockPins::statePath(manager.get()), configured);
        Applications applications;
        QDialog dialog(this);
        dialog.setWindowTitle("Pinned applications");
        auto* layout = new QVBoxLayout(&dialog);
        auto* list = new QListWidget(&dialog);
        layout->addWidget(list);
        auto* add = new QComboBox(&dialog);
        for (const auto& app : applications.entries()) add->addItem(app.name, app.id);
        layout->addWidget(add);
        auto* pin = new QPushButton("Pin selected application", &dialog);
        auto* unpin = new QPushButton("Unpin selected item", &dialog);
        layout->addWidget(pin);
        layout->addWidget(unpin);
        const auto refresh = [&] {
            list->clear();
            for (const auto& id : pins.items()) {
                const auto* app = applications.byId(id);
                auto* item = new QListWidgetItem(app ? app->name : id, list);
                item->setData(Qt::UserRole, id);
            }
        };
        connect(pin, &QPushButton::clicked, &dialog, [&] {
            if (!pins.setPinned(add->currentData().toString(), true)) status("Could not save pins.");
            refresh();
        });
        connect(unpin, &QPushButton::clicked, &dialog, [&] {
            if (const auto* item = list->currentItem()) {
                if (!pins.setPinned(item->data(Qt::UserRole).toString(), false)) status("Could not save pins.");
                refresh();
            }
        });
        refresh();
        dialog.resize(420, 400);
        dialog.exec();
    });
}

void SettingsWindow::startup() {
    auto* list = new QListWidget(content_);
    list->setMinimumHeight(190);
    page_->addWidget(list);
    const auto refresh = [this, list] {
        const int row = list->currentRow();
        list->clear();
        const auto disabled = value("startup", "disabled").toArray();
        for (const auto& entry : value("startup", "applications").toArray()) {
            auto* item = new QListWidgetItem(entry.toString(), list);
            item->setCheckState(disabled.contains(entry) ? Qt::Unchecked : Qt::Checked);
        }
        list->setCurrentRow(row);
    };
    livePage_ = [list, refresh] { const QSignalBlocker block(list); refresh(); };
    connect(list, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        auto disabled = value("startup", "disabled").toArray();
        if (item->checkState() == Qt::Unchecked && !disabled.contains(item->text())) disabled.append(item->text());
        if (item->checkState() == Qt::Checked)
            for (qsizetype i = disabled.size(); i-- > 0;) if (disabled.at(i) == item->text()) disabled.removeAt(i);
        change("startup", "disabled", disabled);
    });
    const auto append = [this](const QString& command) {
        auto entries = value("startup", "applications").toArray();
        if (entries.contains(command)) { status("This startup entry already exists."); return; }
        if (!command.isEmpty()) {
            entries.append(command);
            change("startup", "applications", entries);
        }
    };
    auto* addApp = new QPushButton("Add installed application", content_);
    auto* addFile = new QPushButton("Add executable", content_);
    auto* remove = new QPushButton("Remove selected entry", content_);
    row("Installed applications", {}, addApp);
    row("Custom executable", {}, addFile);
    row("Remove entry", {}, remove);
    connect(addApp, &QPushButton::clicked, this, [this, append] {
        const Applications apps;
        QStringList choices;
        for (const auto& app : apps.entries()) choices.append(app.name + " (" + app.id + ")");
        bool ok = false;
        const auto chosen = QInputDialog::getItem(this, "Startup applications", "Application", choices, 0, false, &ok);
        const auto index = choices.indexOf(chosen);
        if (ok && index >= 0) append("gio launch " + shellQuote(apps.entries().at(index).file));
    });
    connect(addFile, &QPushButton::clicked, this, [this, append] {
        const auto file = QFileDialog::getOpenFileName(this, "Choose an executable", QDir::homePath());
        if (file.isEmpty()) return;
        if (!QFileInfo(file).isExecutable()) { status("The selected file is not executable."); return; }
        append("exec " + shellQuote(file));
    });
    connect(remove, &QPushButton::clicked, this, [this, list] {
        const int index = list->currentRow();
        auto entries = value("startup", "applications").toArray();
        if (index >= 0 && index < entries.size()) {
            const auto removed = entries.at(index);
            entries.removeAt(index);
            auto disabled = value("startup", "disabled").toArray();
            for (qsizetype i = disabled.size(); i-- > 0;) if (disabled.at(i) == removed) disabled.removeAt(i);
            send({{"command", "set_settings"}, {"changes", QJsonObject{
                {"startup", QJsonObject{{"applications", entries}, {"disabled", disabled}}}}}});
        }
    });
}

void SettingsWindow::about() {
    auto* facts = detail({}, content_);
    page_->addWidget(facts);
    const auto cpu = fromProc("/proc/cpuinfo", "model name");
    const auto memory = fromProc("/proc/meminfo", "MemTotal:");
    QStringList graphics;
    const QDir drm("/sys/class/drm");
    for (const auto& card : drm.entryList({"card[0-9]*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile device(drm.filePath(card + "/device/uevent"));
        if (!device.open(QIODevice::ReadOnly)) continue;
        QStringList identity;
        for (const auto& line : device.readAll().split('\n'))
            if (line.startsWith("DRIVER=") || line.startsWith("PCI_ID=")) identity.append(QString::fromUtf8(line.mid(line.indexOf('=') + 1)));
        if (!identity.isEmpty()) graphics.append(identity.join(" · "));
    }
    livePage_ = [this, facts, cpu, memory, graphics] {
        QStringList connected;
        for (const auto& item : state_.value("outputs").toArray()) connected.append(item.toObject().value("name").toString());
        facts->setText(QStringList{
            "SilenWM  " + state_.value("version").toString("Disconnected"),
            "Build revision  " + state_.value("revision").toString("Unavailable"),
            "Backend  " + state_.value("backend").toString("Unavailable"),
            "Renderer  " + state_.value("renderer").toString("Unavailable"),
            "wlroots  " + state_.value("wlroots").toString("Unavailable"),
            "Qt  " + QString::fromLatin1(qVersion()),
            "Distribution  " + QSysInfo::prettyProductName(),
            "Kernel  " + QSysInfo::kernelVersion(),
            "CPU  " + (cpu.isEmpty() ? QSysInfo::currentCpuArchitecture() : cpu),
            "Graphics  " + (graphics.isEmpty() ? QString("Unavailable") : graphics.join(", ")),
            "Memory  " + (memory.isEmpty() ? QString("Unavailable") : memory),
            "Outputs  " + connected.join(", ")}.join("\n\n"));
    };
    auto* links = new QLabel("<a href=\"https://silenlinux.org\">Project website</a> &nbsp; "
                             "<a href=\"https://github.com/aavren/silenwm\">Source repository</a>", content_);
    links->setOpenExternalLinks(true);
    page_->addSpacing(16);
    page_->addWidget(links);
}

} // namespace silenwm
