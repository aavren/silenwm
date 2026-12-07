#pragma once

#include <QMainWindow>
#include <QStackedWidget>
#include <QListWidget>
#include <QHash>
#include <memory>

namespace silenwm {

class SettingsPage;
class ConfigManager;

class SettingsWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit SettingsWindow(QWidget* parent = nullptr);
    ~SettingsWindow() override;

private:
    void setup_ui();
    void setup_pages();
    void apply_theme();
    void load_config();
    void save_config();

    QListWidget* sidebar_ = nullptr;
    QStackedWidget* content_stack_ = nullptr;
    QHash<QString, SettingsPage*> pages_;
    std::unique_ptr<ConfigManager> config_manager_;
};

}  // namespace silenwm