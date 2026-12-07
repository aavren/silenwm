#include "silenwm/settings/settings_window.hpp"
#include "silenwm/settings/appearance_page.hpp"
#include "silenwm/settings/displays_page.hpp"
#include "silenwm/settings/keyboard_page.hpp"
#include "silenwm/settings/mouse_page.hpp"
#include "silenwm/settings/workspaces_page.hpp"
#include "silenwm/settings/window_management_page.hpp"
#include "silenwm/settings/panel_page.hpp"
#include "silenwm/settings/sound_page.hpp"
#include "silenwm/settings/network_page.hpp"
#include "silenwm/settings/system_page.hpp"
#include "silenwm/settings/config_manager.hpp"
#include "silenwm/common/logging.hpp"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QListWidget>
#include <QStackedWidget>
#include <QLabel>
#include <QSplitter>

namespace silenwm {

struct PageInfo {
    QString id;
    QString name;
    QString icon;
    SettingsPage* page = nullptr;
};

SettingsWindow::SettingsWindow(QWidget* parent)
    : QMainWindow(parent) {
    setWindowTitle("Silen Settings");
    setMinimumSize(900, 600);
    resize(1000, 700);

    setup_ui();
    setup_pages();
    apply_theme();
    load_config();
}

SettingsWindow::~SettingsWindow() = default;

void SettingsWindow::setup_ui() {
    auto* central = new QWidget(this);
    setCentralWidget(central);

    auto* main_layout = new QHBoxLayout(central);
    main_layout->setContentsMargins(0, 0, 0, 0);
    main_layout->setSpacing(0);

    // Sidebar
    sidebar_ = new QListWidget();
    sidebar_->setObjectName("settingsSidebar");
    sidebar_->setFixedWidth(240);
    sidebar_->setFrameShape(QFrame::NoFrame);
    sidebar_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebar_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    connect(sidebar_, &QListWidget::currentRowChanged, [this](int row) {
        if (row >= 0 && row < content_stack_->count()) {
            content_stack_->setCurrentIndex(row);
        }
    });

    // Content area
    content_stack_ = new QStackedWidget();
    content_stack_->setObjectName("settingsContent");

    // Splitter
    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->addWidget(sidebar_);
    splitter->addWidget(content_stack_);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(false);

    main_layout->addWidget(splitter);
}

void SettingsWindow::setup_pages() {
    std::vector<PageInfo> page_infos = {
        {"appearance", "Appearance", "󰏘", new AppearancePage(this)},
        {"displays", "Displays", "󰍹", new DisplaysPage(this)},
        {"keyboard", "Keyboard", "󰌌", new KeyboardPage(this)},
        {"mouse", "Mouse & Touchpad", "󰍽", new MousePage(this)},
        {"workspaces", "Workspaces", "󰕮", new WorkspacesPage(this)},
        {"window_management", "Window Management", "󰖲", new WindowManagementPage(this)},
        {"panel", "Panel", "󰋝", new PanelPage(this)},
        {"sound", "Sound", "󰕾", new SoundPage(this)},
        {"network", "Network", "󰈀", new NetworkPage(this)},
        {"system", "System", "󰒓", new SystemPage(this)},
    };

    for (const auto& info : page_infos) {
        auto* item = new QListWidgetItem(info.icon + "  " + info.name);
        item->setData(Qt::UserRole, info.id);
        sidebar_->addItem(item);

        content_stack_->addWidget(info.page);
        pages_[info.id] = info.page;
    }

    sidebar_->setCurrentRow(0);
}

void SettingsWindow::apply_theme() {
    QString style = R"(
        QMainWindow {
            background-color: #0A0B10;
        }
        #settingsSidebar {
            background-color: #171923;
            border-right: 1px solid #2A2D3A;
            outline: none;
        }
        #settingsSidebar::item {
            padding: 12px 16px;
            color: #C5CEDB;
            border: none;
            border-radius: 0;
        }
        #settingsSidebar::item:selected {
            background-color: #8B83B8;
            color: #0A0B10;
        }
        #settingsSidebar::item:hover:!selected {
            background-color: #2A2D3A;
        }
        #settingsContent {
            background-color: #0A0B10;
        }
        QWidget {
            color: #C5CEDB;
            font-family: "Inter", "JetBrains Mono", "Noto Sans", sans-serif;
            font-size: 13px;
        }
        QLabel {
            color: #C5CEDB;
        }
        QLabel#heading {
            font-size: 24px;
            font-weight: 600;
            color: #C5CEDB;
            margin-bottom: 8px;
        }
        QLabel#subheading {
            font-size: 16px;
            font-weight: 500;
            color: #C5CEDB;
            margin-top: 16px;
            margin-bottom: 8px;
        }
        QLabel#description {
            color: #626B80;
            margin-bottom: 16px;
        }
        QPushButton {
            background-color: #171923;
            border: 1px solid #2A2D3A;
            border-radius: 6px;
            padding: 8px 16px;
            color: #C5CEDB;
        }
        QPushButton:hover {
            background-color: #2A2D3A;
            border-color: #8B83B8;
        }
        QPushButton:pressed {
            background-color: #8B83B8;
            border-color: #8B83B8;
            color: #0A0B10;
        }
        QPushButton:disabled {
            background-color: #171923;
            border-color: #2A2D3A;
            color: #626B80;
        }
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox {
            background-color: #171923;
            border: 1px solid #2A2D3A;
            border-radius: 6px;
            padding: 8px 12px;
            color: #C5CEDB;
            selection-background-color: #8B83B8;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border-color: #8B83B8;
        }
        QComboBox::drop-down {
            border: none;
            width: 20px;
        }
        QComboBox QAbstractItemView {
            background-color: #171923;
            border: 1px solid #2A2D3A;
            selection-background-color: #8B83B8;
            color: #C5CEDB;
        }
        QCheckBox {
            spacing: 8px;
        }
        QCheckBox::indicator {
            width: 18px;
            height: 18px;
            border: 1px solid #2A2D3A;
            border-radius: 4px;
            background-color: #171923;
        }
        QCheckBox::indicator:checked {
            background-color: #8B83B8;
            border-color: #8B83B8;
            image: url(:/icons/check.svg);
        }
        QSlider::groove:horizontal {
            height: 4px;
            background: #2A2D3A;
            border-radius: 2px;
        }
        QSlider::handle:horizontal {
            width: 16px;
            height: 16px;
            margin: -6px 0;
            background: #8B83B8;
            border-radius: 8px;
        }
        QSlider::handle:horizontal:hover {
            background: #A098CC;
        }
        QScrollArea {
            border: none;
            background-color: transparent;
        }
        QScrollBar:vertical {
            width: 8px;
            background: transparent;
        }
        QScrollBar::handle:vertical {
            background: #2A2D3A;
            border-radius: 4px;
            min-height: 30px;
        }
        QScrollBar::handle:vertical:hover {
            background: #8B83B8;
        }
        QGroupBox {
            border: 1px solid #2A2D3A;
            border-radius: 8px;
            margin-top: 16px;
            padding-top: 16px;
            color: #C5CEDB;
            font-weight: 500;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 16px;
            padding: 0 8px;
            color: #8B83B8;
        }
        QSplitter::handle {
            background: #2A2D3A;
        }
        QSplitter::handle:hover {
            background: #8B83B8;
        }
    )";

    setStyleSheet(style);
}

void SettingsWindow::load_config() {
    config_manager_ = std::make_unique<ConfigManager>();
    if (!config_manager_->load()) {
        LOG_WARN("Failed to load config for settings");
    }

    // Load config into pages
    for (auto* page : pages_) {
        page->load_config(config_manager_->get());
    }
}

void SettingsWindow::save_config() {
    if (!config_manager_) return;

    // Save config from pages
    auto& config = config_manager_->get_mutable();
    for (auto* page : pages_) {
        page->save_config(config);
    }

    if (!config_manager_->save()) {
        LOG_ERROR("Failed to save config");
    }
}

}  // namespace silenwm