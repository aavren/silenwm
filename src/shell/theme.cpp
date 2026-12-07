#include "silenwm/shell/theme.hpp"
#include "silenwm/common/config.hpp"

#include <QPainter>
#include <QImageReader>

static void loadThemeResources() { Q_INIT_RESOURCE(silen_assets); }

#include <algorithm>

namespace silenwm {
namespace {

QColor opaque(const Color& color) {
    return QColor::fromRgbF(color.r, color.g, color.b);
}

}  // namespace

QSize ShellMetrics::Launcher::fit(QSize output) {
    const int width = output.width() - 2 * screenMargin - ShellMetrics::Dock::width;
    const int height = output.height() - 2 * screenMargin - PanelConfig::defaultHeight;
    return preferredSize.boundedTo(QSize(std::max(1, width), std::max(1, height)));
}

QSize ShellMetrics::Launcher::contentSize(int resultCount, bool error) {
    const auto height = 2 * edge + search + listGap + std::clamp(resultCount, 1, maxRows) * row + footer +
                        (error ? errorLine : 0);
    return {width, height};
}

ShellTheme::ShellTheme(const AppearanceConfig& config, bool animate)
    : background(opaque(config.background)), surface(opaque(config.surface)),
      panel(opaque(config.panel_background)), dock(opaque(config.dock_background)),
      settings(opaque(config.settings_background)), secondary(opaque(config.elevated)),
      menu(opaque(config.menu_background)), hover(opaque(config.hover)), selected(opaque(config.selected)),
      separator(opaque(config.separator)),
      outline(opaque(config.unfocused_border)), focus(opaque(config.focused_border)),
      accent(opaque(config.accent)), text(opaque(config.primary_text)), muted(opaque(config.secondary_text)),
      animate(animate), fontFamily(QString::fromStdString(config.font_family)),
      monospace(QString::fromStdString(config.monospace)), fontSize(config.font_size) {
    static const bool resources = [] { loadThemeResources(); return true; }();
    (void)resources;
}

QFont ShellTheme::font(Text role) const {
    QFont font(fontFamily);
    font.setStyleHint(QFont::SansSerif);
    font.setPixelSize(fontSize + (role == Text::Search || role == Text::Result ? 2 : role == Text::Clock ? 1 : 0));
    if (role == Text::Controls || role == Text::Result) font.setWeight(QFont::DemiBold);
    return font;
}

QIcon ShellTheme::logo() {
    return QIcon(QStringLiteral(":/assets/silen-settings.svg"));
}

QString ShellTheme::widgetStyle() const {
    return QStringLiteral(R"(
        QWidget { background: %1; color: %2; }
        QLabel[detail="true"] { color: %3; }
        QFrame[separator="true"] { background: %4; }
        QListWidget, QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QKeySequenceEdit {
            background: %5; border: 1px solid %6; border-radius: 2px; padding: 5px;
        }
        QKeySequenceEdit QLineEdit { font-family: "%10"; }
        QListWidget::item { padding: 8px; }
        QListWidget::item:selected, QComboBox QAbstractItemView::item:selected { background: %7; color: %2; }
        QListWidget::item:hover, QPushButton:hover { background: %8; }
        QPushButton, QToolButton {
            background: %5; color: %2; border: 1px solid %6; border-radius: 2px; padding: 6px 12px;
        }
        QPushButton[primary="true"] { background: %2; color: %1; }
        QPushButton:disabled { color: %3; }
        QPushButton:focus, QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
            border-color: %9;
        }
        QScrollArea { border: none; }
    )").arg(settings.name(), text.name(), muted.name(), separator.name(), secondary.name(),
            outline.name(), selected.name(), hover.name(), accent.name(),
            QString(monospace).remove('"').remove(';').remove('{').remove('}').remove('\\'));
}

void ShellTheme::frame(QPainter& painter, QRectF bounds) const {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(menu);
    painter.setPen(outline);
    painter.drawRoundedRect(bounds.adjusted(.5, .5, -.5, -.5), ShellMetrics::radius, ShellMetrics::radius);
}

void ShellTheme::control(QPainter& painter, QRectF bounds, qreal hoverLevel, bool active) const {
    if (!active && hoverLevel <= 0) return;
    painter.setPen(Qt::NoPen);
    if (active) {
        painter.setBrush(selected);
        painter.drawRoundedRect(bounds, ShellMetrics::controlRadius, ShellMetrics::controlRadius);
    }
    if (hoverLevel > 0) {
        auto color = hover;
        color.setAlphaF(hoverLevel * (active ? .45 : 1.));
        painter.setBrush(color);
        painter.drawRoundedRect(bounds, ShellMetrics::controlRadius, ShellMetrics::controlRadius);
    }
}

HoverFeedback::HoverFeedback(bool enabled, std::function<void()> redraw)
    : enabled_(enabled), redraw_(std::move(redraw)) {
    animation_.setDuration(ShellMetrics::hoverDuration);
    animation_.setStartValue(0.);
    animation_.setEndValue(1.);
    animation_.setEasingCurve(QEasingCurve::OutQuad);
    QObject::connect(&animation_, &QVariantAnimation::valueChanged, &animation_, [this](const QVariant& value) {
        progress_ = value.toReal();
        redraw_();
    });
}

void HoverFeedback::setEnabled(bool enabled) {
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    animation_.stop();
    progress_ = 1.;
    redraw_();
}

void HoverFeedback::setTarget(QString target) {
    if (target == current_) return;
    animation_.stop();
    previousLevel_ = progress_;
    previous_ = std::move(current_);
    current_ = std::move(target);
    progress_ = enabled_ ? 0. : 1.;
    if (enabled_) animation_.start();
    redraw_();
}

qreal HoverFeedback::amount(const QString& target) const {
    if (target.isEmpty()) return 0.;
    if (target == current_) return progress_;
    return target == previous_ ? previousLevel_ * (1. - progress_) : 0.;
}

QImage ShellTheme::monochrome(QImage image) {
    image = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int gray = 88 + qGray(row[x]) * 127 / 255;
            row[x] = qRgba(gray, gray, gray, qAlpha(row[x]));
        }
    }
    return image;
}

}  // namespace silenwm
