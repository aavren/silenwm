#include "silenwm/panel/dock.hpp"
#include "silenwm/common/config.hpp"

#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

namespace silenwm {
namespace {
namespace Metrics = ShellMetrics::Dock;
const auto launcherKey = QStringLiteral("@launcher");

QString label(const ApplicationEntry* app, const QVector<ShellWindow>& windows) {
    return app ? app->name : windows.isEmpty() ? QString() : windows.first().title;
}

QStringList configuredPins(const Config& config) {
    QStringList result;
    for (const auto& id : config.dock.pinned_apps) result.append(QString::fromStdString(id));
    return result;
}

} // namespace

Dock::Dock(const Config& config, QString socket, QString output)
    : theme_(config.appearance, config.animations.shell),
      pins_(DockPins::statePath(config), configuredPins(config)), pinned_(pins_.items()),
      output_(std::move(output)),
      hoverFeedback_(theme_.animate, [this] { if (window_) window_->redraw(); }),
      ipc_(std::move(socket), [this](const QJsonObject& state) { update(state); }),
      menu_(theme_), panelHeight_(config.panel.visible && config.panel.position == PanelConfig::Position::Top
                                      ? config.panel.height : 0),
      iconSize_(config.dock.icon_size), right_(config.dock.position == "right"),
      autoHide_(config.dock.auto_hide), shown_(!autoHide_) {
    hide_.setSingleShot(true);
    hide_.setInterval(Metrics::hideDelay);
    QObject::connect(&hide_, &QTimer::timeout, &hide_, [this] {
        if (menu_.visible()) {
            hide_.start();
            return;
        }
        shown_ = false;
        resize();
    });
    tooltipTimer_.setSingleShot(true);
    tooltipTimer_.setInterval(ShellMetrics::tooltipDelay);
    QObject::connect(&tooltipTimer_, &QTimer::timeout, &tooltipTimer_, [this] {
        if (hover_ >= 0 && hover_ < groups_.size()) {
            const auto& group = groups_.at(hover_);
            showTooltip(group.key == launcherKey ? QStringLiteral("Application launcher") : label(group.app, group.windows), hover_);
        }
    });
}

bool Dock::start() {
    const auto stateDir = QFileInfo(pins_.path()).absolutePath();
    if (QDir().mkpath(stateDir) && pinWatcher_.addPath(stateDir)) {
        QObject::connect(&pinWatcher_, &QFileSystemWatcher::directoryChanged, &pinWatcher_,
                         [this](const QString&) { refreshPins(); });
    }
    rebuild();
    ipc_.start();
    return true;
}

void Dock::update(const QJsonObject& snapshot) {
    auto windows = runningWindows(snapshot);
    if (windows_ == windows && (window_ || groups_.isEmpty())) return;
    windows_ = std::move(windows);
    rebuild();
}

void Dock::refreshPins() {
    auto next = pins_.items();
    if (next == pinned_) return;
    pinned_ = std::move(next);
    rebuild();
}

void Dock::rebuild() {
    groups_.clear();
    groups_.append({launcherKey, nullptr, ShellTheme::logo(), {}, false});
    auto add = [this](QString key, const ApplicationEntry* entry, const ShellWindow* window) {
        auto group = std::ranges::find(groups_, key, &Group::key);
        if (group == groups_.end()) {
            auto icon = entry ? Applications::icon(entry->icon) :
                QIcon::fromTheme(window ? window->appId : QString());
            if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
            groups_.append({std::move(key), entry, std::move(icon), {}, window == nullptr});
            group = std::prev(groups_.end());
        }
        if (window) group->windows.append(*window);
    };
    for (const auto& pin : pinned_) {
        if (const auto* app = apps_.byId(pin)) add(app->id.toCaseFolded(), app, nullptr);
    }
    // Preserve group locations when focus changes while still tracking the focused window.
    auto ordered = windows_;
    std::ranges::sort(ordered, {}, &ShellWindow::id);
    const int pinCount = static_cast<int>(groups_.size());
    for (const auto& window : ordered) {
        const auto* app = apps_.forWindow(window.appId);
        auto key = app ? app->id : window.appId;
        if (key.isEmpty()) key = QString::number(window.id);
        add(key.toCaseFolded(), app, &window);
    }
    divider_ = pinCount > 1 && pinCount < groups_.size() ? pinCount : -1;
    hideTooltip();
    hover_ = -1;
    hoverFeedback_.setTarget({});
    if (!window_) {
        const auto generation = ++surfaceGeneration_;
        const auto initialSize = QSize(shown_ ? Metrics::width : Metrics::handle,
                                       Metrics::item + 2 * Metrics::padding);
        window_ = std::make_unique<LayerWindow>(
            LayerWindow::Options{LayerWindow::Role::Dock, right_ ? Qt::RightEdge : Qt::LeftEdge, 0, output_, initialSize,
                                  autoHide_ || groups_.size() == 1 ? 0 : Metrics::width},
            LayerWindow::Callbacks{
                [this](QPainter& p, QSize size) { paint(p, size); },
                [this](QPointF p) { click(p, false); },
                [this](double delta) {
                    if (delta == 0) return;
                    const int next = std::clamp(first_ + (delta > 0 ? 1 : -1), 0,
                        std::max(0, static_cast<int>(groups_.size()) - visible_));
                    if (next == first_) return;
                    first_ = next;
                    resize();
                    hover(window_->pointerPosition());
                    window_->redraw();
                }, {}, [this](QPointF p) { hover(p); }, [this](QPointF p) { click(p, true); },
                [this, generation] {
                    hideTooltip();
                    QTimer::singleShot(0, &hide_, [this, generation] {
                        if (surfaceGeneration_ == generation) window_.reset();
                    });
                }, {},
                [this](QPointF p) { closeWindow(p); }});
        if (!window_->start()) {
            window_.reset();
            return;
        }
    }
    resize();
    hover(window_->pointerPosition());
    window_->redraw();
}

int Dock::gapCount(int first, int count) const {
    return divider_ > first && divider_ < first + count ? Metrics::separator : 0;
}

void Dock::resize() {
    if (!window_ || groups_.isEmpty()) return;
    const auto output = window_->outputSize();
    const int available = output.isEmpty() ? 400 : output.height() - panelHeight_;
    const int room = std::max(Metrics::item, available - 2 * Metrics::padding);
    const int count = static_cast<int>(groups_.size());
    if (count * Metrics::item + gapCount(0, count) <= room) first_ = 0;
    first_ = std::clamp(first_, 0, count - 1);
    visible_ = std::min(count - first_, room / Metrics::item);
    if (visible_ * Metrics::item + gapCount(first_, visible_) > room) --visible_;
    window_->resize({shown_ ? Metrics::width : Metrics::handle,
                    visible_ * Metrics::item + gapCount(first_, visible_) + 2 * Metrics::padding},
                   autoHide_ || groups_.size() == 1 ? 0 : Metrics::width);
}

QRect Dock::itemRect(int index) const {
    const int offset = divider_ > first_ && index >= divider_ ? Metrics::separator : 0;
    return {Metrics::padding, Metrics::padding + (index - first_) * Metrics::item + offset,
            Metrics::width - 2 * Metrics::padding, Metrics::item};
}

int Dock::itemAt(QPointF point) const {
    if (point.x() < 0 || !QRect(QPoint(), size_).contains(point.toPoint())) return -1;
    for (int i = first_; i < first_ + visible_; ++i) {
        if (itemRect(i).contains(point.toPoint())) return i;
    }
    return -1;
}

QString Dock::itemKey(int index) const {
    if (index >= 0 && index < groups_.size()) return groups_.at(index).key;
    return {};
}

void Dock::paint(QPainter& painter, QSize size) {
    if (size != size_) {
        size_ = size;
        hideTooltip();
        hover_ = -1;
        hoverFeedback_.setTarget({});
    }
    resize();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(theme_.outline);
    painter.setBrush(theme_.menu);
    painter.drawRoundedRect(QRectF(-ShellMetrics::radius, .5, size.width() + ShellMetrics::radius - .5,
                                  size.height() - 1.),
                            ShellMetrics::radius, ShellMetrics::radius);
    if (size.width() < Metrics::width) return;
    if (gapCount(first_, visible_)) {
        const int y = itemRect(divider_).top() - Metrics::separator / 2;
        painter.drawLine(13, y, Metrics::width - 13, y);
    }
    for (int i = first_; i < first_ + visible_; ++i) {
        const auto rect = itemRect(i);
        const auto& group = groups_.at(i);
        const bool active = std::ranges::any_of(group.windows, &ShellWindow::focused);
        theme_.control(painter, rect.adjusted(0, 2, 0, -2), hoverFeedback_.amount(group.key), active);
        const int icon = group.key == launcherKey ? 28 : iconSize_;
        const QRect area((Metrics::width - icon) / 2, rect.top() + (rect.height() - icon) / 2, icon, icon);
        painter.drawPixmap(area, group.icon.pixmap(area.size(), painter.device()->devicePixelRatio()));
        if (!group.windows.isEmpty()) {
            const int marks = std::min(3, static_cast<int>(group.windows.size()));
            const int middle = rect.top() + rect.height() / 2;
            painter.setPen(Qt::NoPen);
            painter.setBrush(active ? theme_.accent : theme_.muted);
            for (int j = 0; j < marks; ++j) {
                const qreal y = middle + (j - (marks - 1) / 2.) * 4.;
                painter.drawEllipse(QPointF(right_ ? Metrics::width - 2.5 : 2.5, y), 1.15, 1.15);
            }
        }
    }
    const int next = itemAt(window_->pointerPosition());
    if (next != hover_) hover(window_->pointerPosition());
}

void Dock::hover(QPointF p) {
    if (p.x() < 0 && autoHide_ && shown_ && !hide_.isActive()) hide_.start();
    if (p.x() >= 0) {
        hide_.stop();
        if (!shown_) {
            shown_ = true;
            resize();
        }
    }
    const int next = itemAt(p);
    if (next == hover_) return;
    hover_ = next;
    hoverFeedback_.setTarget(itemKey(next));
    hideTooltip();
    if (next >= 0 && shown_) tooltipTimer_.start();
}

void Dock::hideTooltip() {
    tooltipTimer_.stop();
    tooltip_.reset();
}

void Dock::showTooltip(QString text, int index) {
    hideTooltip();
    if (text.isEmpty() || !shown_ || menu_.visible()) return;
    const auto font = theme_.font(ShellTheme::Text::Caption);
    const auto output = window_->outputSize();
    const auto padding = 2 * ShellMetrics::Panel::tooltipPadding;
    text = QFontMetrics(font).elidedText(text, Qt::ElideRight,
        std::max(0, std::min(240, output.width() - 2 * Metrics::width) - padding));
    const QSize size(QFontMetrics(font).horizontalAdvance(text) + padding, ShellMetrics::Panel::tooltipHeight);
    const int y = std::max(0, (output.height() - panelHeight_ - size_.height()) / 2 +
                          itemRect(index).center().y() - size.height() / 2);
    const int side = (autoHide_ ? Metrics::width : 0) + ShellMetrics::Panel::tooltipGap;
    tooltip_ = std::make_unique<LayerWindow>(
        LayerWindow::Options{LayerWindow::Role::Tooltip, Qt::TopEdge, 0, window_->outputName(), size, 0, y, side, !right_},
        LayerWindow::Callbacks{[this, text = std::move(text), font](QPainter& painter, QSize dimensions) {
            const QRect rect(QPoint(), dimensions);
            theme_.frame(painter, rect);
            painter.setFont(font);
            painter.setPen(theme_.text);
            painter.drawText(rect, Qt::AlignCenter, text);
        }, {}, {}, {}, {}, {}, [] {}});
    if (!tooltip_->start()) tooltip_.reset();
}

void Dock::click(QPointF p, bool context) {
    if (!shown_) return;
    const int index = itemAt(p);
    hideTooltip();
    if (index < 0 || index >= groups_.size()) return;
    const auto& group = groups_.at(index);
    if (group.key == launcherKey) {
        if (!context) ipc_.send({{"command", "open_launcher"}});
    } else if (context) {
        contextMenu(group, p);
    } else if (group.windows.isEmpty()) {
        launch(group.app);
    } else {
        const auto focused = std::ranges::find(group.windows, true, &ShellWindow::focused);
        const auto next = focused == group.windows.end() || std::next(focused) == group.windows.end()
            ? group.windows.begin() : std::next(focused);
        ipc_.send(windowCommand(QStringLiteral("focus_window"), next->id));
    }
}

void Dock::closeWindow(QPointF p) {
    if (!shown_) return;
    const int index = itemAt(p);
    if (index < 0 || index >= groups_.size()) return;
    const auto& windows = groups_.at(index).windows;
    if (windows.isEmpty()) return;
    hideTooltip();
    const auto focused = std::ranges::find(windows, true, &ShellWindow::focused);
    ipc_.send(windowCommand(QStringLiteral("close_window"),
                            focused == windows.end() ? windows.first().id : focused->id));
}

void Dock::launch(const ApplicationEntry* app) {
    if (app) Applications::launch(process_, *app);
}

void Dock::contextMenu(const Group& group, QPointF point) {
    QVector<ShellMenu::Row> rows{{label(group.app, group.windows)}};
    if (group.app) {
        rows.append({QStringLiteral("Open application"), {}, [this, app = group.app] { launch(app); }});
        rows.append({group.pinned ? QStringLiteral("Unpin from dock") : QStringLiteral("Pin to dock"),
            {}, [this, id = group.app->id, pin = !group.pinned] {
                if (pins_.setPinned(id, pin)) {
                    refreshPins();
                    menu_.dismiss();
                } else {
                    menu_.setRows({{QStringLiteral("Could not save dock pins")},
                                   {QStringLiteral("Dismiss"), {}, [] {}}});
                }
            }, -1, {}, false});
    }
    for (const auto& window : group.windows) {
        rows.append({window.title, QStringLiteral("Workspace %1").arg(window.workspace + 1), [this, id = window.id] {
            ipc_.send(windowCommand(QStringLiteral("focus_window"), id));
        }});
        rows.append({QStringLiteral("Close %1").arg(window.title), {}, [this, id = window.id] {
            ipc_.send(windowCommand(QStringLiteral("close_window"), id));
        }});
    }
    const int available = window_->outputSize().height() - panelHeight_;
    const int y = std::max(0, (available - size_.height()) / 2 + point.toPoint().y());
    menu_.open(window_->outputName(), y, (autoHide_ ? Metrics::width : 0) + ShellMetrics::Menu::gap, !right_,
               std::move(rows));
}

} // namespace silenwm
