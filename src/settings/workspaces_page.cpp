#include "silenwm/settings/workspaces_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QHBoxLayout>
#include <QLabel>

namespace silenwm {

WorkspacesPage::WorkspacesPage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Workspace count
    workspace_count_ = new QSpinBox();
    workspace_count_->setRange(1, 20);
    layout->addRow("Workspace Count:", workspace_count_);

    // Per monitor workspaces
    per_monitor_ = new QCheckBox();
    layout->addRow("Per Monitor Workspaces:", per_monitor_);

    // Workspace names
    workspace_names_list_ = new QListWidget();
    workspace_names_list_->setMaximumHeight(200);
    layout->addRow("Workspace Names:", workspace_names_list_);

    auto* name_buttons = new QHBoxLayout();
    add_name_btn_ = new QPushButton("Add");
    remove_name_btn_ = new QPushButton("Remove");
    name_buttons->addWidget(add_name_btn_);
    name_buttons->addWidget(remove_name_btn_);
    layout->addRow("", name_buttons);

    connect(add_name_btn_, &QPushButton::clicked, [this]() {
        workspace_names_list_->addItem("Workspace " + QString::number(workspace_names_list_->count() + 1));
    });

    connect(remove_name_btn_, &QPushButton::clicked, [this]() {
        auto* item = workspace_names_list_->currentItem();
        if (item) {
            delete item;
        }
    });

    // Default layout
    default_layout_ = new QComboBox();
    default_layout_->addItem("Master Stack", "master_stack");
    default_layout_->addItem("Grid", "grid");
    default_layout_->addItem("Spiral", "spiral");
    default_layout_->addItem("Dwindle", "dwindle");
    default_layout_->addItem("Monocle", "monocle");
    layout->addRow("Default Layout:", default_layout_);

    // Gaps
    gaps_ = new QSpinBox();
    gaps_->setRange(0, 50);
    gaps_->setSuffix(" px");
    layout->addRow("Gaps:", gaps_);

    setLayout(layout);
}

void WorkspacesPage::load_config(const Config& config) {
    const auto& ws = config.workspace;
    workspace_count_->setValue(ws.count);
    per_monitor_->setChecked(ws.per_monitor);
    default_layout_->setCurrentIndex(default_layout_->findData(QString::fromStdString(ws.default_layout)));
    gaps_->setValue(ws.gaps);

    workspace_names_list_->clear();
    for (const auto& name : ws.names) {
        workspace_names_list_->addItem(QString::fromStdString(name));
    }
}

void WorkspacesPage::save_config(Config& config) {
    auto& ws = config.workspace;
    ws.count = workspace_count_->value();
    ws.per_monitor = per_monitor_->isChecked();
    ws.default_layout = default_layout_->currentData().toString().toStdString();
    ws.gaps = gaps_->value();

    ws.names.clear();
    for (int i = 0; i < workspace_names_list_->count(); ++i) {
        ws.names.push_back(workspace_names_list_->item(i)->text().toStdString());
    }
}

QString WorkspacesPage::page_name() const {
    return "Workspaces";
}

QIcon WorkspacesPage::page_icon() const {
    return QIcon::fromTheme("view-grid");
}

}  // namespace silenwm