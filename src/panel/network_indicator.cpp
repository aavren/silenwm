#include "silenwm/panel/network_indicator.hpp"
#include <QTimer>
#include <QNetworkInterface>
#include <QNetworkConfigurationManager>

namespace silenwm {

NetworkIndicator::NetworkIndicator(QWidget* parent)
    : QLabel(parent) {
    setObjectName("networkIndicator");
    setAlignment(Qt::AlignCenter);
    setFixedWidth(40);

    update_timer_ = new QTimer(this);
    update_timer_->setInterval(5000);
    connect(update_timer_, &QTimer::timeout, this, &NetworkIndicator::update_network_status);
    update_timer_->start();

    update_network_status();
}

void NetworkIndicator::update_network_status() {
    bool connected = false;
    bool wifi = false;
    int strength = 0;

    // Check network interfaces
    for (const auto& interface : QNetworkInterface::allInterfaces()) {
        if (interface.flags() & QNetworkInterface::IsUp &&
            interface.flags() & QNetworkInterface::IsRunning &&
            !(interface.flags() & QNetworkInterface::IsLoopBack)) {
            connected = true;

            QString name = interface.humanReadableName().toLower();
            if (name.contains("wlan") || name.contains("wifi") || name.contains("wireless")) {
                wifi = true;
                // In real implementation, get signal strength from NetworkManager
                strength = 75;  // placeholder
            }
        }
    }

    if (!connected) {
        setText("󰖪");  // Disconnected
        setToolTip("Disconnected");
        setProperty("state", "disconnected");
    } else if (wifi) {
        QString icon;
        if (strength >= 75) icon = "󰤨";
        else if (strength >= 50) icon = "󰤥";
        else if (strength >= 25) icon = "󰤢";
        else icon = "󰤟";
        setText(icon);
        setToolTip(QString("WiFi: %1%").arg(strength));
        setProperty("state", "wifi");
    } else {
        setText("󰈀");  // Wired
        setToolTip("Connected (Ethernet)");
        setProperty("state", "ethernet");
    }

    style()->unpolish(this);
    style()->polish(this);
}

}  // namespace silenwm