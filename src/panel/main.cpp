#include "background.hpp"
#include "notifications.hpp"
#include "silenwm/shell/ipc_client.hpp"
#include "silenwm/panel/dock.hpp"
#include "silenwm/panel/panel.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/common/settings.hpp"

#include "silenwm/shell/applications.hpp"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>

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
    if (parser.isSet(configOption)) {
        if (!manager.load_from(parser.value(configOption).toStdString())) return 1;
    } else {
        // A running compositor can still supply its accepted settings after a malformed external edit.
        manager.load();
    }
    auto previous = manager.get();
    auto current = previous;
    const auto socket = parser.value(socketOption);
    const auto output = parser.value(outputOption);
    std::unique_ptr<silenwm::Panel> panel;
    std::map<QString, std::unique_ptr<silenwm::Panel>> outputPanels;
    QString panelTarget;
    std::unique_ptr<silenwm::Dock> dock;
    std::map<QString, std::unique_ptr<silenwm::Dock>> outputDocks;
    qint64 screenshotSerial = -1;
    silenwm::Background background;
    silenwm::Notifications notifications(manager.get());
    const auto appearance = [](silenwm::AppearanceConfig config) {
        config.wallpaper.clear();
        config.output_wallpapers.clear();
        config.wallpaper_mode.clear();
        return config;
    };
    const auto configure = [&](bool first) {
        const auto& config = current;
        const bool theme = first || appearance(config.appearance) != appearance(previous.appearance) ||
            config.animations.shell != previous.animations.shell;
        const bool bar = first || config.panel != previous.panel;
        if (first || config.appearance.icon_theme != previous.appearance.icon_theme) {
            const auto icon = QString::fromStdString(config.appearance.icon_theme);
            QIcon::setThemeName(icon);
            if (icon.isEmpty()) silenwm::Applications::initializeIconTheme();
        }
        if (bar) {
            panel.reset();
            outputPanels.clear();
            // One bar per display unless a single display was chosen; those are created from the IPC state.
            if (config.panel.visible && (!config.panel.all_outputs || !output.isEmpty())) {
                panelTarget = output.isEmpty() ? QString::fromStdString(config.panel.output) : output;
                panel = std::make_unique<silenwm::Panel>(config, socket, panelTarget);
                if (!panel->start()) return false;
            }
        }
        if (theme) {
            if (panel) panel->retune(config);
            for (auto& [name, local] : outputPanels) local->retune(config);
        }
        if (bar || config.dock != previous.dock) {
            dock.reset();
            outputDocks.clear();
            if (config.dock.visible && (!config.dock.all_outputs || !output.isEmpty())) {
                dock = std::make_unique<silenwm::Dock>(config, socket, output);
                if (!dock->start()) return false;
            }
        }
        if (theme) {
            if (dock) dock->retune(config);
            for (auto& [name, local] : outputDocks) local->retune(config);
        }
        if (theme || config.notifications != previous.notifications) notifications.update(config);
        previous = config;
        return true;
    };
    if (!configure(true)) return 1;
    QJsonObject settings;
    std::map<QString, std::unique_ptr<silenwm::LayerWindow>> identifiers;
    silenwm::IpcClient connection(socket, [&](const QJsonObject& state) {
        const auto next = state.value("settings").toObject();
        if (!next.isEmpty() && settings != next) {
            const auto payload = QJsonDocument(next).toJson(QJsonDocument::Compact);
            Json::Value snapshot;
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            if (reader->parse(payload.constData(), payload.constData() + payload.size(), &snapshot, nullptr) &&
                silenwm::decode_settings_snapshot(snapshot, current)) {
                if (!configure(false)) {
                    app.exit(1);
                    return;
                }
                settings = next;
            }
        }
        const auto outputs = state.value("outputs").toArray();
        background.update(current.appearance, outputs);
        const auto& config = current;
        QStringList outputNames;
        for (const auto& item : outputs) outputNames.append(item.toObject().value("name").toString());
        if (config.panel.visible && output.isEmpty()) {
            if (config.panel.all_outputs) {
                std::erase_if(outputPanels, [&outputNames](const auto& entry) { return !outputNames.contains(entry.first); });
                for (const auto& name : outputNames) {
                    if (outputPanels.contains(name)) continue;
                    auto local = std::make_unique<silenwm::Panel>(config, socket, name);
                    if (local->start()) outputPanels.emplace(name, std::move(local));
                }
            } else {
                // Follow the chosen display as it is connected or removed; otherwise use the default one.
                const auto chosen = QString::fromStdString(config.panel.output);
                const auto wanted = outputNames.contains(chosen) ? chosen : QString();
                if (panel && wanted != panelTarget) {
                    panel.reset();
                    panel = std::make_unique<silenwm::Panel>(config, socket, wanted);
                    if (!panel->start()) {
                        app.exit(1);
                        return;
                    }
                    panelTarget = wanted;
                }
            }
        }
        if (config.dock.visible && config.dock.all_outputs && output.isEmpty()) {
            const auto& names = outputNames;
            std::erase_if(outputDocks, [&names](const auto& entry) { return !names.contains(entry.first); });
            for (const auto& name : names) {
                if (outputDocks.contains(name)) continue;
                auto local = std::make_unique<silenwm::Dock>(config, socket, name);
                if (local->start()) outputDocks.emplace(name, std::move(local));
            }
        }
        const auto screenshot = state.value("screenshot_serial").toInteger();
        if (screenshot != screenshotSerial) {
            if (screenshotSerial >= 0 && screenshot > screenshotSerial) {
                if (config.screenshots.notification) notifications.Notify(
                    "SilenWM", 0, {}, "Screenshot captured", {}, {}, {}, -1);
                if (config.screenshots.sound) {
                    const auto player = QStandardPaths::findExecutable("canberra-gtk-play");
                    if (!player.isEmpty()) QProcess::startDetached(player, {"--id", "camera-shutter"});
                }
            }
            screenshotSerial = screenshot;
        }
        if (!state.value("identify_outputs").toBool()) {
            identifiers.clear();
        } else {
            QStringList names;
            for (const auto& output : outputs) names.append(output.toObject().value("name").toString());
            std::erase_if(identifiers, [&names](const auto& entry) { return !names.contains(entry.first); });
            for (const auto& name : names) {
                if (identifiers.contains(name)) continue;
                auto badge = std::make_unique<silenwm::LayerWindow>(
                    silenwm::LayerWindow::Options{silenwm::LayerWindow::Role::Identify, Qt::TopEdge, 0, name, {200, 80}},
                    silenwm::LayerWindow::Callbacks{[name, &current](QPainter& painter, QSize size) {
                        const silenwm::ShellTheme theme(current.appearance, false);
                        const QRect rect(QPoint(), size);
                        theme.frame(painter, rect);
                        auto font = theme.font(silenwm::ShellTheme::Text::Result);
                        font.setPixelSize(28);
                        painter.setFont(font);
                        painter.setPen(theme.text);
                        painter.drawText(rect, Qt::AlignCenter, name);
                    }, {}, {}, {}, {}, {}, [] {}});
                if (badge->start()) identifiers.emplace(name, std::move(badge));
            }
        }
    });
    connection.start();
    return app.exec();
}
