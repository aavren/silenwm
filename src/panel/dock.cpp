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

QString label(const ApplicationEntry* app, const QVector<ShellWindow>& windows) {
    return app ? app->name : windows.isEmpty() ? QString() : windows.first().title;
}

} // namespace

Dock::Dock(const Config& config, QString socket, QString output)
    : theme_(config.appearance, config.animations.shell),
      output_(std::move(output)),
      hoverFeedback_(theme_.animate, [this] { if (window_) window_->redraw(); }),
      ipc_(std::move(socket), [this](const QJsonObject& state) { update(state); }),
      menu_(theme_), panelHeight_(config.panel.visible && config.panel.position == PanelConfig::Position::Top
                                      ? config.panel.height : 0),
      iconSize_(config.dock.icon_size), itemHeight_(config.dock.icon_size + config.dock.spacing),
      radius_(config.dock.radius), opacity_(config.dock.opacity), indicator_(QString::fromStdString(config.dock.indicator)),
      localOnly_(config.dock.all_outputs), right_(config.dock.position == "right"),
      autoHide_(config.dock.auto_hide), reserve_(config.dock.reserve), shown_(!autoHide_) {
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
            showTooltip(label(group.app, group.windows), hover_);
        }
    });
}

void Dock::retune(const Config& config) {
    theme_ = ShellTheme(config.appearance, config.animations.shell);
    hoverFeedback_.setEnabled(theme_.animate);
    rebuild();
}

bool Dock::start() {
    ipc_.start();
    return true;
}

void Dock::update(const QJsonObject& snapshot) {
    auto windows = runningWindows(snapshot);
    if (localOnly_ && !output_.isEmpty())
        erase_if(windows, [this](const auto& window) { return window.output != output_; });
    if (windows_ == windows && (window_ || groups_.isEmpty())) return;
    windows_ = std::move(windows);
    rebuild();
}

void Dock::rebuild() {
    groups_.clear();
    auto add = [this](QString key, const ApplicationEntry* entry, const ShellWindow* window) {
        auto group = std::ranges::find(groups_, key, &Group::key);
        if (group == groups_.end()) {
            auto icon = entry ? Applications::icon(entry->icon) :
                QIcon::fromTheme(window ? window->appId : QString());
            if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
            groups_.append({std::move(key), entry, std::move(icon), {}});
            group = std::prev(groups_.end());
        }
        if (window) group->windows.append(*window);
    };
    // Preserve group locations when focus changes while still tracking the focused window.
    auto ordered = windows_;
    std::ranges::sort(ordered, {}, &ShellWindow::id);
    for (const auto& window : ordered) {
        const auto* app = apps_.forWindow(window.appId);
        auto key = app ? app->id : window.appId;
        if (key.isEmpty()) key = QString::number(window.id);
        add(key.toCaseFolded(), app, &window);
    }
    hideTooltip();
    hover_ = -1;
    hoverFeedback_.setTarget({});
    if (groups_.isEmpty()) {
        hide_.stop();
        menu_.dismiss();
        ++surfaceGeneration_;
        window_.reset();
        size_ = {};
        first_ = visible_ = 0;
        shown_ = !autoHide_;
        return;
    }
    if (!window_) {
        const auto generation = ++surfaceGeneration_;
        const auto initialSize = QSize(shown_ ? Metrics::width : Metrics::handle,
                                       itemHeight_ + 2 * Metrics::padding);
        window_ = std::make_unique<LayerWindow>(
            LayerWindow::Options{LayerWindow::Role::Dock, right_ ? Qt::RightEdge : Qt::LeftEdge, 0, output_, initialSize,
                                  autoHide_ || !reserve_ ? 0 : Metrics::width},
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

void Dock::resize() {
    if (!window_ || groups_.isEmpty()) return;
    const auto output = window_->outputSize();
    const int available = output.isEmpty() ? 400 : output.height() - panelHeight_;
    const int room = std::max(itemHeight_, available - 2 * Metrics::padding);
    const int count = static_cast<int>(groups_.size());
    if (count * itemHeight_ <= room) first_ = 0;
    first_ = std::clamp(first_, 0, count - 1);
    visible_ = std::min(count - first_, room / itemHeight_);
    window_->resize({shown_ ? Metrics::width : Metrics::handle,
                    visible_ * itemHeight_ + 2 * Metrics::padding},
                   autoHide_ || !reserve_ ? 0 : Metrics::width);
}

QRect Dock::itemRect(int index) const {
    return {Metrics::padding, Metrics::padding + (index - first_) * itemHeight_,
            Metrics::width - 2 * Metrics::padding, itemHeight_};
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
    auto background = theme_.dock;
    background.setAlphaF(opacity_ / 100.);
    painter.setBrush(background);
    painter.drawRoundedRect(QRectF(.5, .5, size.width() - 1., size.height() - 1.), radius_, radius_);
    if (size.width() < Metrics::width) return;
    for (int i = first_; i < first_ + visible_; ++i) {
        const auto rect = itemRect(i);
        const auto& group = groups_.at(i);
        const bool active = std::ranges::any_of(group.windows, &ShellWindow::focused);
        theme_.control(painter, rect.adjusted(0, 2, 0, -2), hoverFeedback_.amount(group.key), active);
        const int icon = iconSize_;
        const QRect area((Metrics::width - icon) / 2, rect.top() + (rect.height() - icon) / 2, icon, icon);
        painter.drawPixmap(area, group.icon.pixmap(area.size(), painter.device()->devicePixelRatio()));
        if (indicator_ == "line") {
            painter.fillRect(QRect(right_ ? size.width() - 3 : 1, rect.y() + 6, 2,
                std::max(1, rect.height() - 12)), active ? theme_.accent : theme_.muted);
        } else if (indicator_ != "none") {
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
    if (context || group.windows.size() > 1) contextMenu(group, p, context);
    else ipc_.send(windowCommand(QStringLiteral("focus_window"), group.windows.first().id));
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

void Dock::contextMenu(const Group& group, QPointF point, bool closeActions) {
    QVector<ShellMenu::Row> rows{{label(group.app, group.windows)}};
    for (const auto& window : group.windows) {
        rows.append({window.title, QStringLiteral("Workspace %1").arg(window.workspace + 1), [this, id = window.id] {
            ipc_.send(windowCommand(QStringLiteral("focus_window"), id));
        }});
        if (closeActions) rows.append({QStringLiteral("Close %1").arg(window.title), {}, [this, id = window.id] {
            ipc_.send(windowCommand(QStringLiteral("close_window"), id));
        }});
    }
    const int available = window_->outputSize().height() - panelHeight_;
    const int y = std::max(0, (available - size_.height()) / 2 + point.toPoint().y());
    menu_.open(window_->outputName(), y, (autoHide_ ? Metrics::width : 0) + ShellMetrics::Menu::gap, !right_,
               std::move(rows));
}

} // namespace silenwm
