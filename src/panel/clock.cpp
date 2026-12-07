#include "silenwm/panel/clock.hpp"
#include <QTimer>
#include <QDateTime>

namespace silenwm {

Clock::Clock(QWidget* parent)
    : QLabel(parent) {
    setObjectName("clock");
    setAlignment(Qt::AlignCenter);
    setFixedWidth(100);

    timer_ = new QTimer(this);
    timer_->setInterval(1000);
    connect(timer_, &QTimer::timeout, this, &Clock::update_time);
    timer_->start();

    update_time();
}

void Clock::update_time() {
    QDateTime now = QDateTime::currentDateTime();
    setText(now.toString("HH:mm\ndd.MM"));
    setToolTip(now.toString("dddd, MMMM d, yyyy HH:mm:ss"));
}

}  // namespace silenwm