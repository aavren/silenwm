#include "window.hpp"
#include "service_pages.hpp"
#include "wallpaper_picker.hpp"

#include "silenwm/common/config.hpp"
#include "silenwm/common/settings.hpp"
#include "silenwm/shell/applications.hpp"
#include "silenwm/shell/theme.hpp"

#include <algorithm>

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
#include <QTimer>
#include <QVBoxLayout>

namespace silenwm {
namespace {

const QStringList pages{"Overview", "Style", "Wallpaper", "Displays", "Window management", "Workspaces",
    "Panel and dock", "Application launcher", "Default apps", "Keyboard shortcuts", "Mouse and touchpad", "Screenshots",
    "Audio", "Network", "Bluetooth", "Notifications", "Startup applications", "Session", "About"};
const QStringList descriptions{
    "Access common desktop settings and manage a portable configuration.",
    "Customize colors, typography, icons, borders and motion.",
    "Choose a desktop background and adjust how it fits each display.",
    "Arrange connected outputs and test settings with automatic rollback.",
    "Choose how windows tile, float and receive focus.",
    "Set how workspaces are presented on connected outputs.",
    "Customize the top panel and the running-applications dock.",
    "Configure the external Nocturne application launcher.",
    "Choose the terminal for Super+Enter and the apps that open links and files.",
    "Find, record and customize shortcuts used by the compositor.",
    "Adjust the libinput features available on connected devices.",
    "Capture screen content and choose its destination.",
    "Manage devices through the PulseAudio-compatible server.",
    "Inspect interfaces and manage connections through NetworkManager.",
    "Check the availability of the desktop Bluetooth service.",
    "Check desktop notification integration.",
    "Choose applications to start when SilenWM begins.",
    "Manage supported desktop session actions.",
    "Inspect the running SilenWM build and system hardware."
};
const QStringList keywords{
    "import export reset backup", "theme font cursor icon accent color border", "background image picture",
    "monitor resolution refresh scale arrangement rotate", "tile layout master gap focus floating rules",
    "virtual desktop names empty count", "clock time date tray battery indicator icon",
    "Nocturne search application terminal", "terminal browser email folders text pdf image audio video file associations",
    "hotkeys binding conflict record", "input libinput pointer tapping scrolling",
    "region screenshot snip capture clipboard png", "sound speaker microphone volume pipewire",
    "wifi ethernet ip NetworkManager", "bluez pair wireless", "toast do not disturb history",
    "login autostart executable", "logout shutdown suspend idle", "hardware version graphics memory"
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
    auto* search = new QLineEdit(sidebar);
    search->setPlaceholderText("Search settings");
    search->setClearButtonEnabled(true);
    nav->addWidget(search);
    auto* catalog = new QListWidget(sidebar);
    navigation_ = catalog;
    catalog->addItems(pages);
    nav->addWidget(catalog);
    connect(search, &QLineEdit::textChanged, this, [catalog](const QString& query) {
        int first = -1;
        for (int i = 0; i < catalog->count(); ++i) {
            const bool match = (pages[i] + ' ' + keywords[i]).contains(query.trimmed(), Qt::CaseInsensitive);
            catalog->item(i)->setHidden(!match);
            if (match && first < 0) first = i;
        }
        if (first >= 0 && (catalog->currentRow() < 0 || catalog->currentItem()->isHidden())) catalog->setCurrentRow(first);
    });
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
    if (category_ == Keyboard && category != Keyboard && !state_.isEmpty())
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
    if (category == About) {
        about();
        page_->addStretch(1);
        if (livePage_) livePage_();
        return;
    }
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
    case Overview: overview(); break;
    case Style: appearance(); break;
    case Wallpaper: wallpaper(); break;
    case Displays: displays(); break;
    case Windows: windowManagement(); break;
    case Workspaces: workspaces(); break;
    case PanelDock: panel(); break;
    case Launcher: launcher(); break;
    case DefaultApps: defaultApps(); break;
    case Keyboard: keyboard(); break;
    case Pointer: inputDevices(); break;
    case Screenshots: screenshots(); break;
    case Audio: page_->addWidget(audioSettings(content_)); break;
    case Network: page_->addWidget(networkSettings(content_)); break;
    case Bluetooth: page_->addWidget(bluetoothSettings(content_)); break;
    case Notifications: notifications(); break;
    case Startup: startup(); break;
    case Session: session(); break;
    case About: break;
    }
    page_->addStretch(1);
    if (livePage_) livePage_();
}

void SettingsWindow::receive(const QJsonObject& state) {
    const auto previous = config_;
    const bool recovered = !state_.value("config_valid").toBool(true) &&
                            state.value("config_valid").toBool(true);
    const bool pointersChanged = state_.value("pointers") != state.value("pointers");
    state_ = state;
    config_ = state.value("settings").toObject();
    if (state_.isEmpty()) status("SilenWM IPC is disconnected.");
    else if (!state_.value("config_valid").toBool(true))
        status("SilenWM is using defaults. Repair the configuration file to save changes.");
    else if (previous.isEmpty() || recovered) status({});
    if (previous != config_) {
        updateTheme();
        for (const auto& sync : bindings_) sync();
    }
    if (pointersChanged && category_ == Pointer) showPage(Pointer);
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
    for (const auto& [key, member] : appearance_colors) set(config.*member, QString::fromLatin1(key));
    config.font_size = look.value("settings_font_size").toInt();
    if (!config.font_size) config.font_size = look.value("font_size").toInt(12);
    config.font_family = look.value("font_family").toString("sans-serif").toStdString();
    config.monospace = look.value("monospace").toString("monospace").toStdString();
    const auto icons = look.value("icon_theme").toString();
    QIcon::setThemeName(icons);
    if (icons.isEmpty()) Applications::initializeIconTheme();
    const ShellTheme theme(config, false);
    setFont(theme.font(ShellTheme::Text::Body));
    auto colors = palette();
    colors.setColor(QPalette::Highlight, theme.selected);
    colors.setColor(QPalette::HighlightedText, theme.text);
    colors.setColor(QPalette::Link, theme.accent);
    colors.setColor(QPalette::Text, theme.text);
    colors.setColor(QPalette::ButtonText, theme.text);
    colors.setColor(QPalette::Button, theme.secondary);
    colors.setColor(QPalette::Mid, theme.outline);
    colors.setColor(QPalette::Base, theme.settings);
    setPalette(colors);
    setStyleSheet(theme.widgetStyle());
}

void SettingsWindow::status(const QString& message) {
    status_->setText(message);
    status_->setVisible(!message.isEmpty());
}

void SettingsWindow::send(const QJsonObject& command) {
    if (ipc_.send(command)) return;
    status("Connect to a running SilenWM session to change settings.");
    for (const auto& sync : bindings_) sync();
    if (livePage_) livePage_();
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

QWidget* SettingsWindow::row(const QString& label, const QString& description, QWidget* control) {
    auto* container = new QWidget(content_);
    auto* box = new QVBoxLayout(container);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    auto* separator = new QFrame(container);
    separator->setProperty("separator", true);
    separator->setFixedHeight(1);
    box->addWidget(separator);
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
    box->addLayout(line);
    page_->addWidget(container);
    return container;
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
    auto* options = new QWidget(content_);
    auto* layout = new QHBoxLayout(options);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* control = new QPushButton(options);
    auto* reset = new QPushButton("Reset", options);
    layout->addWidget(control);
    layout->addWidget(reset);
    row(label, {}, options);
    bind("appearance", key, [control, reset](const QJsonValue& field) {
        control->setEnabled(field.isString());
        reset->setEnabled(field.isString());
        control->setText(field.toString().toUpper());
    });
    connect(control, &QPushButton::clicked, this, [this, key] {
        const auto chosen = QColorDialog::getColor(QColor(value("appearance", key).toString()), this);
        if (chosen.isValid()) change("appearance", key, chosen.name());
    });
    connect(reset, &QPushButton::clicked, this, [this, key] {
        const AppearanceConfig defaults;
        for (const auto& [name, member] : appearance_colors) {
            if (key == name) {
                change("appearance", key, QString::fromStdString((defaults.*member).to_hex()));
                return;
            }
        }
    });
}

void SettingsWindow::wallpaper() {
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
    color("Desktop fallback color", "background");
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
    toggle("Wrap directional focus", "Continue through the current workspace at an edge.",
        "window_management", "focus_wrap");
    integer("Default floating width", "Use 0 for the application size.", "window_management", "floating_width", 0, 16384, " px");
    integer("Default floating height", "Use 0 for the application size.", "window_management", "floating_height", 0, 16384, " px");
    integer("Snap to work-area edges", "Use 0 to disable snapping.", "window_management", "snap_distance", 0, 64, " px");
    windowRules();
}

void SettingsWindow::workspaces() {
    integer("Workspaces per output", "Each connected output has its own numbered workspaces.", "workspaces", "count", 1, 32);
    toggle("Show empty workspaces", {}, "panel", "show_empty_workspaces");
    integer("Default workspace", "Initial workspace on connected outputs for the next session.",
            "workspaces", "default_workspace", 1, 32);
    auto* names = new QPushButton("Edit workspace names", content_);
    row("Workspace names", "Names appear in panel tooltips and in the Names indicator style.", names);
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
    toggle("Wrap sequential switching", "Wrap when using the next or previous workspace shortcut.", "workspaces", "wrap");
    row("Workspace shortcuts", "Edit direct, next, previous and window movement shortcuts under Keyboard shortcuts.");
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
        {"Applications", {"launcher", "switcher", "terminal", "open_settings"}},
        {"Window management", {"close_window", "toggle_floating", "toggle_fullscreen",
            "focus_left", "focus_right", "focus_up", "focus_down", "move_left", "move_right", "move_up", "move_down",
            "resize_left", "resize_right", "resize_up", "resize_down"}},
        {"Screenshots", {"screenshot"}},
        {"Session", {"reload_config", "lock_screen", "quit"}}
    };
    auto* search = new QLineEdit(content_);
    search->setPlaceholderText("Search shortcuts");
    page_->addWidget(search);
    const auto editor = [this, search](const QString& key) {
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
        auto* entry = row(shortcutName(key), {}, line);
        connect(search, &QLineEdit::textChanged, entry, [entry, key, edit](const QString& query) {
            entry->setVisible((shortcutName(key) + ' ' + edit->keySequence().toString()).contains(query, Qt::CaseInsensitive));
        });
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
    editor("workspace_previous");
    editor("workspace_next");
    for (int i = 1; i <= 9; ++i) editor("workspace_" + QString::number(i));
    row("Move windows between workspaces", {});
    for (int i = 1; i <= 9; ++i) editor("move_to_workspace_" + QString::number(i));
    row("Screen lock", "Screen locking requires a separately configured lock program.");
}

void SettingsWindow::panel() {
    toggle("Panel visibility", {}, "panel", "visible");
    toggle("Panel on every display", "Show the panel on each connected display.", "panel", "all_outputs");
    auto* display = new QComboBox(content_);
    row("Panel display", "The display that shows the panel when it is not on every display.", display);
    livePage_ = [this, display, last = QStringList{}]() mutable {
        const auto chosen = value("panel", "output").toString();
        QStringList names;
        for (const auto& item : state_.value("outputs").toArray()) {
            const auto name = item.toObject().value("name").toString();
            if (!name.isEmpty()) names.append(name);
        }
        const bool single = value("panel", "all_outputs").isBool() && !value("panel", "all_outputs").toBool();
        const QStringList key = names + QStringList{chosen, single ? "1" : "0"};
        if (key == last && display->count() > 0) return;
        last = key;
        const QSignalBlocker blocker(display);
        display->clear();
        display->addItem("Default display", QString());
        for (const auto& name : names) display->addItem(name, name);
        if (!chosen.isEmpty() && display->findData(chosen) < 0)
            display->addItem(chosen + " (not connected)", chosen);
        display->setCurrentIndex(std::max(0, display->findData(chosen)));
        display->setEnabled(single && value("panel", "output").isString());
    };
    connect(display, &QComboBox::activated, this, [this, display] {
        change("panel", "output", display->currentData().toString());
    });
    select("Panel edge", {}, "panel", "position",
        {{"Top", "top"}, {"Bottom", "bottom"}, {"Left", "left"}, {"Right", "right"}});
    color("Panel background", "panel_background");
    fontSizePicker("Panel font size", "panel_font_size");
    integer("Panel height", {}, "panel", "height", 16, 80, " px");
    integer("Panel background opacity", {}, "panel", "opacity", 25, 100, "%");
    select("Clock format", {}, "panel", "clock_format",
        {{"24-hour", "HH:mm"}, {"12-hour", "h:mm AP"}, {"24-hour with seconds", "HH:mm:ss"}});
    toggle("Show date", {}, "panel", "show_date");
    select("Date format", {}, "panel", "date_format",
        {{"Weekday and month", "ddd d MMM"}, {"ISO date", "yyyy-MM-dd"}, {"Short date", "dd/MM"}});
    select("Workspace appearance", {}, "panel", "workspace_style", {{"Numbers", "filled"}, {"Underlined numbers", "underline"}, {"Dots", "dots"},
         {"Rectangles", "rectangles"}, {"Names", "names"}});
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
    toggle("Dock on every display", "Each display shows its own running applications.", "dock", "all_outputs");
    select("Dock side", {}, "dock", "position", {{"Left", "left"}, {"Right", "right"}});
    integer("Dock icon size", {}, "dock", "icon_size", 16, 40, " px");
    integer("Icon spacing", {}, "dock", "spacing", 4, 24, " px");
    color("Dock background", "dock_background");
    integer("Dock background opacity", {}, "dock", "opacity", 25, 100, "%");
    integer("Dock corner radius", {}, "dock", "radius", 0, 12, " px");
    select("Running indicator", {}, "dock", "indicator", {{"Dots", "dots"}, {"Line", "line"}, {"None", "none"}});
    toggle("Automatically hide dock", {}, "dock", "auto_hide");
    toggle("Reserve work area", "Keep tiled windows clear of the dock while applications are running.",
           "dock", "reserve");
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
    auto* command = new QPushButton("Add command", content_);
    auto* delay = new QPushButton("Set delay for selected entry", content_);
    row("Custom startup command", "The command runs at the next login.", command);
    row("Startup delay", "Wait up to five minutes after the session starts.", delay);
    connect(command, &QPushButton::clicked, this, [this, append] {
        bool ok;
        const auto input = QInputDialog::getText(this, "Add startup command", "Command", QLineEdit::Normal, {}, &ok);
        if (ok) append(input.trimmed());
    });
    connect(delay, &QPushButton::clicked, this, [this, list] {
        if (!list->currentItem()) return;
        const auto command = list->currentItem()->text();
        auto delays = value("startup", "delays").toObject();
        bool ok;
        const int seconds = QInputDialog::getInt(this, "Startup delay", "Seconds",
            delays.value(command).toInt(), 0, 300, 1, &ok);
        if (!ok) return;
        if (seconds > 0) delays.insert(command, seconds);
        else delays.remove(command);
        change("startup", "delays", delays);
    });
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
            auto delays = value("startup", "delays").toObject();
            delays.remove(removed.toString());
            send({{"command", "set_settings"}, {"changes", QJsonObject{
                {"startup", QJsonObject{{"applications", entries}, {"disabled", disabled}, {"delays", delays}}}}}});
        }
    });
}

} // namespace silenwm
