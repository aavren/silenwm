#include "background.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/panel/dock.hpp"
#include "silenwm/panel/panel.hpp"
#include "silenwm/common/logging.hpp"

#include "silenwm/shell/applications.hpp"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QJsonArray>

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("silen-panel"));
    silenwm::Applications::initializeIconTheme();
    silenwm::init_logging(silenwm::LogLevel::Info);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("SilenWM desktop panel"));
    parser.addHelpOption();
    const QCommandLineOption configOption({QStringLiteral("c"), QStringLiteral("config")},
        QStringLiteral("Configuration file"), QStringLiteral("path"));
    const QCommandLineOption socketOption(QStringLiteral("socket"), QStringLiteral("SilenWM IPC socket"),
                                          QStringLiteral("path"));
    const QCommandLineOption outputOption(QStringLiteral("output"), QStringLiteral("Wayland output name"),
                                          QStringLiteral("name"));
    parser.addOptions({configOption, socketOption, outputOption});
    parser.process(app);
    silenwm::ConfigManager manager;
    if (!(parser.isSet(configOption) ? manager.load_from(parser.value(configOption).toStdString())
                                    : manager.load())) {
        return 1;
    }
    auto previous = manager.get();
    const auto socket = parser.value(socketOption);
    const auto output = parser.value(outputOption);
    std::unique_ptr<silenwm::Panel> panel;
    std::unique_ptr<silenwm::Dock> dock;
    silenwm::Background background;
    const auto appearance = [](silenwm::AppearanceConfig config) {
        config.wallpaper.clear();
        config.output_wallpapers.clear();
        config.wallpaper_mode.clear();
        return config;
    };
    const auto configure = [&](bool first) {
        const auto& config = manager.get();
        const bool theme = first || appearance(config.appearance) != appearance(previous.appearance) ||
            config.animations.shell != previous.animations.shell;
        const bool bar = first || config.panel != previous.panel;
        if (theme || bar) {
            panel.reset();
            if (config.panel.visible) {
                panel = std::make_unique<silenwm::Panel>(config, socket, output);
                if (!panel->start()) return false;
            }
        }
        if (theme || bar || config.dock != previous.dock) {
            dock.reset();
            if (config.dock.visible) {
                dock = std::make_unique<silenwm::Dock>(config, socket, output);
                if (!dock->start()) return false;
            }
        }
        previous = config;
        return true;
    };
    if (!configure(true)) return 1;
    QJsonObject settings;
    silenwm::IpcClient connection(socket, [&](const QJsonObject& state) {
        const auto next = state.value("settings").toObject();
        if (!next.isEmpty() && settings != next) {
            if (manager.reload() && !configure(false)) {
                app.exit(1);
                return;
            }
            settings = next;
        }
        background.update(manager.get().appearance, state.value("outputs").toArray());
    });
    connection.start();
    return app.exec();
}
