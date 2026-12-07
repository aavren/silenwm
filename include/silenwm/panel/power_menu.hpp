#pragma once

#include <QPushButton>
#include <QMenu>

namespace silenwm {

class PowerMenu : public QPushButton {
    Q_OBJECT

public:
    explicit PowerMenu(QWidget* parent = nullptr);

signals:
    void logout_requested();
    void reboot_requested();
    void shutdown_requested();
    void suspend_requested();
    void lock_requested();

private:
    void setup_menu();
    QMenu* menu_ = nullptr;
};

}  // namespace silenwm