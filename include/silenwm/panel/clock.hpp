#pragma once

#include <QLabel>
#include <QTimer>

namespace silenwm {

class Clock : public QLabel {
    Q_OBJECT

public:
    explicit Clock(QWidget* parent = nullptr);

private:
    void update_time();
    QTimer* timer_ = nullptr;
};

}  // namespace silenwm