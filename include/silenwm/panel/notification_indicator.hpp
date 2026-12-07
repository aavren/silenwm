#pragma once

#include <QPushButton>
#include <QMenu>

namespace silenwm {

class NotificationIndicator : public QPushButton {
    Q_OBJECT

public:
    explicit NotificationIndicator(QWidget* parent = nullptr);

private:
    void setup_menu();
    QMenu* menu_ = nullptr;
    int notification_count_ = 0;
};

}  // namespace silenwm