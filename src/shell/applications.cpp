#include "silenwm/shell/applications.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

namespace silenwm {
namespace {

QStringList flatpakData() {
    const auto user = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return {user + QStringLiteral("/flatpak/exports/share"),
            QStringLiteral("/var/lib/flatpak/exports/share")};
}

QStringList applicationPaths() {
    auto paths = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const auto& data : flatpakData()) paths.append(data + QStringLiteral("/applications"));
    paths.removeDuplicates();
    return paths;
}

QHash<QString, QString> readEntry(const QString& file) {
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QHash<QString, QString> values;
    bool main = false;
    while (!input.atEnd()) {
        const auto line = QString::fromUtf8(input.readLine()).trimmed();
        if (line.startsWith(u'[')) {
            if (main) break;
            main = line == QStringLiteral("[Desktop Entry]");
        } else if (main && !line.startsWith(u'#')) {
            const auto eq = line.indexOf(u'=');
            if (eq > 0) values.insert(line.left(eq), line.mid(eq + 1));
        }
    }
    return values;
}

QString unescape(const QString& value) {
    QString result;
    result.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        const auto ch = value.at(i);
        if (ch != u'\\' || i + 1 == value.size()) {
            result += ch;
            continue;
        }
        switch (const auto next = value.at(++i); next.unicode()) {
        case 's': result += u' '; break;
        case 'n': result += u'\n'; break;
        case 't': result += u'\t'; break;
        case 'r': result += u'\r'; break;
        case '\\': result += u'\\'; break;
        case ';': result += u';'; break;
        default: result += ch; result += next; break;
        }
    }
    return result;
}

QString localized(const QHash<QString, QString>& entry, const QString& key) {
    const auto locale = QLocale().name();
    for (const auto& candidate : {locale, locale.section(u'_', 0, 0)}) {
        const auto value = entry.value(key + u'[' + candidate + u']');
        if (!value.isEmpty()) return unescape(value);
    }
    return unescape(entry.value(key));
}

bool isVisible(const QHash<QString, QString>& entry, const QStringList& desktops) {
    if (entry.value(QStringLiteral("Type")) != QStringLiteral("Application") ||
        entry.value(QStringLiteral("Hidden")) == QStringLiteral("true") ||
        entry.value(QStringLiteral("NoDisplay")) == QStringLiteral("true")) return false;
    if (entry.value(QStringLiteral("Exec")).isEmpty() &&
        entry.value(QStringLiteral("DBusActivatable")) != QStringLiteral("true")) return false;
    const auto tryExec = unescape(entry.value(QStringLiteral("TryExec")));
    if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty()) return false;
    const auto only = entry.value(QStringLiteral("OnlyShowIn")).split(u';', Qt::SkipEmptyParts);
    const auto never = entry.value(QStringLiteral("NotShowIn")).split(u';', Qt::SkipEmptyParts);
    return (only.isEmpty() || std::ranges::any_of(desktops, [&](const auto& d) {
        return only.contains(d);
    })) && std::ranges::none_of(desktops, [&](const auto& d) { return never.contains(d); });
}

int matchScore(const QString& term, const QString& text) {
    if (text.startsWith(term)) return text == term ? 120 : 100;
    if (text.contains(term)) return 80;
    qsizetype position = 0;
    int penalty = 0;
    for (const QChar ch : term) {
        const auto found = text.indexOf(ch, position);
        if (found < 0) return 0;
        penalty += static_cast<int>(std::min<qsizetype>(found - position, 8));
        position = found + 1;
    }
    return std::max(5, 65 - penalty);
}

}  // namespace

Applications::Applications()
    : Applications(applicationPaths()) {}

Applications::Applications(const QStringList& paths) {
    const auto desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP", "SilenWM")
                              .split(u':', Qt::SkipEmptyParts);
    QSet<QString> seen;
    for (const auto& path : paths) {
        QDir root(path);
        QDirIterator files(path, {QStringLiteral("*.desktop")}, QDir::Files,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const auto file = files.next();
            auto id = root.relativeFilePath(file).replace(u'/', u'-');
            if (seen.contains(id)) continue;
            const auto values = readEntry(file);
            if (values.isEmpty()) continue;
            seen.insert(id);
            if (!isVisible(values, desktops)) continue;
            const auto name = localized(values, QStringLiteral("Name"));
            if (name.isEmpty()) continue;
            auto description = localized(values, QStringLiteral("Comment"));
            if (description.isEmpty()) description = localized(values, QStringLiteral("GenericName"));
            const auto kind = values.contains(QStringLiteral("X-Flatpak")) ||
                file.contains(QStringLiteral("/flatpak/exports/share/applications/"))
                ? QStringLiteral("Flatpak") : values.value(QStringLiteral("Terminal")) == QStringLiteral("true")
                ? QStringLiteral("Terminal") : QString();
            entries_.append({id.chopped(8), file, name,
                unescape(values.value(QStringLiteral("Icon"))),
                std::move(description),
                localized(values, QStringLiteral("Keywords")),
                unescape(values.value(QStringLiteral("StartupWMClass"))), kind});
        }
    }
    std::ranges::sort(entries_, [](const auto& a, const auto& b) {
        const auto result = QString::localeAwareCompare(a.name, b.name);
        return result == 0 ? a.id < b.id : result < 0;
    });
}

QVector<int> Applications::search(const QString& query, const QHash<QString, int>& usage) const {
    const auto words = query.simplified().toCaseFolded().split(u' ', Qt::SkipEmptyParts);
    QVector<std::pair<int, int>> ranked;
    for (int i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_.at(i);
        const auto name = entry.name.toCaseFolded();
        const auto metadata = (entry.id + u' ' + entry.description + u' ' + entry.keywords).toCaseFolded();
        int relevance = 0;
        for (const auto& word : words) {
            const auto score = std::max(matchScore(word, name), matchScore(word, metadata) / 3);
            if (score == 0) {
                relevance = -1;
                break;
            }
            relevance += score;
        }
        if (relevance < 0) continue;
        ranked.append({i, relevance + std::clamp(usage.value(entry.id), 0, 20)});
    }
    std::ranges::stable_sort(ranked, [](const auto& left, const auto& right) { return left.second > right.second; });
    QVector<int> matches;
    matches.reserve(ranked.size());
    for (const auto& [index, score] : ranked) matches.append(index);
    return matches;
}

const ApplicationEntry* Applications::byId(const QString& value) const {
    auto id = value;
    if (id.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) id.chop(8);
    for (const auto& entry : entries_) {
        if (id.compare(entry.id, Qt::CaseInsensitive) == 0) return &entry;
    }
    return nullptr;
}

const ApplicationEntry* Applications::forWindow(const QString& appId) const {
    if (appId.isEmpty()) return nullptr;
    if (const auto* entry = byId(appId)) return entry;

    const ApplicationEntry* match = nullptr;
    for (const auto& entry : entries_) {
        if (appId.compare(entry.startupClass, Qt::CaseInsensitive) == 0) return &entry;
        if (appId.compare(entry.id.section(u'.', -1), Qt::CaseInsensitive) == 0) {
            if (match) return nullptr;
            match = &entry;
        }
    }
    return match;
}

void Applications::initializeIconTheme() {
    auto themes = QIcon::themeSearchPaths();
    themes.prepend(QDir::homePath() + QStringLiteral("/.icons"));
    auto fallbacks = QIcon::fallbackSearchPaths();
    for (const auto& data : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation) + flatpakData()) {
        themes.append(data + QStringLiteral("/icons"));
        fallbacks.append(data + QStringLiteral("/pixmaps"));
    }
    themes.removeDuplicates();
    fallbacks.removeDuplicates();
    QIcon::setThemeSearchPaths(themes);
    QIcon::setFallbackSearchPaths(fallbacks);
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    // The offscreen Qt platform can leave the system theme unset.
    if (!QIcon::themeName().isEmpty()) return;
    for (const auto& directory : themes) {
        const auto index = directory + QStringLiteral("/default/index.theme");
        if (!QFile::exists(index)) continue;
        const QSettings settings(index, QSettings::IniFormat);
        const auto inherited = settings.value(QStringLiteral("Icon Theme/Inherits")).toStringList();
        if (!inherited.isEmpty() && !inherited.first().isEmpty()) {
            QIcon::setThemeName(inherited.first().section(u',', 0, 0).trimmed());
            return;
        }
    }
    QIcon::setThemeName(QStringLiteral("hicolor"));
}

QIcon Applications::icon(const QString& name) {
    if (name.isEmpty()) return {};
    return QDir::isAbsolutePath(name) ? QIcon(name) : QIcon::fromTheme(name);
}

bool Applications::launch(QProcess& process, const ApplicationEntry& entry) {
    const auto gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    if (gio.isEmpty() || process.state() != QProcess::NotRunning) return false;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_QPA_PLATFORM"));
    process.setProcessEnvironment(env);
    process.start(gio, {QStringLiteral("launch"), entry.file});
    return true;
}

}  // namespace silenwm
