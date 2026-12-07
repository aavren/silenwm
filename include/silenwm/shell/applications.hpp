#pragma once

#include <QIcon>
#include <QHash>
#include <QStringList>
#include <QVector>

class QProcess;

namespace silenwm {

struct ApplicationEntry {
    QString id;
    QString file;
    QString name;
    QString icon;
    QString description;
    QString keywords;
    QString startupClass;
    QString kind;
};

class Applications {
public:
    Applications();
    explicit Applications(const QStringList& paths);
    const QVector<ApplicationEntry>& entries() const { return entries_; }
    QVector<int> search(const QString& query, const QHash<QString, int>& usage = {}) const;
    const ApplicationEntry* forWindow(const QString& appId) const;
    const ApplicationEntry* byId(const QString& id) const;
    static void initializeIconTheme();
    static QIcon icon(const QString& name);
    static bool launch(QProcess& process, const ApplicationEntry& entry);

private:
    QVector<ApplicationEntry> entries_;
};

}  // namespace silenwm
