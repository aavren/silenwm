#include "silenwm/panel/power_menu.hpp"
#include <QMenu>
#include <QAction>
#include <QProcess>

namespace silenwm {

PowerMenu::PowerMenu(QWidget* parent)
    : QPushButton(parent) {
    setObjectName("powerMenu");
    setFixedSize(32, 32);
    setCursor(Qt::PointingHandCursor);
    setCheckable(true);
    setText("⏻");

    setup_menu();

    connect(this, &QPushButton::clicked, [this](bool checked) {
        if (checked) {
            menu_->popup(mapToGlobal(rect().bottomLeft()));
        } else {
            menu_->hide();
        }
    });
}

void PowerMenu::setup_menu() {
    menu_ = new QMenu(this);
    menu_->setAttribute(Qt::WA_TranslucentBackground);
    menu_->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);

    auto add_action = [this](const QString& text, const QString& icon, std::function<void()> callback) {
        auto* action = new QAction(icon + " " + text, this);
        connect(action, &QAction::triggered, [this, callback]() {
            callback();
            menu_->hide();
            setChecked(false);
        });
        menu_->addAction(action);
    };

    add_action("Lock", "󰌾", [this]() { emit lock_requested(); });
    menu_->addSeparator();
    add_action("Suspend", "󰒲", [this]() { emit suspend_requested(); });
    add_action("Logout", "󰍃", [this]() { emit logout_requested(); });
    menu_->addSeparator();
    add_action("Reboot", "󰜉", [this]() { emit reboot_requested(); });
    add_action("Shutdown", "󰐥", [this]() { emit shutdown_requested(); });

    connect(menu_, &QMenu::aboutToHide, [this]() {
        setChecked(false);
    });
}

}  // namespace silenwm