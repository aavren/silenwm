#pragma once

#include "silenwm/shell/layer_window.hpp"
#include "silenwm/shell/theme.hpp"

#include <QObject>
#include <QRect>
#include <QVector>

namespace silenwm {

class ShellMenu {
public:
    struct Row {
        QString label;
        QString detail{};
        std::function<void()> action{};
        int level = -1;
        std::function<void(int)> setLevel{};
        bool closeOnClick = true;
    };

    explicit ShellMenu(const ShellTheme& theme);
    bool open(QString output, int top, int side, bool left, QVector<Row> rows);
    void setRows(QVector<Row> rows);
    void select(int row);
    void requestPassword(QString title, std::function<void(QString)> submit, std::function<void()> cancel);
    void close();
    void dismiss();
    bool visible() const { return bool(window_); }

private:
    void paint(QPainter& painter, QSize size);
    void activate();
    void key(uint32_t key, const QString& text = {}, bool ctrl = false);
    void clearPassword();
    void hover(QPointF point);
    void drag(QPointF point, bool released);

    const ShellTheme& theme_;
    QObject lifetime_;
    std::unique_ptr<LayerWindow> window_;
    HoverFeedback hoverFeedback_;
    QVector<Row> rows_;
    QRect items_;
    int selected_ = 0;
    int first_ = 0;
    int visibleRows_ = 1;
    int dragging_ = -1;
    unsigned generation_ = 0;
    QString password_;
    std::function<void(QString)> submitPassword_;
};

} // namespace silenwm
