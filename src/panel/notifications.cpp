#include "notifications.hpp"
#include "silenwm/version.hpp"

#include <QDBusConnection>
#include <QPainter>

namespace silenwm {
namespace {
constexpr auto service = "org.freedesktop.Notifications";
constexpr auto path = "/org/freedesktop/Notifications";
}

Notifications::Notifications(const Config& config)
    : theme_(config.appearance, config.animations.shell), config_(config.notifications) {
    expire_.setSingleShot(true);
    connect(&expire_, &QTimer::timeout, this, [this] { close(1); });
    if (qEnvironmentVariable("SILENWM_NESTED") == "1" &&
        qEnvironmentVariable("SILENWM_PRIVATE_BUS") != "1") return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.registerService(service)) return;
    registered_ = bus.registerObject(path, this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    if (!registered_) bus.unregisterService(service);
}

Notifications::~Notifications() {
    if (registered_) {
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject(path);
        bus.unregisterService(service);
    }
}

void Notifications::update(const Config& config) {
    const bool move = config_.position != config.notifications.position;
    theme_ = ShellTheme(config.appearance, config.animations.shell);
    config_ = config.notifications;
    if (!config_.visible || config_.do_not_disturb) {
        window_.reset();
        return;
    }
    if (move && window_) show();
    else if (window_) window_->redraw();
}

uint Notifications::Notify(const QString& app, uint replaces, const QString&, const QString& summary,
                           const QString& body, const QStringList&, const QVariantMap&, int timeout) {
    const bool replacing = active_ && replaces == active_;
    if (!replacing) close(4);
    if (!replacing) {
        if (nextId_ == 0) nextId_ = 1;
        active_ = nextId_++;
    }
    app_ = app.left(128).simplified();
    summary_ = summary.left(300).simplified();
    body_ = body.left(1500).simplified();
    history_.prepend(app_.isEmpty() ? summary_ : app_ + " · " + summary_);
    if (history_.size() > 100) history_.removeLast();
    if (config_.visible && !config_.do_not_disturb) show();
    const int delay = timeout < 0 ? config_.timeout : std::clamp(timeout, 0, 120000);
    expire_.stop();
    if (delay) expire_.start(delay);
    return active_;
}

void Notifications::show() {
    const auto position = QString::fromStdString(config_.position);
    window_ = std::make_unique<LayerWindow>(LayerWindow::Options{
        LayerWindow::Role::Notification, position.startsWith("bottom") ? Qt::BottomEdge : Qt::TopEdge,
        0, {}, {330, body_.isEmpty() ? 60 : 100}, 0, 8, 8, position.endsWith("left"), theme_.animate},
        LayerWindow::Callbacks{[this](QPainter& painter, QSize size) {
            const QRect bounds(QPoint(), size);
            theme_.frame(painter, bounds);
            painter.setFont(theme_.font(ShellTheme::Text::Caption));
            painter.setPen(theme_.muted);
            painter.drawText(bounds.adjusted(12, 8, -12, 0), Qt::AlignTop,
                painter.fontMetrics().elidedText(app_, Qt::ElideRight, size.width() - 24));
            painter.setFont(theme_.font(ShellTheme::Text::Controls));
            painter.setPen(theme_.text);
            painter.drawText(bounds.adjusted(12, 25, -12, 0), Qt::AlignTop,
                painter.fontMetrics().elidedText(summary_, Qt::ElideRight, size.width() - 24));
            painter.setFont(theme_.font(ShellTheme::Text::Body));
            painter.setPen(theme_.muted);
            painter.drawText(bounds.adjusted(12, 46, -12, -8), Qt::AlignTop | Qt::TextWordWrap, body_);
        }, {}, {}, {}, {}, {}, [] {}});
    if (!window_->start()) window_.reset();
}

void Notifications::close(uint reason) {
    if (!active_) return;
    expire_.stop();
    window_.reset();
    const auto id = std::exchange(active_, 0);
    emit NotificationClosed(id, reason);
}

void Notifications::CloseNotification(uint id) { if (id == active_) close(3); }
QStringList Notifications::GetCapabilities() const { return {"body"}; }
QStringList Notifications::GetSilenHistory() const { return history_; }
QString Notifications::GetServerInformation(QString& vendor, QString& version, QString& protocol) const {
    vendor = "SilenWM";
    version = QString::fromLatin1(build::version);
    protocol = "1.2";
    return "Silen Notifications";
}

} // namespace silenwm
