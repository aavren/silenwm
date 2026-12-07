#include "silenwm/settings/settings_window.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QScreen>

namespace silenwm {

class SettingsApplication : public QApplication {
    Q_OBJECT

public:
    SettingsApplication(int& argc, char** argv)
        : QApplication(argc, argv) {
        setApplicationName("silen-settings");
        setApplicationVersion("0.1.0");
        setOrganizationName("Silen Linux");
        setAttribute(Qt::AA_EnableHighDpiScaling);
        setAttribute(Qt::AA_UseHighDpiPixmaps);
    }
};

}  // namespace silenwm

int main(int argc, char* argv[]) {
    silenwm::init_logging(silenwm::LogLevel::Info);

    silenwm::SettingsApplication app(argc, argv);

    QCommandLineParser parser;
    parser.setApplicationDescription("SilenWM Settings - COSMIC-inspired settings application");
    parser.addHelpOption();
    parser.addVersionOption();

    parser.process(app);

    auto window = std::make_unique<silenwm::SettingsWindow>();
    window->show();

    return app.exec();
}

#include "main.moc"