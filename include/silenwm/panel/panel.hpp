#pragma once

#include <QMainWindow>
#include <QTimer>
#include <memory>

namespace silenwm {

class LauncherButton;
class WorkspaceIndicator;
class TaskManager;
class SystemTray;
class NetworkIndicator;
class AudioIndicator;
class BatteryIndicator;
class Clock;
class NotificationIndicator;
class PowerMenu;
class IpcClient;

class Panel : public QMainWindow {
    Q_OBJECT

public:
    explicit Panel(QWidget* parent = nullptr);
    ~Panel() override;

    void set_position(Qt::Edge edge);
    void set_height(int height);
    void set_visible(bool visible);
    void set_auto_hide(bool auto_hide);

    void apply_config(const QJsonObject& config);

public slots:
    void on_ipc_connected();
    void on_ipc_disconnected();
    void on_ipc_event(const QString& event, const QJsonObject& payload);

private:
    void setup_ui();
    void setup_ipc();
    void apply_theme();
    void reserve_space();

    std::unique_ptr<LauncherButton> launcher_button_;
    std::unique_ptr<WorkspaceIndicator> workspace_indicator_;
    std::unique_ptr<TaskManager> task_manager_;
    std::unique_ptr<SystemTray> system_tray_;
    std::unique_ptr<NetworkIndicator> network_indicator_;
    std::unique_ptr<AudioIndicator> audio_indicator_;
    std::unique_ptr<BatteryIndicator> battery_indicator_;
    std::unique_ptr<Clock> clock_;
    std::unique_ptr<NotificationIndicator> notification_indicator_;
    std::unique_ptr<PowerMenu> power_menu_;

    std::unique_ptr<IpcClient> ipc_client_;
    QTimer* ipc_reconnect_timer_ = nullptr;

    Qt::Edge position_ = Qt::TopEdge;
    int height_ = 32;
    bool visible_ = true;
    bool auto_hide_ = false;
};

}  // namespace silenwm