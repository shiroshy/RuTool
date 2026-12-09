#include <rutool/core/GameLibrary.hpp>
#include <rutool/core/Installation.hpp>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>

namespace rutool {
namespace {
QString readVdf(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return {};
    return QString::fromUtf8(file.readAll());
}
QString unpack(QString value) {
    return value.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
}
QString appManifest(const QString& library, const SteamGame& game) {
    return QDir(library).filePath(QStringLiteral("steamapps/appmanifest_%1.acf").arg(game.appId));
}
QString gameDirectory(const QString& library, const SteamGame& game) {
    const auto manifest = appManifest(library, game);
    if (steamManifestValue(manifest, QStringLiteral("appid")) != game.appId) return {};
    const auto name = steamManifestValue(manifest, QStringLiteral("installdir"));
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
        || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.contains(QLatin1Char(':'))) return {};
    return QDir(library).filePath(QStringLiteral("steamapps/common/") + name);
}
}
const QList<SteamGame>& launcherGames() {
    static const QList<SteamGame> games{{QStringLiteral("3557620"), QStringLiteral("Blue Archive"), QStringLiteral("BlueArchive.exe")}};
    return games;
}
QStringList steamRoots() {
    QStringList roots;
    for (const auto& key : {QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam")}) {
        const QSettings settings(key, QSettings::NativeFormat);
        for (const auto& entry : {QStringLiteral("SteamPath"), QStringLiteral("InstallPath")}) {
            const auto path = settings.value(entry).toString();
            if (!path.isEmpty()) roots.append(QDir(path).absolutePath());
        }
    }
    const auto programFiles = qEnvironmentVariable("ProgramFiles(x86)");
    if (!programFiles.isEmpty()) roots.append(QDir(programFiles).filePath(QStringLiteral("Steam")));
    roots.removeDuplicates();
    return roots;
}
QStringList steamLibraries(const QStringList& roots) {
    static const QRegularExpression entries(QStringLiteral(R"vdf("(path|[0-9]+)"\s*"((?:\\.|[^"\\])*)")vdf"), QRegularExpression::CaseInsensitiveOption);
    QStringList libraries = roots;
    for (const auto& root : roots) {
        auto matches = entries.globalMatch(readVdf(QDir(root).filePath(QStringLiteral("steamapps/libraryfolders.vdf"))));
        while (matches.hasNext()) {
            const QDir directory(unpack(matches.next().captured(2)));
            if (directory.isAbsolute() && directory.exists(QStringLiteral("steamapps"))) libraries.append(directory.absolutePath());
        }
    }
    libraries.removeDuplicates();
    return libraries;
}
QString steamManifest(const SteamGame& game, const QString& folder) {
    const auto canonical = QFileInfo(folder).canonicalFilePath();
    if (canonical.isEmpty()) return {};
    for (const auto& library : steamLibraries(steamRoots())) {
        const auto candidate = gameDirectory(library, game);
        if (!candidate.isEmpty() && QFileInfo(candidate).canonicalFilePath().compare(canonical, Qt::CaseInsensitive) == 0)
            return appManifest(library, game);
    }
    return {};
}
QString detectSteamGame(const SteamGame& game, const QStringList& roots) {
    for (const auto& library : steamLibraries(roots)) {
        const auto path = gameDirectory(library, game);
        if (path.isEmpty()) continue;
        const QFileInfo executable(QDir(path).filePath(game.executable));
        const QFileInfo database(gameDatabasePath(path));
        if (executable.isFile() && database.isFile() && database.isReadable()) return QFileInfo(path).canonicalFilePath();
    }
    return {};
}
QString steamManifestValue(const QString& path, const QString& key) {
    const QRegularExpression pattern(QStringLiteral(R"vdf("%1"\s*"((?:\\.|[^"\\])*)")vdf").arg(QRegularExpression::escape(key)), QRegularExpression::CaseInsensitiveOption);
    return unpack(pattern.match(readVdf(path)).captured(1));
}
}
