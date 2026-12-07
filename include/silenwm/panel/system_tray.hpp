#pragma once

#include <QSystemTrayIcon>
#include <QWidget>

namespace silenwm {

class SystemTray : public QWidget {
    Q_OBJECT

public:
    explicit SystemTray(QWidget* parent = nullptr);

private:
    void setup_ui();
    QSystemTrayIcon* tray_icon_ = nullptr;
};

}  // namespace silenwm