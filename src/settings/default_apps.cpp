#include <gio/gio.h>

#include "window.hpp"
#include "silenwm/common/terminal.hpp"

#include <QComboBox>
#include <QFutureWatcher>
#include <QLabel>
#include <QSignalBlocker>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

namespace silenwm {
namespace {

struct Role {
    const char* name;
    const char* description;
    const char* type;
    const char* alternate = nullptr;
};

constexpr Role roles[]{
    {"Web browser", "HTTP and HTTPS links", "x-scheme-handler/https", "x-scheme-handler/http"},
    {"Email", "Mail links", "x-scheme-handler/mailto"},
    {"File manager", "Open folders", "inode/directory"},
    {"Text editor", "Plain text files", "text/plain"},
    {"PDF viewer", "PDF documents", "application/pdf"},
    {"Image viewer", "PNG images", "image/png"},
    {"Music player", "MP3 audio files", "audio/mpeg"},
    {"Video player", "MP4 video files", "video/mp4"},
};

struct HandlerChoices {
    QList<QPair<QString, QString>> entries;
    QString current;
    bool mixed = false;
};

struct AppList {
    GList* values;
    ~AppList() { g_list_free_full(values, g_object_unref); }
    GAppInfo* find(const QByteArray& id) const {
        for (auto* item = values; item; item = item->next)
            if (id == g_app_info_get_id(G_APP_INFO(item->data))) return G_APP_INFO(item->data);
        return nullptr;
    }
};

QString currentHandler(const char* type) {
    std::unique_ptr<GAppInfo, decltype(&g_object_unref)> app(g_app_info_get_default_for_type(type, false), g_object_unref);
    return app ? QString::fromUtf8(g_app_info_get_id(app.get())) : QString{};
}

HandlerChoices handlers(Role role) {
    HandlerChoices result;
    result.current = currentHandler(role.type);
    result.mixed = role.alternate && result.current != currentHandler(role.alternate);
    const AppList apps{g_app_info_get_all_for_type(role.type)};
    const AppList alternate{role.alternate ? g_app_info_get_all_for_type(role.alternate) : nullptr};
    for (auto* item = apps.values; item; item = item->next) {
        auto* app = G_APP_INFO(item->data);
        const auto* id = g_app_info_get_id(app);
        if (!id || (role.alternate && !alternate.find(id))) continue;
        if (!g_app_info_should_show(app) && result.current != QString::fromUtf8(id)) continue;
        result.entries.append({QString::fromUtf8(g_app_info_get_display_name(app)), QString::fromUtf8(id)});
    }
    std::ranges::sort(result.entries, [](const auto& a, const auto& b) {
        return QString::localeAwareCompare(a.first, b.first) < 0;
    });
    return result;
}

QString setDefault(Role role, const QByteArray& id) {
    const AppList apps{g_app_info_get_all_for_type(role.type)};
    auto* app = apps.find(id);
    const AppList alternate{role.alternate ? g_app_info_get_all_for_type(role.alternate) : nullptr};
    if (!app || (role.alternate && !alternate.find(id))) return QStringLiteral("The selected application is unavailable.");

    const auto previous = currentHandler(role.type).toUtf8();
    GError* error = nullptr;
    if (!g_app_info_set_as_default_for_type(app, role.type, &error)) {
        const auto message = QString::fromUtf8(error->message);
        g_error_free(error);
        return message;
    }
    if (!role.alternate || g_app_info_set_as_default_for_type(app, role.alternate, &error)) return {};
    if (!previous.isEmpty()) {
        if (auto* prior = apps.find(previous)) g_app_info_set_as_default_for_type(prior, role.type, nullptr);
    }
    const auto message = QString::fromUtf8(error->message);
    g_error_free(error);
    return message;
}

QString fromView(std::string_view value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

} // namespace

void SettingsWindow::defaultApps() {
    auto* terminal = new QComboBox(content_);
    row("Terminal", "Used for the terminal shortcut. Automatic opens an installed emulator.", terminal);
    bind("keybindings", "terminal_command", [this, terminal](const QJsonValue& field) {
        const QSignalBlocker blocker(terminal);
        terminal->clear();
        terminal->addItem("Automatic", "auto");
        for (const auto& app : terminals) {
            if ((!app.needs_xwayland || state_.value("xwayland").toBool()) &&
                !terminal_executable(app.executable).empty())
                terminal->addItem(fromView(app.name), fromView(app.executable));
        }
        const auto current = field.toString("auto");
        auto index = terminal->findData(current.isEmpty() ? QStringLiteral("auto") : current);
        if (index < 0) {
            const bool installed = !terminal_executable(current.toStdString()).empty();
            terminal->addItem(installed || !valid_terminal_preference(current.toStdString())
                ? QStringLiteral("Configured in TOML") : QStringLiteral("Unavailable · automatic fallback"), current);
            index = terminal->count() - 1;
        }
        terminal->setCurrentIndex(index);
        terminal->setEnabled(field.isString());
    });
    connect(terminal, &QComboBox::activated, this, [this, terminal] {
        const auto preference = terminal->currentData().toString();
        if (valid_terminal_preference(preference.toStdString()))
            change("keybindings", "terminal_command", preference);
    });

    QList<QComboBox*> controls;
    const auto fill = [](QComboBox* control, const HandlerChoices& choices) {
        const QSignalBlocker blocker(control);
        control->clear();
        for (const auto& [name, id] : choices.entries) control->addItem(name, id);
        auto index = choices.mixed ? -1 : control->findData(choices.current);
        if (index < 0) {
            control->insertItem(0, choices.mixed ? QStringLiteral("Different defaults") :
                choices.current.isEmpty() ? QStringLiteral("No default") : choices.current);
            index = 0;
        }
        control->setCurrentIndex(index);
        control->setEnabled(!choices.entries.isEmpty());
    };
    for (const auto role : roles) {
        auto* control = new QComboBox(content_);
        control->addItem("Loading…");
        control->setEnabled(false);
        row(QString::fromUtf8(role.name), QString::fromUtf8(role.description), control);
        controls.append(control);
        connect(control, &QComboBox::activated, this, [this, control, role, fill] {
            const auto id = control->currentData().toString().toUtf8();
            if (id.isEmpty()) return;
            control->setEnabled(false);
            using Result = std::pair<HandlerChoices, QString>;
            auto* watcher = new QFutureWatcher<Result>(control);
            connect(watcher, &QFutureWatcher<Result>::finished, control, [this, watcher, control, fill] {
                const auto [choices, error] = watcher->result();
                fill(control, choices);
                status(error);
                watcher->deleteLater();
            });
            watcher->setFuture(QtConcurrent::run([role, id] {
                const auto error = setDefault(role, id);
                return Result{handlers(role), error};
            }));
        });
    }
    auto* watcher = new QFutureWatcher<QList<HandlerChoices>>(content_);
    connect(watcher, &QFutureWatcher<QList<HandlerChoices>>::finished, content_, [watcher, controls, fill] {
        const auto choices = watcher->result();
        for (qsizetype i = 0; i < controls.size(); ++i) fill(controls[i], choices[i]);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([] {
        QList<HandlerChoices> choices;
        for (auto role : roles) choices.append(handlers(role));
        return choices;
    }));
}

} // namespace silenwm
