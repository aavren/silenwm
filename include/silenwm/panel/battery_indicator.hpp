#pragma once

#include <QLabel>
#include <QTimer>

namespace silenwm {

class BatteryIndicator : public QLabel {
    Q_OBJECT

public:
    explicit BatteryIndicator(QWidget* parent = nullptr);

private:
    void update_battery();
    QTimer* update_timer_ = nullptr;
    bool has_battery_ = false;
};

}  // namespace silenwm