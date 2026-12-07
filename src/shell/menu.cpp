#include "silenwm/shell/menu.hpp"

#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace silenwm {
namespace {
namespace Metrics = ShellMetrics::Menu;
constexpr int initialRows = 10;
constexpr int sliderWidth = 100;
}

ShellMenu::ShellMenu(const ShellTheme& theme)
    : theme_(theme), hoverFeedback_(theme.animate, [this] { if (window_) window_->redraw(); }) {}

bool ShellMenu::open(QString output, int top, int side, bool left, QVector<Row> rows) {
    close();
    if (rows.isEmpty()) return false;
    rows_ = std::move(rows);
    selected_ = first_ = 0;
    const auto height = std::min(initialRows, static_cast<int>(rows_.size())) * Metrics::row + 2 * Metrics::padding;
    window_ = std::make_unique<LayerWindow>(
        LayerWindow::Options{LayerWindow::Role::Menu, Qt::TopEdge, 0, std::move(output),
                             {Metrics::width, height}, 0, top, side, left, theme_.animate},
        LayerWindow::Callbacks{
            [this](QPainter& painter, QSize size) { paint(painter, size); },
            [this](QPointF p) { if (items_.contains(p.toPoint())) { hover(p); activate(); } },
            [this](double delta) { if (delta) key(delta > 0 ? XKB_KEY_Down : XKB_KEY_Up); },
            [this](uint32_t sym, const QString& text, bool ctrl) { key(sym, text, ctrl); },
            [this](QPointF p) { hover(p); }, {}, [this] { dismiss(); },
            [this](QPointF p, bool released) { drag(p, released); }
        });
    if (window_->start()) return true;
    close();
    return false;
}

void ShellMenu::setRows(QVector<Row> rows) {
    if (!window_) return;
    if (rows.isEmpty()) {
        dismiss();
        return;
    }
    rows_ = std::move(rows);
    selected_ = std::min(selected_, static_cast<int>(rows_.size()) - 1);
    if (dragging_ >= rows_.size()) dragging_ = -1;
    const auto height = std::min(initialRows, static_cast<int>(rows_.size())) * Metrics::row + 2 * Metrics::padding;
    window_->resize({Metrics::width, height}, 0);
    window_->redraw();
}

void ShellMenu::close() {
    ++generation_;
    hoverFeedback_.setTarget({});
    clearPassword();
    window_.reset();
    dragging_ = -1;
    rows_.clear();
}

void ShellMenu::dismiss() {
    // Surface callbacks run inside Wayland dispatch and cannot destroy the connection there.
    const auto generation = generation_;
    QTimer::singleShot(0, &lifetime_, [this, generation] {
        if (generation_ == generation) close();
    });
}

void ShellMenu::select(int row) {
    if (!window_ || row < 0 || row >= rows_.size()) return;
    selected_ = row;
    window_->redraw();
}

void ShellMenu::clearPassword() {
    password_.fill(QChar(0));
    password_.clear();
    submitPassword_ = {};
}

void ShellMenu::requestPassword(QString title, std::function<void(QString)> submit, std::function<void()> cancel) {
    clearPassword();
    submitPassword_ = std::move(submit);
    setRows({{std::move(title)}, {QStringLiteral("Password")},
             {QStringLiteral("Connect"), {}, [this] {
                 if (password_.isEmpty()) return;
                 auto submit = std::move(submitPassword_);
                 auto password = std::move(password_);
                 clearPassword();
                 submit(std::move(password));
             }, -1, {}, false}, {QStringLiteral("Cancel"), {}, [this, cancel = std::move(cancel)] {
                 clearPassword();
                 cancel();
             }, -1, {}, false}});
    select(1);
}

void ShellMenu::paint(QPainter& painter, QSize size) {
    theme_.frame(painter, QRectF(QPointF(), QSizeF(size)));
    items_ = QRect(QPoint(), size).adjusted(Metrics::padding, Metrics::padding, -Metrics::padding, -Metrics::padding);
    visibleRows_ = std::max(1, items_.height() / Metrics::row);
    first_ = std::clamp(first_, 0, std::max(0, static_cast<int>(rows_.size()) - visibleRows_));
    if (selected_ < first_) first_ = selected_;
    if (selected_ >= first_ + visibleRows_) first_ = selected_ - visibleRows_ + 1;
    for (int i = first_; i < rows_.size() && i < first_ + visibleRows_; ++i) {
        const auto& row = rows_.at(i);
        QRect rect(items_.left(), items_.top() + (i - first_) * Metrics::row, items_.width(), Metrics::row);
        const bool passwordField = submitPassword_ && i == 1;
        const bool interactive = row.action || row.setLevel || passwordField;
        if (interactive) {
            const auto control = rect.adjusted(0, 1, 0, -1);
            theme_.control(painter, control, hoverFeedback_.amount(QString::number(i)), i == selected_);
            if (i == selected_) painter.fillRect(QRect(control.left() + 1, control.center().y() - 6, 2, 13),
                                                 theme_.accent);
        }
        auto label = rect.adjusted(9, 0, -9, 0);
        const auto detail = passwordField ? QString(password_.size(), QChar(0x2022))
                           : row.level >= 0 ? QStringLiteral("%1%").arg(row.level) : row.detail;
        painter.setFont(theme_.font(ShellTheme::Text::Caption));
        const int right = std::min(label.width() / 2, painter.fontMetrics().horizontalAdvance(detail) + 8);
        painter.setPen(theme_.muted);
        painter.drawText(label, Qt::AlignVCenter | Qt::AlignRight,
                         painter.fontMetrics().elidedText(detail, Qt::ElideRight, right));
        label.adjust(0, 0, -right - (row.level >= 0 ? sliderWidth + 4 : 0), 0);
        painter.setFont(theme_.font(i == 0 ? ShellTheme::Text::Controls : ShellTheme::Text::Body));
        painter.setPen(i == 0 || interactive ? theme_.text : theme_.muted);
        painter.drawText(label, Qt::AlignVCenter,
                         painter.fontMetrics().elidedText(row.label, Qt::ElideRight, std::max(0, label.width())));
        if (row.level >= 0) {
            const QRect track(items_.right() - sliderWidth - 41, rect.center().y() - 2, sliderWidth, 4);
            const int filled = sliderWidth * std::clamp(row.level, 0, 100) / 100;
            painter.setPen(Qt::NoPen);
            painter.setBrush(theme_.outline);
            painter.drawRoundedRect(track, 2, 2);
            painter.setBrush(row.setLevel ? theme_.accent : theme_.muted);
            if (filled > 0) painter.drawRoundedRect(QRect(track.topLeft(), QSize(filled, 4)), 2, 2);
            if (row.setLevel) painter.drawEllipse(QPointF(track.left() + filled, track.center().y() + .5), 3.5, 3.5);
        }
    }
}

void ShellMenu::hover(QPointF point) {
    if (dragging_ >= 0) return;
    if (!items_.contains(point.toPoint())) {
        hoverFeedback_.setTarget({});
        return;
    }
    const int next = first_ + (point.toPoint().y() - items_.top()) / Metrics::row;
    hoverFeedback_.setTarget(next < rows_.size() ? QString::number(next) : QString());
    if (next == selected_ || next >= rows_.size()) return;
    selected_ = next;
    window_->redraw();
}

void ShellMenu::key(uint32_t key, const QString& text, bool ctrl) {
    if (key == XKB_KEY_Escape) dismiss();
    if (rows_.isEmpty()) return;
    if (key == XKB_KEY_Return || key == XKB_KEY_KP_Enter) {
        if (submitPassword_ && selected_ == 1) selected_ = 2;
        activate();
    }
    if (submitPassword_ && !ctrl) {
        if (key == XKB_KEY_BackSpace && !password_.isEmpty()) {
            const auto codeUnits = password_.back().isLowSurrogate() && password_.size() > 1 ? 2 : 1;
            password_.chop(codeUnits);
            select(1);
        } else if (!text.isEmpty() && text.front().isPrint() && password_.size() + text.size() <= 64) {
            password_ += text;
            select(1);
        }
    }
    if (key == XKB_KEY_Up || key == XKB_KEY_Down) {
        selected_ = std::clamp(selected_ + (key == XKB_KEY_Down ? 1 : -1), 0, static_cast<int>(rows_.size()) - 1);
        window_->redraw();
    }
    if ((key == XKB_KEY_Left || key == XKB_KEY_Right) && rows_.at(selected_).setLevel) {
        auto& row = rows_[selected_];
        row.level = std::clamp(row.level + (key == XKB_KEY_Right ? 5 : -5), 0, 100);
        row.setLevel(row.level);
        window_->redraw();
    }
}

void ShellMenu::activate() {
    if (rows_.isEmpty()) return;
    const auto row = rows_.at(selected_);
    if (!row.action) return;
    if (row.closeOnClick) dismiss();
    row.action();
}

void ShellMenu::drag(QPointF point, bool released) {
    const int start = items_.right() - sliderWidth - 41;
    if (dragging_ < 0 && items_.contains(point.toPoint()) && point.x() >= start - 5 &&
        point.x() <= start + sliderWidth + 5) {
        const int row = first_ + (point.toPoint().y() - items_.top()) / Metrics::row;
        if (row < rows_.size() && rows_.at(row).setLevel) dragging_ = row;
    }
    if (dragging_ < 0) return;
    auto& row = rows_[dragging_];
    row.level = std::clamp(point.toPoint().x() - start, 0, 100);
    if (released) {
        row.setLevel(row.level);
        dragging_ = -1;
    }
    window_->redraw();
}

} // namespace silenwm
