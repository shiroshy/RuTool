#pragma once
#include <QString>
#include <QStringList>
#include <QList>

namespace rutool {
struct SteamGame {
    QString appId;
    QString name;
    QString executable;
};
const QList<SteamGame>& launcherGames();
QStringList steamRoots();
QStringList steamLibraries(const QStringList& roots);
QString steamManifest(const SteamGame& game, const QString& folder);
QString detectSteamGame(const SteamGame& game, const QStringList& roots);
QString steamManifestValue(const QString& path, const QString& key);
}
