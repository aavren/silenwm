#include "silenwm/panel/panel.hpp"
#include "silenwm/panel/launcher_button.hpp"
#include "silenwm/panel/workspace_indicator.hpp"
#include "silenwm/panel/task_manager.hpp"
#include "silenwm/panel/system_tray.hpp"
#include "silenwm/panel/network_indicator.hpp"
#include "silenwm/panel/audio_indicator.hpp"
#include "silenwm/panel/battery_indicator.hpp"
#include "silenwm/panel/clock.hpp"
#include "silenwm/panel/notification_indicator.hpp"
#include "silenwm/panel/power_menu.hpp"
#include "silenwm/panel/ipc_client.hpp"
#include "silenwm/common/logging.hpp"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWidget>
#include <QScreen>
#include <QGuiApplication>
#include <QJsonObject>
#include <QJsonDocument>

namespace silenwm {

Panel::Panel(QWidget* parent)
    : QMainWindow(parent) {
    setWindowFlags(Qt::Window
        | Qt::FramelessWindowHint
        | Qt::WindowStaysOnTopHint
        | Qt::WindowDoesNotAcceptFocus
        | Qt::NoDropShadowWindowHint
        | Qt::X11BypassWindowManagerHint);

    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);

    setup_ui();
    setup_ipc();
    apply_theme();
    reserve_space();
}

Panel::~Panel() = default;

void Panel::setup_ui() {
    auto* central = new QWidget(this);
    central->setObjectName("panelCentral");
    setCentralWidget(central);

    QBoxLayout* main_layout;
    if (position_ == Qt::TopEdge || position_ == Qt::BottomEdge) {
        main_layout = new QHBoxLayout(central);
    } else {
        main_layout = new QVBoxLayout(central);
    }
    main_layout->setContentsMargins(4, 0, 4, 0);
    main_layout->setSpacing(4);

    // Left section
    launcher_button_ = std::make_unique<LauncherButton>(this);
    main_layout->addWidget(launcher_button_.get());

    workspace_indicator_ = std::make_unique<WorkspaceIndicator>(this);
    main_layout->addWidget(workspace_indicator_.get());

    // Center section - tasks
    task_manager_ = std::make_unique<TaskManager>(this);
    main_layout->addWidget(task_manager_.get(), 1);  // Stretch

    // Right section
    system_tray_ = std::make_unique<SystemTray>(this);
    main_layout->addWidget(system_tray_.get());

    network_indicator_ = std::make_unique<NetworkIndicator>(this);
    main_layout->addWidget(network_indicator_.get());

    audio_indicator_ = std::make_unique<AudioIndicator>(this);
    main_layout->addWidget(audio_indicator_.get());

    battery_indicator_ = std::make_unique<BatteryIndicator>(this);
    main_layout->addWidget(battery_indicator_.get());

    clock_ = std::make_unique<Clock>(this);
    main_layout->addWidget(clock_.get());

    notification_indicator_ = std::make_unique<NotificationIndicator>(this);
    main_layout->addWidget(notification_indicator_.get());

    power_menu_ = std::make_unique<PowerMenu>(this);
    main_layout->addWidget(power_menu_.get());

    // Set fixed height/width based on position
    if (position_ == Qt::TopEdge || position_ == Qt::BottomEdge) {
        setFixedHeight(height_);
    } else {
        setFixedWidth(height_);
    }
}

void Panel::setup_ipc() {
    ipc_client_ = std::make_unique<IpcClient>();

    connect(ipc_client_.get(), &IpcClient::connected, this, &Panel::on_ipc_connected);
    connect(ipc_client_.get(), &IpcClient::disconnected, this, &Panel::on_ipc_disconnected);
    connect(ipc_client_.get(), &IpcClient::event_received, this, &Panel::on_ipc_event);

    ipc_reconnect_timer_ = new QTimer(this);
    ipc_reconnect_timer_->setInterval(5000);
    connect(ipc_reconnect_timer_, &QTimer::timeout, [this]() {
        if (!ipc_client_->connected()) {
            ipc_client_->connect();
        }
    });
    ipc_reconnect_timer_->start();

    // Initial connect
    ipc_client_->connect();
}

void Panel::apply_theme() {
    // Event Horizon color palette
    QString style = R"(
        #panelCentral {
            background-color: #0A0B10;
            border: none;
        }
        QWidget {
            color: #C5CEDB;
            font-family: "Inter", "JetBrains Mono", "Noto Sans", sans-serif;
            font-size: 13px;
        }
        QPushButton {
            background-color: transparent;
            border: none;
            border-radius: 4px;
            padding: 4px 8px;
        }
        QPushButton:hover {
            background-color: #171923;
        }
        QPushButton:pressed {
            background-color: #8B83B8;
            color: #0A0B10;
        }
        QPushButton:checked {
            background-color: #8B83B8;
            color: #0A0B10;
        }
        QLabel {
            color: #C5CEDB;
        }
        QLabel#secondary {
            color: #626B80;
        }
        QSystemTrayIcon {
            color: #C5CEDB;
        }
    )";

    setStyleSheet(style);
}

void Panel::reserve_space() {
    // Use layer-shell protocol to reserve space
    // This would be implemented via Wayland layer-shell
    // For now, just position the window
    auto screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    QRect geo = screen->geometry();

    switch (position_) {
        case Qt::TopEdge:
            move(geo.x(), geo.y());
            resize(geo.width(), height_);
            break;
        case Qt::BottomEdge:
            move(geo.x(), geo.y() + geo.height() - height_);
            resize(geo.width(), height_);
            break;
        case Qt::LeftEdge:
            move(geo.x(), geo.y());
            resize(height_, geo.height());
            break;
        case Qt::RightEdge:
            move(geo.x() + geo.width() - height_, geo.y());
            resize(height_, geo.height());
            break;
    }
}

void Panel::set_position(Qt::Edge edge) {
    position_ = edge;
    reserve_space();
    setup_ui();  // Recreate layout
}

void Panel::set_height(int height) {
    height_ = height;
    if (position_ == Qt::TopEdge || position_ == Qt::BottomEdge) {
        setFixedHeight(height_);
    } else {
        setFixedWidth(height_);
    }
    reserve_space();
}

void Panel::set_visible(bool visible) {
    visible_ = visible;
    setVisible(visible);
}

void Panel::set_auto_hide(bool auto_hide) {
    auto_hide_ = auto_hide;
    // Implement auto-hide logic
}

void Panel::apply_config(const QJsonObject& config) {
    if (config.contains("position")) {
        QString pos = config["position"].toString();
        if (pos == "top") set_position(Qt::TopEdge);
        else if (pos == "bottom") set_position(Qt::BottomEdge);
        else if (pos == "left") set_position(Qt::LeftEdge);
        else if (pos == "right") set_position(Qt::RightEdge);
    }
    if (config.contains("height")) {
        set_height(config["height"].toInt());
    }
    if (config.contains("visible")) {
        set_visible(config["visible"].toBool());
    }
    if (config.contains("auto_hide")) {
        set_auto_hide(config["auto_hide"].toBool());
    }
}

void Panel::on_ipc_connected() {
    LOG_INFO("Panel IPC connected");
    // Request initial state
    ipc_client_->request(IpcRequests::GetWindows, "");
    ipc_client_->request(IpcRequests::GetWorkspaces, "");
    ipc_client_->request(IpcRequests::GetOutputs, "");
}

void Panel::on_ipc_disconnected() {
    LOG_WARN("Panel IPC disconnected");
}

void Panel::on_ipc_event(const QString& event, const QJsonObject& payload) {
    if (event == IpcEvents::WindowOpened) {
        task_manager_->add_window(payload);
    } else if (event == IpcEvents::WindowClosed) {
        task_manager_->remove_window(payload["id"].toVariant().toULongLong());
    } else if (event == IpcEvents::WindowFocused) {
        task_manager_->focus_window(payload["id"].toVariant().toULongLong());
    } else if (event == IpcEvents::WindowTitleChanged) {
        task_manager_->update_window_title(payload["id"].toVariant().toULongLong(), payload["title"].toString());
    } else if (event == IpcEvents::WorkspaceFocused) {
        workspace_indicator_->set_active_workspace(payload["index"].toInt());
    } else if (event == IpcEvents::OutputChanged) {
        // Handle output changes
    }
}

}  // namespace silenwm