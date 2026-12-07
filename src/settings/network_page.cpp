#include "silenwm/settings/network_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QHBoxLayout>
#include <QListWidget>
#include <QLabel>

namespace silenwm {

NetworkPage::NetworkPage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Network manager backend
    backend_ = new QComboBox();
    backend_->addItem("NetworkManager", "networkmanager");
    backend_->addItem("systemd-networkd", "systemd");
    backend_->addItem("ConnMan", "connman");
    backend_->addItem("None", "none");
    layout->addRow("Network Backend:", backend_);

    // Auto connect
    auto_connect_ = new QCheckBox();
    layout->addRow("Auto Connect:", auto_connect_);

    // VPN support
    vpn_support_ = new QCheckBox();
    layout->addRow("VPN Support:", vpn_support_);

    // Known networks
    known_networks_ = new QListWidget();
    known_networks_->setMaximumHeight(150);
    layout->addRow("Known Networks:", known_networks_);

    auto* net_buttons = new QHBoxLayout();
    forget_btn_ = new QPushButton("Forget");
    net_buttons->addWidget(forget_btn_);
    layout->addRow("", net_buttons);

    connect(forget_btn_, &QPushButton::clicked, [this]() {
        auto* item = known_networks_->currentItem();
        if (item) {
            delete item;
        }
    });

    setLayout(layout);
}

void NetworkPage::load_config(const Config& config) {
    const auto& net = config.network;
    backend_->setCurrentIndex(backend_->findData(QString::fromStdString(net.backend)));
    auto_connect_->setChecked(net.auto_connect);
    vpn_support_->setChecked(net.vpn_support);

    known_networks_->clear();
    for (const auto& name : net.known_networks) {
        known_networks_->addItem(QString::fromStdString(name));
    }
}

void NetworkPage::save_config(Config& config) {
    auto& net = config.network;
    net.backend = backend_->currentData().toString().toStdString();
    net.auto_connect = auto_connect_->isChecked();
    net.vpn_support = vpn_support_->isChecked();

    net.known_networks.clear();
    for (int i = 0; i < known_networks_->count(); ++i) {
        net.known_networks.push_back(known_networks_->item(i)->text().toStdString());
    }
}

QString NetworkPage::page_name() const {
    return "Network";
}

QIcon NetworkPage::page_icon() const {
    return QIcon::fromTheme("network-wired");
}

}  // namespace silenwm