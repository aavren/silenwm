#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QImage>
#include <QSize>
#include <QVariantAnimation>

#include <functional>

class QPainter;

namespace silenwm {

struct AppearanceConfig;

namespace ShellMetrics {
inline constexpr int hairline = 1;
inline constexpr int tooltipDelay = 420;
inline constexpr int hoverDuration = 80;
inline constexpr int overlayDuration = 120;
inline constexpr int controlRadius = 2;
inline constexpr int icon = 15;

namespace Panel {
inline constexpr int padding = 7;
inline constexpr int verticalPadding = 3;
inline constexpr int sectionGap = 7;
inline constexpr int workspaceGap = 3;
inline constexpr int workspace = 25;
inline constexpr int status = 27;
inline constexpr int trayItem = 24;
inline constexpr int tooltipPadding = 9;
inline constexpr int tooltipHeight = 24;
inline constexpr int tooltipGap = 5;
}

namespace Launcher {
inline constexpr int width = 720;
inline constexpr int maxRows = 7;
inline constexpr int screenMargin = 10;
inline constexpr int icon = 28;
inline constexpr int edge = 12;
inline constexpr int search = 52;
inline constexpr int row = 46;
inline constexpr int listGap = 8;
inline constexpr int rowInset = 12;
inline constexpr int searchIcon = 16;
inline constexpr int footer = 34;
inline constexpr int errorLine = 24;
inline constexpr QSize preferredSize{width, 2 * edge + search + listGap + maxRows * row + footer + errorLine};

QSize fit(QSize output);
QSize contentSize(int resultCount, bool error = false);
}
namespace Dock {
inline constexpr int width = 52;
inline constexpr int item = 44;
inline constexpr int icon = 28;
inline constexpr int padding = 4;
inline constexpr int separator = 8;
inline constexpr int handle = 4;
inline constexpr int hideDelay = 350;
}
namespace Menu {
inline constexpr int width = 300;
inline constexpr int padding = 9;
inline constexpr int row = 34;
inline constexpr int gap = 5;
}
inline constexpr int radius = 3;
}  // namespace ShellMetrics

struct ShellTheme {
    enum class Text { Caption, Controls, Body, Search, Result, Clock };

    explicit ShellTheme(const AppearanceConfig& config, bool animate = true);

    QColor background;
    QColor surface;
    QColor panel;
    QColor dock;
    QColor settings;
    QColor secondary{"#111214"};
    QColor menu{"#17191B"};
    QColor hover{"#202225"};
    QColor selected{"#292C30"};
    QColor separator{"#242629"};
    QColor tertiary{"#73767B"};
    QColor outline;
    QColor focus;
    QColor accent;
    QColor text;
    QColor muted;
    bool animate;
    QString fontFamily;
    QString monospace;
    int fontSize;

    QFont font(Text role) const;
    QString widgetStyle() const;
    static QIcon logo();
    static QImage monochrome(QImage image);
    void frame(QPainter& painter, QRectF bounds) const;
    void control(QPainter& painter, QRectF bounds, qreal hoverLevel, bool selected = false) const;
};

class HoverFeedback {
public:
    HoverFeedback(bool enabled, std::function<void()> redraw);
    void setTarget(QString target);
    void setEnabled(bool enabled);
    qreal amount(const QString& target) const;

private:
    bool enabled_;
    std::function<void()> redraw_;
    QVariantAnimation animation_;
    QString current_, previous_;
    qreal progress_ = 1;
    qreal previousLevel_ = 0;
};

}  // namespace silenwm
