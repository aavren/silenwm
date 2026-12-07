#pragma once

#include <QLabel>
#include <QNetworkInterface>

namespace silenwm {

class NetworkIndicator : public QLabel {
    Q_OBJECT

public:
    explicit NetworkIndicator(QWidget* parent = nullptr);

private:
    void update_network_status();
    QTimer* update_timer_ = nullptr;
};

}  // namespace silenwm