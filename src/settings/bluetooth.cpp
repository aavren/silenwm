#include "service_pages.hpp"

#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLabel>
#include <QPushButton>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>

using BluezInterfaces = QMap<QString, QVariantMap>;
using BluezObjects = QMap<QDBusObjectPath, BluezInterfaces>;
Q_DECLARE_METATYPE(BluezInterfaces)
Q_DECLARE_METATYPE(BluezObjects)

namespace silenwm {
namespace {

class BluetoothPage : public QWidget {
public:
    explicit BluetoothPage(QWidget* parent) : QWidget(parent) {
        qDBusRegisterMetaType<BluezInterfaces>();
        qDBusRegisterMetaType<BluezObjects>();
        auto* layout = new QVBoxLayout(this);
        status_ = new QLabel(this);
        status_->setWordWrap(true);
        status_->setTextFormat(Qt::PlainText);
        layout->addWidget(status_);
        adapters_ = new QComboBox(this);
        devices_ = new QComboBox(this);
        layout->addWidget(adapters_);
        layout->addWidget(devices_);
        const auto add = [this, layout](const QString& name, const auto& action) {
            auto* control = new QPushButton(name, this);
            layout->addWidget(control, 0, Qt::AlignLeft);
            connect(control, &QPushButton::clicked, this, action);
            return control;
        };
        add("Refresh", [this] { refresh(); });
        power_ = add("Toggle Bluetooth", [this] {
            auto message = QDBusMessage::createMethodCall("org.bluez", adapter(), "org.freedesktop.DBus.Properties", "Set");
            message << QString("org.bluez.Adapter1") << QString("Powered") << QVariant::fromValue(QDBusVariant(!powered()));
            call(message);
        });
        discover_ = add("Discover nearby devices", [this] {
            const auto current = adapter();
            if (searching_.isEmpty()) {
                searching_ = current;
                call(method(searching_, "org.bluez.Adapter1", "StartDiscovery"));
                scan_.start();
                QTimer::singleShot(15000, this, [this, current] { if (searching_ == current) stopDiscovery(); });
            } else stopDiscovery();
            updateButtons();
        });
        for (const auto& [label, command] : {std::pair{"Pair", "Pair"}, {"Connect", "Connect"}, {"Disconnect", "Disconnect"}}) {
            actions_.append(add(label, [this, command] { call(method(device(), "org.bluez.Device1", command)); }));
        }
        actions_.append(add("Remove device", [this] {
            auto message = method(adapter(), "org.bluez.Adapter1", "RemoveDevice");
            message << QVariant::fromValue(QDBusObjectPath(device()));
            call(message);
        }));
        connect(adapters_, &QComboBox::activated, this, [this] { updateDevices(); });
        connect(devices_, &QComboBox::activated, this, [this] { updateButtons(); });
        scan_.setInterval(1200);
        connect(&scan_, &QTimer::timeout, this, [this] { refresh(); });
        updateButtons();
        refresh();
    }
    ~BluetoothPage() override {
        if (!searching_.isEmpty())
            QDBusConnection::systemBus().asyncCall(method(searching_, "org.bluez.Adapter1", "StopDiscovery"));
    }

private:
    static QDBusMessage method(const QString& path, const char* iface, const char* name) {
        auto message = QDBusMessage::createMethodCall("org.bluez", path, iface, name);
        message.setInteractiveAuthorizationAllowed(true);
        return message;
    }
    void call(QDBusMessage message) {
        if (nested_ || message.path().isEmpty()) return;
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 30000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](auto* result) {
            const QDBusPendingReply<> reply = *result;
            result->deleteLater();
            if (reply.isError()) status_->setText("BlueZ rejected the request. " + reply.error().message());
            else refresh();
        });
    }
    void stopDiscovery() {
        scan_.stop();
        if (searching_.isEmpty()) return;
        call(method(std::exchange(searching_, {}), "org.bluez.Adapter1", "StopDiscovery"));
        updateButtons();
    }
    QString adapter() const { return adapters_->currentData().toString(); }
    QString device() const { return devices_->currentData().toString(); }
    bool powered() const {
        return objects_.value(QDBusObjectPath(adapter())).value("org.bluez.Adapter1").value("Powered").toBool();
    }
    void refresh() {
        if (reading_) return;
        reading_ = true;
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(
            method("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects"), 3000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](auto* result) {
            reading_ = false;
            const QDBusPendingReply<BluezObjects> reply = *result;
            result->deleteLater();
            const auto previous = adapter();
            adapters_->clear();
            objects_ = reply.isError() ? BluezObjects{} : reply.value();
            for (auto it = objects_.cbegin(); it != objects_.cend(); ++it) {
                if (!it->contains("org.bluez.Adapter1")) continue;
                const auto properties = it->value("org.bluez.Adapter1");
                adapters_->addItem(properties.value("Alias", it.key().path()).toString() +
                    (properties.value("Powered").toBool() ? " · On" : " · Off"), it.key().path());
            }
            if (adapters_->findData(previous) >= 0) adapters_->setCurrentIndex(adapters_->findData(previous));
            status_->setText(reply.isError() ? "BlueZ is unavailable." : adapters_->count() == 0
                ? "No Bluetooth adapter detected." : nested_ ? "Bluetooth is read-only in nested sessions." : "BlueZ is connected.");
            updateDevices();
        });
    }
    void updateDevices() {
        const auto previous = device();
        devices_->clear();
        for (auto it = objects_.cbegin(); it != objects_.cend(); ++it) {
            if (!it->contains("org.bluez.Device1") || !it.key().path().startsWith(adapter() + "/dev_")) continue;
            const auto properties = it->value("org.bluez.Device1");
            devices_->addItem(properties.value("Alias", it.key().path()).toString() +
                (properties.value("Connected").toBool() ? " · Connected" :
                 properties.value("Paired").toBool() ? " · Paired" : ""), it.key().path());
        }
        if (devices_->findData(previous) >= 0) devices_->setCurrentIndex(devices_->findData(previous));
        updateButtons();
    }
    void updateButtons() {
        power_->setEnabled(!nested_ && !adapter().isEmpty());
        discover_->setEnabled(!nested_ && (powered() || !searching_.isEmpty()));
        discover_->setText(searching_.isEmpty() ? "Discover nearby devices" : "Stop discovery");
        for (auto* control : actions_) control->setEnabled(!nested_ && powered() && !device().isEmpty());
    }

    bool nested_ = qEnvironmentVariable("SILENWM_NESTED") != "0";
    bool reading_ = false;
    BluezObjects objects_;
    QLabel* status_ = nullptr;
    QComboBox* adapters_ = nullptr;
    QComboBox* devices_ = nullptr;
    QPushButton* power_ = nullptr;
    QPushButton* discover_ = nullptr;
    QList<QPushButton*> actions_;
    QString searching_;
    QTimer scan_;
};

} // namespace

QWidget* bluetoothSettings(QWidget* parent) { return new BluetoothPage(parent); }

} // namespace silenwm
