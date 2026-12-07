#pragma once

#include <QWidget>
#include <QHash>
#include <QPushButton>
#include <QJsonObject>

namespace silenwm {

struct WindowInfo {
    uint64_t id = 0;
    QString title;
    QString app_id;
    bool focused = false;
    bool floating = false;
    bool fullscreen = false;
    int workspace = -1;
    QIcon icon;
};

class TaskManager : public QWidget {
    Q_OBJECT

public:
    explicit TaskManager(QWidget* parent = nullptr);

    void add_window(const QJsonObject& window_data);
    void remove_window(uint64_t id);
    void focus_window(uint64_t id);
    void update_window_title(uint64_t id, const QString& title);
    void update_window_state(uint64_t id, const QJsonObject& state);

signals:
    void window_activated(uint64_t id);
    void window_closed(uint64_t id);

private:
    void setup_ui();
    QHash<uint64_t, WindowInfo> windows_;
    QHash<uint64_t, QPushButton*> window_buttons_;
    uint64_t focused_window_id_ = 0;
    QHBoxLayout* layout_ = nullptr;
};

}  // namespace silenwm