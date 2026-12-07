#include "silenwm/panel/panel.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/common/string_utils.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QStandardPaths>
#include <QScreen>

namespace silenwm {

class PanelApplication : public QApplication {
    Q_OBJECT

public:
    PanelApplication(int& argc, char** argv)
        : QApplication(argc, argv) {
        setApplicationName("silen-panel");
        setApplicationVersion("0.1.0");
        setOrganizationName("Silen Linux");
        setAttribute(Qt::AA_EnableHighDpiScaling);
        setAttribute(Qt::AA_UseHighDpiPixmaps);
    }
};

}  // namespace silenwm

int main(int argc, char* argv[]) {
    silenwm::init_logging(silenwm::LogLevel::Info);

    silenwm::PanelApplication app(argc, argv);

    QCommandLineParser parser;
    parser.setApplicationDescription("SilenWM Panel - COSMIC-inspired taskbar");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption config_option({"c", "config"}, "Configuration file", "path");
    parser.addOption(config_option);

    QCommandLineOption position_option({"p", "position"}, "Panel position (top, bottom, left, right)", "pos", "top");
    parser.addOption(position_option);

    QCommandLineOption height_option({"H", "height"}, "Panel height in pixels", "height", "32");
    parser.addOption(height_option);

    parser.process(app);

    // Load configuration
    silenwm::ConfigManager config_mgr;
    if (!config_mgr.load()) {
        LOG_WARN("Failed to load config, using defaults");
    }

    auto& config = config_mgr.get_mutable();

    // Override from command line
    if (parser.isSet(position_option)) {
        std::string pos = parser.value(position_option).toStdString();
        if (pos == "top") config.panel.position = silenwm::PanelConfig::Position::Top;
        else if (pos == "bottom") config.panel.position = silenwm::PanelConfig::Position::Bottom;
        else if (pos == "left") config.panel.position = silenwm::PanelConfig::Position::Left;
        else if (pos == "right") config.panel.position = silenwm::PanelConfig::Position::Right;
    }

    if (parser.isSet(height_option)) {
        config.panel.height = parser.value(height_option).toInt();
    }

    // Create panel
    auto panel = std::make_unique<silenwm::Panel>();
    panel->set_position(config.panel.position == silenwm::PanelConfig::Position::Top ? Qt::TopEdge :
                        config.panel.position == silenwm::PanelConfig::Position::Bottom ? Qt::BottomEdge :
                        config.panel.position == silenwm::PanelConfig::Position::Left ? Qt::LeftEdge : Qt::RightEdge);
    panel->set_height(config.panel.height);
    panel->set_visible(config.panel.visible);
    panel->set_auto_hide(config.panel.auto_hide);
    panel->show();

    return app.exec();
}

#include "main.moc"