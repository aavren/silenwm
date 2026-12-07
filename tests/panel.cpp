#include "silenwm/common/config.hpp"
#include "silenwm/panel/model.hpp"
#include "silenwm/shell/audio.hpp"
#include "silenwm/shell/theme.hpp"
#include "silenwm/shell/windows.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdlib>
#include <iostream>

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using silenwm::AudioGlyph;
    const auto stereo = QJsonDocument::fromJson(R"({"mute":false,"volume":{
        "front-left":{"value_percent":" 18%"}, "front-right":{"value_percent":"42%"}}})").object();
    check(silenwm::audioLevel(stereo) == silenwm::AudioLevel{30, false}, "stereo sink should average channels");
    check(silenwm::audioGlyph(silenwm::audioLevel(stereo)) == AudioGlyph::Low, "low output level used the wrong glyph");
    check(silenwm::audioGlyph(silenwm::AudioLevel{50, false}) == AudioGlyph::Medium, "medium glyph");
    check(silenwm::audioGlyph(silenwm::AudioLevel{85, false}) == AudioGlyph::High, "high glyph");
    check(silenwm::audioGlyph(silenwm::AudioLevel{0, false}) == AudioGlyph::Zero, "zero does not indicate mute");
    check(silenwm::audioGlyph(silenwm::AudioLevel{85, true}) == AudioGlyph::Muted, "real sink mute overrides volume");
    auto unknown = stereo;
    unknown.remove("mute");
    check(silenwm::audioGlyph(silenwm::audioLevel(unknown)) == AudioGlyph::Unavailable, "missing mute data is unavailable");
    const auto source = QJsonDocument::fromJson(R"({
        "outputs": [{"name": "left"}, {"name": "right", "focused": true}],
        "workspaces": [
            {"output": "left", "index": 0, "active": true},
            {"output": "right", "index": 0, "active": true},
            {"output": "right", "index": 1, "windows": 2},
            {"output": "right", "index": 2}
        ],
        "windows": [
            {"output": "right", "id": 13, "title": "  focused\n window  ", "focused": true},
            {"output": "right", "id": 15, "title": "another window"},
            {"output": "left", "id": 20, "title": "different output"}
        ]
    })").object();

    const auto state = silenwm::panelState(source, {}, false);
    check(state.output == QStringLiteral("right") && state.connected, "focused output fallback is wrong");
    check(state.workspaces.size() == 2 && state.workspaces[0].active && !state.workspaces[0].occupied &&
          state.workspaces[1].occupied && !state.workspaces[1].active, "workspace visibility is wrong");
    check(state.focusedTitle == QStringLiteral("focused window"), "focused window title is wrong");
    const auto windows = silenwm::runningWindows(source);
    check(windows.size() == 3 && windows.first().id == 13 && windows.first().focused &&
          windows.first().title == QStringLiteral("focused window"),
          "the shell should show the focused window first and normalize its title");
    check(silenwm::windowCommand(QStringLiteral("focus_window"), windows.back().id)
              .value(QStringLiteral("id")).toInteger() == 20,
          "the shell should send the actual compositor window ID");

    const auto all = silenwm::panelState(source, QStringLiteral("right"), true);
    check(all.workspaces.size() == 3 && !all.workspaces.back().occupied,
          "show-empty setting did not expose empty reachable workspaces");
    const auto other = silenwm::panelState(source, QStringLiteral("left"), false);
    check(other.workspaces.size() == 1 && other.focusedTitle.isEmpty(),
          "explicit output filtering ignored the panel's output");

    const auto disconnected = silenwm::panelState({}, {}, false);
    check(!disconnected.connected && disconnected.workspaces.isEmpty() && disconnected.focusedTitle.isEmpty(),
          "disconnected bar displayed stale state");
    check(silenwm::centeredClockWidth(1200, 320, 1040, 140) == 140,
          "asymmetric sections should leave the clock centered");
    check(silenwm::centeredClockWidth(320, 120, 213, 140) == 80,
          "narrow panel should clip symmetrically around the clock");
    check(silenwm::centeredClockWidth(200, 125, 116, 100) == 0,
          "clock could overlap the side sections");

    const silenwm::Config config;
    silenwm::ConfigManager sessionConfig;
    check(sessionConfig.get().startup.applications == std::vector<std::string>{"silen-panel"},
          "the full session should start the panel by default");
    const QTemporaryDir directory;
    QFile file(directory.filePath(QStringLiteral("config.toml")));
    check(directory.isValid() && file.open(QIODevice::WriteOnly), "could not create startup config fixture");
    file.write("[startup]\napplications = []\n[animations]\nshell = false\n"
               "[dock]\nvisible = false\nauto_hide = true\npinned_apps = [\"org.example.Pin.desktop\"]\n");
    file.close();
    check(sessionConfig.load_from(file.fileName().toStdString()) &&
          sessionConfig.get().startup.applications.empty(), "an explicit startup list should replace defaults");
    check(!sessionConfig.get().dock.visible && sessionConfig.get().dock.auto_hide &&
          sessionConfig.get().dock.pinned_apps == std::vector<std::string>{"org.example.Pin.desktop"},
          "dock configuration did not retain visibility, auto-hide, and pins");
    check(!sessionConfig.get().animations.shell, "shell animations must support a separate opt-out");

    const QJsonObject running{{"windows", QJsonArray{
        QJsonObject{{"id", 1}, {"app_id", "org.example.App"}, {"manageable", true}, {"focused", true}},
        QJsonObject{{"id", 2}, {"app_id", "nocturne-launcher"}, {"manageable", false}},
        QJsonObject{{"id", 3}, {"app_id", "legacy-app"}}
    }}};
    const auto dockWindows = silenwm::runningWindows(running);
    check(dockWindows.size() == 2 && dockWindows.front().id == 1, "exclude shell windows and keep focused tasks first");
    check(silenwm::runningWindows({}).isEmpty(), "empty state has no dock tasks");

    check(config.panel.position == silenwm::PanelConfig::Position::Top && config.panel.height == 28,
          "top bar defaults are wrong");
    check(config.layout.inner_gap == 6 && config.layout.outer_gap == 6 &&
          config.appearance.border_width == 2 && !config.animations.enabled,
          "window management defaults are wrong");
    const silenwm::ShellTheme theme(config.appearance);
    check(theme.background == QColor("#08090A") && theme.surface == QColor("#0B0C0D") &&
          theme.menu == QColor("#17191B") && theme.accent == QColor("#A6ACB4"),
          "default shell palette is wrong");
    QImage pixel(1, 1, QImage::Format_ARGB32);
    pixel.fill(QColor(48, 132, 200, 127));
    const auto gray = silenwm::ShellTheme::monochrome(pixel).pixelColor(0, 0);
    check(gray.red() == gray.green() && gray.green() == gray.blue() && gray.alpha() == 127,
          "monochrome shell icons must keep alpha and drop color");
    int redraws = 0;
    silenwm::HoverFeedback noMotion(false, [&] { ++redraws; });
    noMotion.setTarget(QStringLiteral("first"));
    noMotion.setTarget(QStringLiteral("second"));
    noMotion.setTarget(QStringLiteral("second"));
    check(redraws == 2 && noMotion.amount(QStringLiteral("first")) == 0 &&
          noMotion.amount(QStringLiteral("second")) == 1, "disabled hover motion should apply changes once");
    QEventLoop animationLoop;
    const auto target = QStringLiteral("animated");
    silenwm::HoverFeedback motion(true, [&] {
        ++redraws;
        if (redraws > 3) animationLoop.quit();
    });
    motion.setTarget(target);
    check(motion.amount(target) == 0, "animated hover should begin from the previous appearance");
    QTimer::singleShot(500, &animationLoop, &QEventLoop::quit);
    animationLoop.exec();
    check(motion.amount(target) > 0, "animated hover did not progress");

    using namespace silenwm::ShellMetrics::Launcher;
    check(fit({1920, 1080}) == preferredSize, "launcher default size should fit a large output");
    check(fit({360, 280}) == QSize(288, 232), "launcher did not retain margins on a small output");
    check(contentSize(1).height() < contentSize(4).height() &&
          contentSize(20, true) == preferredSize, "launcher should shrink to its results and cap its height");
}
