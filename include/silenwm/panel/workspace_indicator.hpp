#pragma once

#include <QWidget>
#include <QVector>
#include <QPushButton>

namespace silenwm {

class WorkspaceIndicator : public QWidget {
    Q_OBJECT

public:
    explicit WorkspaceIndicator(QWidget* parent = nullptr);

    void set_workspace_count(int count);
    void set_active_workspace(int index);
    void set_workspace_occupied(int index, bool occupied);
    void set_workspace_has_urgent(int index, bool urgent);

signals:
    void workspace_clicked(int index);

private:
    void setup_ui();
    QVector<QPushButton*> workspace_buttons_;
    int active_index_ = 0;
    int workspace_count_ = 9;
};

}  // namespace silenwm