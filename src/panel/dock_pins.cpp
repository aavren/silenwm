#include "silenwm/panel/dock_pins.hpp"
#include "silenwm/common/config.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

#include <optional>

namespace silenwm {
namespace {

QString appId(QString id) {
    id = id.trimmed().toCaseFolded();
    if (id.endsWith(QStringLiteral(".desktop"))) id.chop(8);
    return id;
}

struct Choices {
    QStringList added;
    QStringList removed;
};

std::optional<Choices> readChoices(const QString& path) {
    QFile file(path);
    if (!file.exists()) return Choices{};
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return std::nullopt;
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return std::nullopt;
    const auto object = doc.object();
    const auto list = [](const QJsonArray& array) {
        QStringList items;
        for (const auto& value : array) {
            const auto id = appId(value.toString());
            if (!id.isEmpty() && !items.contains(id)) items.append(id);
        }
        return items;
    };
    return Choices{list(object.value(QStringLiteral("added")).toArray()),
                   list(object.value(QStringLiteral("removed")).toArray())};
}

} // namespace

DockPins::DockPins(QString path, QStringList configured) : path_(std::move(path)) {
    for (const auto& raw : configured) {
        const auto id = appId(raw);
        if (!id.isEmpty() && !configured_.contains(id)) configured_.append(id);
    }
}

QString DockPins::statePath(const Config& config) {
    const auto root = qEnvironmentVariable("XDG_STATE_HOME");
    const auto base = QDir::isAbsolutePath(root) ? root : QDir::homePath() + QStringLiteral("/.local/state");
    const bool nested = qEnvironmentVariable("SILENWM_NESTED") == QStringLiteral("1");
    if (nested && qEnvironmentVariableIsSet("SILENWM_DEV_CONFIG"))
        return base + QStringLiteral("/silenwm/dock-dev.json");
    const auto file = QFileInfo(QString::fromStdString(config.config_path.string()));
    const auto canonical = file.canonicalFilePath();
    const auto id = QCryptographicHash::hash(
        (canonical.isEmpty() ? file.absoluteFilePath() : canonical).toUtf8(), QCryptographicHash::Sha256).toHex();
    return base + QStringLiteral("/silenwm/dock-") + (nested ? QStringLiteral("nested-") : QString()) +
           QString::fromLatin1(id) + QStringLiteral(".json");
}

QStringList DockPins::items() const {
    auto result = configured_;
    if (const auto choices = readChoices(path_)) {
        for (const auto& id : choices->removed) result.removeAll(id);
        for (const auto& id : choices->added) if (!result.contains(id)) result.append(id);
    }
    return result;
}

bool DockPins::setPinned(const QString& desktopId, bool pinned) const {
    const auto id = appId(desktopId);
    if (id.isEmpty() || !QDir().mkpath(QFileInfo(path_).absolutePath())) return false;
    QLockFile lock(path_ + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return false;
    auto choices = readChoices(path_);
    if (!choices) return false;

    const bool configured = configured_.contains(id);
    if (pinned) {
        choices->removed.removeAll(id);
        if (!configured && !choices->added.contains(id)) choices->added.append(id);
    } else {
        choices->added.removeAll(id);
        if (configured && !choices->removed.contains(id)) choices->removed.append(id);
    }

    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const auto contents = QJsonDocument(QJsonObject{
        {QStringLiteral("added"), QJsonArray::fromStringList(choices->added)},
        {QStringLiteral("removed"), QJsonArray::fromStringList(choices->removed)}
    }).toJson();
    return file.write(contents) == contents.size() && file.commit();
}

} // namespace silenwm
