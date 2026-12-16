#include "silenwm/panel/panel.hpp"

#include <QDateTime>
#include <QFontMetrics>
#include <QJsonArray>
#include <QPainter>

#include <algorithm>

namespace silenwm {
namespace {

namespace Metrics = ShellMetrics::Panel;
using Text = ShellTheme::Text;

QRect iconRect(const QRect& rect, int size = ShellMetrics::icon) {
    return {rect.x() + (rect.width() - size) / 2, rect.y() + (rect.height() - size) / 2, size, size};
}

void paintAudio(QPainter& painter, const QRect& area, AudioGlyph state) {
    painter.save();
    painter.translate(area.topLeft());
    painter.drawPolyline(QPolygonF{{1, 5}, {4, 5}, {7, 2}, {7, 13}, {4, 10}, {1, 10}, {1, 5}});
    if (state == AudioGlyph::Muted) {
        painter.drawLine(9, 5, 13, 10);
        painter.drawLine(13, 5, 9, 10);
    } else if (state == AudioGlyph::Unavailable) {
        painter.drawLine(10, 4, 10, 9);
        painter.drawPoint(10, 11);
    } else if (state >= AudioGlyph::Low) {
        painter.drawArc(QRect(5, 5, 5, 5), -58 * 16, 116 * 16);
        if (state >= AudioGlyph::Medium) painter.drawArc(QRect(4, 3, 9, 9), -58 * 16, 116 * 16);
        if (state >= AudioGlyph::High) painter.drawArc(QRect(3, 1, 13, 13), -58 * 16, 116 * 16);
    }
    painter.restore();
}

void paintNetwork(QPainter& painter, const QRect& area, bool online) {
    painter.save();
    painter.translate(area.topLeft());
    painter.drawRect(1, 2, 12, 8);
    painter.drawLine(7, 11, 7, 13);
    painter.drawLine(4, 13, 10, 13);
    if (!online) painter.drawLine(4, 8, 10, 4);
    painter.restore();
}

void paintBattery(QPainter& painter, const QRect& area, int level, const QColor& color) {
    painter.save();
    painter.translate(area.topLeft());
    painter.drawRect(0, 4, 12, 7);
    painter.drawLine(14, 6, 14, 9);
    const int fill = level * 9 / 100;
    if (fill > 0) painter.fillRect(QRect(2, 6, fill, 4), color);
    painter.restore();
}

void paintSession(QPainter& painter, const QRect& area) {
    painter.save();
    painter.translate(area.topLeft());
    painter.drawArc(QRect(2, 3, 10, 10), 120 * 16, 300 * 16);
    painter.drawLine(7, 1, 7, 7);
    painter.restore();
}

std::shared_ptr<PanelTray> sharedTray() {
    static std::weak_ptr<PanelTray> instance;
    auto tray = instance.lock();
    if (!tray) {
        tray = std::make_shared<PanelTray>();
        tray->start();
        instance = tray;
    }
    return tray;
}

}  // namespace

Qt::Edge panelEdge(PanelConfig::Position position) {
    switch (position) {
    case PanelConfig::Position::Top: return Qt::TopEdge;
    case PanelConfig::Position::Bottom: return Qt::BottomEdge;
    case PanelConfig::Position::Left: return Qt::LeftEdge;
    case PanelConfig::Position::Right: return Qt::RightEdge;
    }
    return Qt::TopEdge;
}

Panel::Panel(const Config& config, QString socket, QString output)
    : theme_(config.appearance, config.animations.shell),
      window_({LayerWindow::Role::Panel, panelEdge(config.panel.position), config.panel.height,
               std::move(output)},
              {[this](QPainter& p, QSize size) { paint(p, size); },
               [this](QPointF p) { click(p); },
               [this](double delta) { scroll(delta); }, {},
               [this](QPointF p) { updateHover(p); },
               [this](QPointF p) { click(p, true); }}),
      hover_(theme_.animate, [this] { window_.redraw(); }),
      ipc_(std::move(socket), [this](const QJsonObject& state) { updateState(state); }),
      menus_(theme_, status_, ipc_),
      edge_(panelEdge(config.panel.position)),
      vertical_(edge_ == Qt::LeftEdge || edge_ == Qt::RightEdge),
      config_(config.panel),
      showEmpty_(config.panel.show_empty_workspaces),
      showTitle_(config.panel.show_window_title) {
    if (config.appearance.panel_font_size) theme_.fontSize = config.appearance.panel_font_size;
    clock_.setSingleShot(true);
    clock_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&clock_, &QTimer::timeout, &clock_, [this] {
        window_.redraw();
        scheduleClock();
    });
    QObject::connect(&status_, &PanelStatus::changed, &status_, [this] { window_.redraw(); });
    tooltipTimer_.setSingleShot(true);
    tooltipTimer_.setInterval(ShellMetrics::tooltipDelay);
    QObject::connect(&tooltipTimer_, &QTimer::timeout, &tooltipTimer_, [this] { showTooltip(); });
}

void Panel::retune(const Config& config) {
    theme_ = ShellTheme(config.appearance, config.animations.shell);
    if (config.appearance.panel_font_size) theme_.fontSize = config.appearance.panel_font_size;
    hover_.setEnabled(theme_.animate);
    window_.redraw();
}

bool Panel::start() {
    if (!window_.start()) return false;
    ipc_.start();
    status_.start();
    if (std::ranges::find(config_.modules, "tray") != config_.modules.end()) {
        tray_ = sharedTray();
        QObject::connect(tray_.get(), &PanelTray::changed, &clock_, [this] { window_.redraw(); });
    }
    scheduleClock();
    return true;
}

void Panel::scheduleClock() {
    const auto now = QTime::currentTime();
    const int interval = config_.clock_format.find('s') == std::string::npos
        ? 60000 - now.second() * 1000 : 1000;
    clock_.start(interval - now.msec());
}

bool Panel::refreshModel() {
    const auto output = window_.outputName();
    if (!snapshotDirty_ && output == modelOutput_) return false;
    snapshotDirty_ = false;
    modelOutput_ = output;
    auto state = panelState(snapshot_, output, showEmpty_);
    if (state_ == state) return false;
    if (state.output != state_.output) {
        workspaceOffset_ = 0;
        activeWorkspace_ = -1;
    }
    state_ = std::move(state);
    return true;
}

void Panel::updateState(const QJsonObject& snapshot) {
    if (snapshot_ == snapshot) return;
    snapshot_ = snapshot;
    snapshotDirty_ = true;
    if (refreshModel()) window_.redraw();
}

void Panel::drawControl(QPainter& painter, const QRect& rect, const QString& key, bool active) {
    theme_.control(painter, rect, hover_.amount(key), active);
}

void Panel::paint(QPainter& painter, QSize size) {
    if (size != size_) {
        window_.hideTooltip();
        hoverKey_.clear();
        hover_.setTarget({});
        size_ = size;
    }
    refreshModel();
    hits_.clear();
    const QRect bounds(QPoint(), size);
    auto background = theme_.panel;
    background.setAlphaF(config_.opacity / 100.);
    painter.fillRect(bounds, background);
    painter.setClipRect(bounds);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(theme_.separator);
    switch (edge_) {
    case Qt::TopEdge: painter.drawLine(bounds.bottomLeft(), bounds.bottomRight()); break;
    case Qt::BottomEdge: painter.drawLine(bounds.topLeft(), bounds.topRight()); break;
    case Qt::LeftEdge: painter.drawLine(bounds.topRight(), bounds.bottomRight()); break;
    case Qt::RightEdge: painter.drawLine(bounds.topLeft(), bounds.bottomLeft()); break;
    }

    const int length = vertical_ ? size.height() : size.width();
    const int thickness = vertical_ ? size.width() : size.height();
    const auto rectAt = [this, thickness](int pos, int span) {
        const int across = std::max(0, thickness - 2 * Metrics::verticalPadding);
        return vertical_ ? QRect(Metrics::verticalPadding, pos, across, span)
                         : QRect(pos, Metrics::verticalPadding, span, across);
    };
    const auto now = QDateTime::currentDateTime();
    const auto date = config_.show_date ? QLocale().toString(now.date(), QString::fromStdString(config_.date_format)) : QString{};
    const auto time = now.time().toString(vertical_ ? QStringLiteral("HH\nmm") : QString::fromStdString(config_.clock_format));
    const auto clockTooltip = QLocale().toString(now, QLocale::LongFormat);
    const auto clockFont = theme_.font(Text::Clock);
    const auto dateFont = theme_.font(Text::Caption);
    const int dateWidth = QFontMetrics(dateFont).horizontalAdvance(date);
    const int timeWidth = QFontMetrics(clockFont).horizontalAdvance(time);
    const int preferredClock = vertical_ ? 32 : dateWidth + timeWidth + (date.isEmpty() ? 1 : 3) * Metrics::padding;
    const int minimumClock = vertical_ ? 32 : timeWidth + Metrics::padding;
    painter.setFont(theme_.font(Text::Body));
    const int rightLimit = (length + minimumClock + 1) / 2 + Metrics::sectionGap;

    int right = length - Metrics::padding;
    auto rightItem = [&](int span, const QString& key, QString tooltip) {
        if (right - span < rightLimit) return QRect();
        right -= span;
        const auto rect = rectAt(right, span);
        hits_.append({rect, key, std::move(tooltip), {}, {}});
        return rect;
    };

    const auto enabled = [this](std::string_view module) {
        return std::ranges::find(config_.modules, module) != config_.modules.end();
    };
    if (state_.connected && enabled("session")) {
        const auto key = QStringLiteral("session");
        const auto rect = rightItem(Metrics::status, key, QStringLiteral("Session"));
        if (!rect.isEmpty()) {
            drawControl(painter, rect, key);
            painter.setPen(theme_.text);
            paintSession(painter, iconRect(rect));
        }
    }

    // Keep service indicators ahead of tray items on a narrow output.
    if (const auto battery = status_.battery(); battery && enabled("battery")) {
        const auto percent = QStringLiteral("%1%").arg(battery->percent);
        const auto rect = rightItem(vertical_ ? Metrics::status : 56, QStringLiteral("battery"),
            battery->charging ? QStringLiteral("Charging · %1").arg(percent) : QStringLiteral("Battery · %1").arg(percent));
        if (!rect.isEmpty()) {
            painter.setPen(theme_.text);
            if (vertical_) {
                painter.drawText(rect, Qt::AlignCenter, percent);
            } else {
                const QRect glyph(rect.left() + 4, rect.center().y() - ShellMetrics::icon / 2,
                                  ShellMetrics::icon, ShellMetrics::icon);
                paintBattery(painter, glyph, battery->percent, theme_.text);
                painter.drawText(rect.adjusted(23, 0, 0, 0), Qt::AlignVCenter, percent);
            }
        }
    }
    if (enabled("audio")) {
        const auto audio = status_.audio();
        const auto glyph = audioGlyph(audio);
        const auto key = QStringLiteral("audio");
        const auto rect = rightItem(Metrics::status, key, !audio ? QStringLiteral("Audio unavailable") :
            audio->muted ? QStringLiteral("Output muted") : QStringLiteral("Output volume %1%").arg(audio->percent));
        if (!rect.isEmpty()) {
            drawControl(painter, rect, key);
            painter.setPen(glyph <= AudioGlyph::Muted ? theme_.muted : theme_.text);
            paintAudio(painter, iconRect(rect), glyph);
        }
    }
    if (const auto network = status_.network(); !network.isEmpty() && enabled("network")) {
        const auto rect = rightItem(Metrics::status, QStringLiteral("network"), network);
        if (!rect.isEmpty()) {
            drawControl(painter, rect, QStringLiteral("network"));
            painter.setPen(status_.networkOnline() ? theme_.text : theme_.muted);
            paintNetwork(painter, iconRect(rect), status_.networkOnline());
        }
    }

    const auto icons = tray_ ? tray_->items() : QVector<PanelTray::Item>{};
    const int traySlots = std::min(static_cast<int>(icons.size()),
                                  std::max(0, right - rightLimit) / Metrics::trayItem);
    for (int i = traySlots - 1; i >= 0; --i) {
        const auto& item = icons.at(i);
        const auto key = QStringLiteral("tray/") + item.address;
        const auto rect = rightItem(Metrics::trayItem, key, item.label);
        if (rect.isEmpty()) continue;
        hits_.back().trayAddress = item.address;
        drawControl(painter, rect, key);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        auto glyph = iconRect(rect);
        auto dimensions = item.icon.size();
        dimensions.scale(glyph.size(), Qt::KeepAspectRatio);
        glyph.setSize(dimensions);
        glyph.moveCenter(rect.center());
        painter.drawImage(glyph, item.icon);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }

    const int minimumLeft = Metrics::padding + (state_.workspaces.isEmpty() ? 0 : Metrics::workspace) + Metrics::sectionGap;
    const int clockWidth = centeredClockWidth(length, minimumLeft, right - Metrics::sectionGap, preferredClock);
    const int clockStart = (length - clockWidth) / 2;
    if (clockWidth >= minimumClock && enabled("clock")) {
        const auto rect = rectAt(clockStart, clockWidth);
        if (!vertical_ && !date.isEmpty() && clockWidth == preferredClock) {
            const int start = rect.x() + Metrics::padding;
            painter.setFont(dateFont);
            painter.setPen(theme_.muted);
            painter.drawText(QRect(start, rect.y(), dateWidth, rect.height()), Qt::AlignCenter, date);
            painter.setFont(clockFont);
            painter.setPen(theme_.text);
            painter.drawText(QRect(start + dateWidth + Metrics::padding, rect.y(), timeWidth, rect.height()),
                             Qt::AlignCenter, time);
        } else {
            painter.setFont(clockFont);
            painter.setPen(theme_.text);
            painter.drawText(rect, Qt::AlignCenter, time);
        }
        hits_.append({rect, QStringLiteral("clock"), clockTooltip, {}, {}});
    }
    const int leftLimit = clockWidth >= minimumClock ? clockStart - Metrics::sectionGap : right;
    int left = Metrics::padding;
    const int workspaceStart = left;
    const int cell = config_.workspace_style == "names" ? 56 : Metrics::workspace;
    const int step = cell + Metrics::workspaceGap;
    const int count = enabled("workspaces") ? static_cast<int>(state_.workspaces.size()) : 0;
    const int visible = std::min(count, std::max(0, leftLimit - left + Metrics::workspaceGap) / step);
    workspaceOffset_ = std::clamp(workspaceOffset_, 0, count - visible);
    const auto active = std::ranges::find_if(state_.workspaces, [](const auto& ws) { return ws.active; });
    if (active != state_.workspaces.end() && active->index != activeWorkspace_ && visible > 0) {
        activeWorkspace_ = active->index;
        const int index = static_cast<int>(active - state_.workspaces.begin());
        workspaceOffset_ = std::clamp(workspaceOffset_, std::max(0, index - visible + 1), index);
    }
    painter.setFont(theme_.font(Text::Controls));
    for (int i = 0; i < visible; ++i) {
        const auto& ws = state_.workspaces.at(workspaceOffset_ + i);
        const auto rect = rectAt(left, cell);
        const auto text = QString::number(ws.index + 1);
        const auto key = QStringLiteral("workspace/") + text;
        drawControl(painter, rect, key, ws.active && config_.workspace_style == "filled");
        painter.setPen(ws.active || ws.occupied ? theme_.text : theme_.muted);
        const bool graphic = config_.workspace_style == "dots" || config_.workspace_style == "rectangles";
        if (graphic) {
            painter.setBrush(ws.active ? theme_.accent : ws.occupied ? theme_.muted : theme_.outline);
            painter.setPen(Qt::NoPen);
            const auto c = rect.center();
            if (config_.workspace_style == "dots") painter.drawEllipse(c, ws.active ? 4 : 3, ws.active ? 4 : 3);
            else painter.drawRect(QRect(c.x() - 6, c.y() - 3, 12, 7));
        } else {
            const auto label = config_.workspace_style == "names" && !ws.name.isEmpty() ? ws.name : text;
            painter.drawText(rect, Qt::AlignCenter, painter.fontMetrics().elidedText(label, Qt::ElideRight, cell - 4));
        }
        if (!graphic && (ws.active || ws.occupied)) {
            const int marker = ws.active ? 10 : 4;
            const QRect underline(rect.x() + (rect.width() - marker) / 2, rect.bottom() - 1,
                                  marker, ws.active ? 2 : 1);
            painter.fillRect(underline, ws.active ? theme_.accent : theme_.muted);
        }
        hits_.append({rect, key, ws.name.isEmpty() ? QStringLiteral("Workspace %1").arg(text) : ws.name,
                     {{QStringLiteral("command"), QStringLiteral("focus_workspace")},
                      {QStringLiteral("index"), ws.index}, {QStringLiteral("output"), state_.output}}, {}});
        left += step;
    }
    workspaceArea_ = rectAt(workspaceStart, left - workspaceStart);

    const QString title = !state_.connected ? QStringLiteral("IPC unavailable")
                          : showTitle_ ? state_.focusedTitle : QString();
    if (!vertical_ && !title.isEmpty() && left + Metrics::sectionGap < leftLimit) {
        const auto rect = rectAt(left + Metrics::sectionGap, leftLimit - left - Metrics::sectionGap);
        painter.setFont(theme_.font(Text::Body));
        painter.setPen(theme_.muted);
        painter.drawText(rect, Qt::AlignVCenter, painter.fontMetrics().elidedText(title, Qt::ElideRight, rect.width()));
        hits_.append({rect, QStringLiteral("title"), title, {}, {}});
    }
    updateHover(window_.pointerPosition());
}

void Panel::updateHover(QPointF point) {
    const auto hit = std::ranges::find_if(hits_, [point](const auto& item) {
        return item.rect.contains(point.toPoint());
    });
    const auto next = hit == hits_.end() ? QString() : hit->key;
    if (next == hoverKey_) return;
    hoverKey_ = next;
    hover_.setTarget(next);
    tooltipTimer_.stop();
    window_.hideTooltip();
    if (hit != hits_.end() && !hit->tooltip.isEmpty()) tooltipTimer_.start();
    window_.redraw();
}

void Panel::showTooltip() {
    const auto hit = std::ranges::find_if(hits_, [this](const auto& item) { return item.key == hoverKey_; });
    if (hit == hits_.end() || hit->tooltip.isEmpty()) return;
    const auto font = theme_.font(Text::Caption);
    const QFontMetrics metrics(font);
    const int limit = std::max(0, (vertical_ ? 280 : std::min(280, size_.width())) - 2 * Metrics::tooltipPadding);
    const auto text = metrics.elidedText(hit->tooltip, Qt::ElideRight, limit);
    const QSize size(metrics.horizontalAdvance(text) + 2 * Metrics::tooltipPadding, Metrics::tooltipHeight);
    QPoint origin;
    if (vertical_) {
        origin.setY(std::clamp(hit->rect.center().y() - size.height() / 2, 0,
                               std::max(0, size_.height() - size.height())));
        origin.setX(edge_ == Qt::LeftEdge ? size_.width() + Metrics::tooltipGap : -size.width() - Metrics::tooltipGap);
    } else {
        origin.setX(std::clamp(hit->rect.center().x() - size.width() / 2, 0,
                               std::max(0, size_.width() - size.width())));
        origin.setY(edge_ == Qt::TopEdge ? size_.height() + Metrics::tooltipGap : -size.height() - Metrics::tooltipGap);
    }
    window_.showTooltip(origin, size, [&](QPainter& painter) {
        const QRect rect(QPoint(), size);
        theme_.frame(painter, rect);
        painter.setPen(theme_.text);
        painter.setFont(font);
        painter.drawText(rect, Qt::AlignCenter, text);
    });
}

QPoint Panel::trayPosition(QPoint local) const {
    for (const auto& value : snapshot_.value(QStringLiteral("outputs")).toArray()) {
        const auto output = value.toObject();
        if (output.value(QStringLiteral("name")).toString() != state_.output) continue;
        QPoint origin(output.value(QStringLiteral("x")).toInt(), output.value(QStringLiteral("y")).toInt());
        switch (edge_) {
        case Qt::TopEdge: origin.ry() -= size_.height(); break;
        case Qt::BottomEdge: origin.ry() += output.value(QStringLiteral("height")).toInt(); break;
        case Qt::LeftEdge: origin.rx() -= size_.width(); break;
        case Qt::RightEdge: origin.rx() += output.value(QStringLiteral("width")).toInt(); break;
        }
        return origin + local;
    }
    return local;
}

void Panel::click(QPointF point, bool secondary) {
    const auto hit = std::ranges::find_if(hits_, [point](const auto& item) {
        return item.rect.contains(point.toPoint());
    });
    if (hit == hits_.end()) return;
    tooltipTimer_.stop();
    window_.hideTooltip();
    if (!hit->trayAddress.isEmpty()) {
        if (tray_) tray_->activate(hit->trayAddress, trayPosition(point.toPoint()), secondary);
    } else if (!secondary && (hit->key == QStringLiteral("audio") ||
                               hit->key == QStringLiteral("network") || hit->key == QStringLiteral("session"))) {
        using Kind = SystemMenus::Kind;
        const auto kind = hit->key == QStringLiteral("audio") ? Kind::Audio :
                          hit->key == QStringLiteral("network") ? Kind::Network : Kind::Session;
        const int side = vertical_ ? ShellMetrics::Menu::gap : std::max(ShellMetrics::Menu::gap,
            size_.width() - hit->rect.center().x() - ShellMetrics::Menu::width / 2);
        menus_.open(kind, state_.output, side);
    } else if (!secondary && !hit->request.isEmpty()) {
        ipc_.send(hit->request);
    }
}

void Panel::scroll(double delta) {
    if (delta == 0 || !workspaceArea_.contains(window_.pointerPosition().toPoint())) return;
    workspaceOffset_ += delta > 0 ? 1 : -1;
    window_.hideTooltip();
    hoverKey_.clear();
    hover_.setTarget({});
    window_.redraw();
}

}  // namespace silenwm
