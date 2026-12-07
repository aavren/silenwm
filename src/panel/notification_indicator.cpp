#include "silenwm/panel/notification_indicator.hpp"
#include <QMenu>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidgetAction>

namespace silenwm {

NotificationIndicator::NotificationIndicator(QWidget* parent)
    : QPushButton(parent) {
    setObjectName("notificationIndicator");
    setFixedSize(32, 32);
    setCursor(Qt::PointingHandCursor);
    setCheckable(true);

    setup_menu();

    connect(this, &QPushButton::clicked, [this](bool checked) {
        if (checked) {
            menu_->popup(mapToGlobal(rect().bottomLeft()));
        } else {
            menu_->hide();
        }
    });
}

void NotificationIndicator::setup_menu() {
    menu_ = new QMenu(this);
    menu_->setAttribute(Qt::WA_TranslucentBackground);
    menu_->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);

    auto* widget = new QWidget();
    auto* layout = new QVBoxLayout(widget);
    layout->setContentsMargins(8, 8, 8, 8);

    auto* label = new QLabel("Notifications");
    label->setAlignment(Qt::AlignCenter);
    label->setProperty("heading", true);
    layout->addWidget(label);

    auto* empty_label = new QLabel("No notifications");
    empty_label->setAlignment(Qt::AlignCenter);
    empty_label->setObjectName("secondary");
    layout->addWidget(empty_label);

    auto* clear_btn = new QPushButton("Clear All");
    connect(clear_btn, &QPushButton::clicked, [this]() {
        notification_count_ = 0;
        update_display();
        menu_->hide();
        setChecked(false);
    });
    layout->addWidget(clear_btn);

    auto* action = new QWidgetAction(this);
    action->setDefaultWidget(widget);
    menu_->addAction(action);

    connect(menu_, &QMenu::aboutToHide, [this]() {
        setChecked(false);
    });
}

void NotificationIndicator::update_display() {
    if (notification_count_ > 0) {
        setText(QString("󰎟 %1").arg(notification_count_));
        setProperty("has_notifications", true);
    } else {
        setText("󰎟");
        setProperty("has_notifications", false);
    }
    style()->unpolish(this);
    style()->polish(this);
}

}  // namespace silenwm