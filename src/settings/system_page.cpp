#include "silenwm/settings/system_page.hpp"
#include "silenwm/common/config.hpp"
#include <QFormLayout>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>

namespace silenwm {

SystemPage::SystemPage(QWidget* parent)
    : SettingsPage(parent) {
    auto* layout = new QFormLayout(this);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Startup notify
    startup_notify_ = new QCheckBox();
    layout->addRow("Startup Notify:", startup_notify_);

    // XWayland
    xwayland_ = new QCheckBox();
    layout->addRow("Enable XWayland:", xwayland_);

    // Config file path
    config_path_ = new QLineEdit();
    config_path_->setReadOnly(true);
    auto* config_layout = new QHBoxLayout();
    config_layout->addWidget(config_path_);
    auto* browse_btn = new QPushButton("Browse...");
    connect(browse_btn, &QPushButton::clicked, [this]() {
        QString path = QFileDialog::getOpenFileName(this, "Config File", "", "TOML Files (*.toml)");
        if (!path.isEmpty()) {
            config_path_->setText(path);
        }
    });
    config_layout->addWidget(browse_btn);
    auto* reload_btn = new QPushButton("Reload");
    connect(reload_btn, &QPushButton::clicked, [this]() {
        emit config_reload_requested();
    });
    config_layout->addWidget(reload_btn);
    layout->addRow("Config File:", config_layout);

    // Log level
    log_level_ = new QComboBox();
    log_level_->addItem("Trace", "trace");
    log_level_->addItem("Debug", "debug");
    log_level_->addItem("Info", "info");
    log_level_->addItem("Warning", "warning");
    log_level_->addItem("Error", "error");
    log_level_->addItem("Critical", "critical");
    layout->addRow("Log Level:", log_level_);

    // Log to file
    log_to_file_ = new QCheckBox();
    layout->addRow("Log to File:", log_to_file_);

    // Auto update check
    auto_update_ = new QCheckBox();
    layout->addRow("Auto Update Check:", auto_update_);

    // About
    about_btn_ = new QPushButton("About SilenWM");
    connect(about_btn_, &QPushButton::clicked, [this]() {
        QMessageBox::about(this, "About SilenWM",
            "SilenWM - A Wayland Compositor\n"
            "Version 0.1.0\n\n"
            "Built with wlroots, Qt6, and C++23");
    });
    layout->addRow("", about_btn_);

    setLayout(layout);
}

void SystemPage::load_config(const Config& config) {
    const auto& sys = config.system;
    startup_notify_->setChecked(sys.startup_notify);
    xwayland_->setChecked(sys.xwayland);
    config_path_->setText(QString::fromStdString(sys.config_path));
    log_level_->setCurrentIndex(log_level_->findData(QString::fromStdString(sys.log_level)));
    log_to_file_->setChecked(sys.log_to_file);
    auto_update_->setChecked(sys.auto_update);
}

void SystemPage::save_config(Config& config) {
    auto& sys = config.system;
    sys.startup_notify = startup_notify_->isChecked();
    sys.xwayland = xwayland_->isChecked();
    sys.config_path = config_path_->text().toStdString();
    sys.log_level = log_level_->currentData().toString().toStdString();
    sys.log_to_file = log_to_file_->isChecked();
    sys.auto_update = auto_update_->isChecked();
}

QString SystemPage::page_name() const {
    return "System";
}

QIcon SystemPage::page_icon() const {
    return QIcon::fromTheme("preferences-system");
}

}  // namespace silenwm