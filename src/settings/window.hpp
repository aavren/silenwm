#pragma once

#include "silenwm/shell/ipc_client.hpp"

#include <QJsonArray>
#include <QList>
#include <QWidget>
#include <functional>

class QLabel;
class QListWidget;
class QVBoxLayout;

namespace silenwm {

class WallpaperPicker;

class SettingsWindow : public QWidget {
public:
    SettingsWindow();

private:
    using Sync = std::function<void(const QJsonValue&)>;
    void showPage(int category);
    void receive(const QJsonObject& state);
    void status(const QString& message);
    void send(const QJsonObject& command);
    void change(const QString& section, const QString& key, const QJsonValue& value);
    QJsonValue value(const QString& section, const QString& key) const;
    void bind(const QString& section, const QString& key, Sync reader);
    void toggle(const QString& label, const QString& detail, const QString& section, const QString& key);
    void integer(const QString& label, const QString& detail, const QString& section, const QString& key,
                 int low, int high, const QString& suffix = {});
    void select(const QString& label, const QString& detail, const QString& section, const QString& key,
                const QList<QPair<QString, QString>>& choices);
    void color(const QString& label, const QString& key);
    QWidget* row(const QString& label, const QString& detail, QWidget* control = nullptr);
    void overview();
    void appearance();
    void wallpaper();
    void launcher();
    void defaultApps();
    void screenshots();
    void session();
    void notifications();
    void themes();
    void fontPicker(const QString& label, const QString& key, bool fixed = false);
    void fontSizePicker(const QString& label, const QString& key);
    void themePicker(const QString& label, const QString& key, bool cursor);
    void displays();
    void windowManagement();
    void windowRules();
    void workspaces();
    void keyboard();
    void panel();
    void inputDevices();
    void startup();
    void about();
    void updateTheme();

    IpcClient ipc_;
    QJsonObject state_, config_;
    QWidget* content_ = nullptr;
    QVBoxLayout* page_ = nullptr;
    QLabel* status_ = nullptr;
    QListWidget* navigation_ = nullptr;
    QWidget* pageContainer_ = nullptr;
    enum Category { Overview, Style, Wallpaper, Displays, Windows, Workspaces, PanelDock, Launcher, DefaultApps,
        Keyboard, Pointer, Screenshots, Audio, Network, Bluetooth, Notifications, Startup, Session, About };
    int category_ = Overview;
    QList<std::function<void()>> bindings_;
    std::function<void()> livePage_;
    QJsonObject themed_;
};

} // namespace silenwm
