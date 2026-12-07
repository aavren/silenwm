#include "silenwm/panel/battery_indicator.hpp"
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QFileInfo>

namespace silenwm {

BatteryIndicator::BatteryIndicator(QWidget* parent)
    : QLabel(parent) {
    setObjectName("batteryIndicator");
    setAlignment(Qt::AlignCenter);
    setFixedWidth(50);

    // Check for battery
    QDir power_supply("/sys/class/power_supply");
    if (power_supply.exists()) {
        for (const auto& entry : power_supply.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QFileInfo info(power_supply.filePath(entry));
            QFile type_file(info.filePath() + "/type");
            if (type_file.open(QIODevice::ReadOnly)) {
                QString type = type_file.readAll().trimmed();
                if (type == "Battery") {
                    has_battery_ = true;
                    break;
                }
            }
        }
    }

    if (!has_battery_) {
        hide();
        return;
    }

    update_timer_ = new QTimer(this);
    update_timer_->setInterval(30000);  // 30 seconds
    connect(update_timer_, &QTimer::timeout, this, &BatteryIndicator::update_battery);
    update_timer_->start();

    update_battery();
}

void BatteryIndicator::update_battery() {
    if (!has_battery_) return;

    QDir power_supply("/sys/class/power_supply");
    int capacity = -1;
    QString status = "Unknown";

    for (const auto& entry : power_supply.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFileInfo info(power_supply.filePath(entry));
        QFile type_file(info.filePath() + "/type");
        if (type_file.open(QIODevice::ReadOnly)) {
            QString type = type_file.readAll().trimmed();
            if (type == "Battery") {
                QFile cap_file(info.filePath() + "/capacity");
                if (cap_file.open(QIODevice::ReadOnly)) {
                    capacity = cap_file.readAll().trimmed().toInt();
                }

                QFile status_file(info.filePath() + "/status");
                if (status_file.open(QIODevice::ReadOnly)) {
                    status = status_file.readAll().trimmed();
                }
                break;
            }
        }
    }

    if (capacity < 0) {
        hide();
        return;
    }

    show();

    QString icon;
    bool charging = (status == "Charging" || status == "Full");

    if (capacity >= 90) icon = charging ? "󰂅" : "󰁹";
    else if (capacity >= 80) icon = charging ? "󰂋" : "󰂂";
    else if (capacity >= 70) icon = charging ? "󰂊" : "󰂁";
    else if (capacity >= 60) icon = charging ? "󰂉" : "󰂀";
    else if (capacity >= 50) icon = charging ? "󰢝" : "󰁿";
    else if (capacity >= 40) icon = charging ? "󰂈" : "󰁾";
    else if (capacity >= 30) icon = charging ? "󰂇" : "󰁽";
    else if (capacity >= 20) icon = charging ? "󰂆" : "󰁼";
    else if (capacity >= 10) icon = charging ? "󰢜" : "󰁻";
    else icon = charging ? "󰢟" : "󰁺";

    setText(QString("%1 %2%").arg(icon).arg(capacity));
    setToolTip(QString("Battery: %1% (%2)").arg(capacity).arg(status));
    setProperty("charging", charging);
    setProperty("low", capacity < 20);

    style()->unpolish(this);
    style()->polish(this);
}

}  // namespace silenwm