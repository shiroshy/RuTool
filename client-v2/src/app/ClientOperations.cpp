#include "ClientController.hpp"
#include "CacheCleanup.hpp"
#include <rutool/core/GameLibrary.hpp>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QPointer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QRegularExpression>
#include <QtConcurrent>
#include <utility>
#include <algorithm>
#include <array>

namespace {
QString operationalRoot() { return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("RuToolInstaller")); }
QJsonObject settingsFile(const QString& path) { QFile file(path); if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024) return {}; return QJsonDocument::fromJson(file.readAll()).object(); }
rutool::Error failure(const QString& message) { return {rutool::ErrorCode::InvalidInput, message}; }
}
void ClientController::initializeOperationsConnections() {
    translationPoll_.setInterval(15 * 60 * 1000);
    connect(&translationPoll_, &QTimer::timeout, this, [this] {
        if (operationalSettings_.value(QStringLiteral("AutoUpdates")).toBool()) verifyBoostyCode();
        loadCatalog();
    });
    connect(&newsWatcher_, &QFutureWatcherBase::finished, this, [this] { launcherNews_ = newsWatcher_.result(); emit launcherNewsChanged(); });
    connect(&detectionWatcher_, &QFutureWatcherBase::finished, this, [this] {
        if (gameFolder_.isEmpty() && !detectionWatcher_.result().isEmpty()) setGameFolder(detectionWatcher_.result());
        emit changed();
    });
    connect(&localizationWatcher_, &QFutureWatcherBase::finished, this, [this] {
        if (std::exchange(localizationAgain_, false)) refreshLocalization();
        else {
            const auto result = localizationWatcher_.result();
            checkedLocalization_ = result.status;
            compatibleTranslation_ = result.compatible;
            if (latestTranslation_ && checkedLocalization_ == QStringLiteral("Перевод установлен")) {
                QJsonObject originals, patched;
                for (const auto& file : latestTranslation_->files) {
                    originals[file.name] = file.original;
                    patched[file.name] = file.patched;
                }
                const QJsonObject verified{{QStringLiteral("Package"), latestTranslation_->sha256},
                    {QStringLiteral("Game"), gameFolder_}, {QStringLiteral("Files"), patched}, {QStringLiteral("Originals"), originals}};
                if (operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject() != verified) {
                    operationalSettings_[QStringLiteral("VerifiedTranslation")] = verified;
                    saveOperations();
                }
            } else if (result.recognizedPrevious) {
                auto previous = operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject();
                if (previous.value(QStringLiteral("Game")).toString().isEmpty()) {
                    previous[QStringLiteral("Game")] = gameFolder_;
                    operationalSettings_[QStringLiteral("VerifiedTranslation")] = previous;
                    saveOperations();
                }
            }
            tryTranslationUpdate();
        }
        emit changed();
    });
    connect(&workWatcher_, &QFutureWatcherBase::finished, this, [this] {
        const auto result = workWatcher_.result(); busy_ = false; cancellable_ = true;
        const bool installAfterDownload = std::exchange(autoInstallAfterDownload_, false);
        const bool backgroundInstall = std::exchange(backgroundInstallAfterDownload_, false);
        const bool addonWork = std::exchange(addonWork_, false);
        downloadProgress_ = -1;
        if (addonWork) addonStatus_ = result ? result->status : result.error().message;
        const bool packageWork = packagePending();
        const bool downloaded = packageWork && (packageDownloading() || (packagePath_.isEmpty() && !packageName_.isEmpty()));
        packagePhase_ = PackagePhase::Idle;
        if (!result) {
            if (downloaded && strictTranslationPackage_) manualTranslationUpdate_ = false;
            if (result.error().code == rutool::ErrorCode::AccessDenied) {
                premiumAccepted_ = false; premiumValidThrough_ = {}; premiumStatus_ = result.error().message;
                operationalSettings_.remove(QStringLiteral("BoostyCodeProtected")); saveOperations();
            }
            const bool failed = result.error().code != rutool::ErrorCode::Cancelled;
            if (!addonWork) packageError_ = failed;
            operationStatus_ = result.error().message;
            if (packageWork) {
                packageStatus_ = result.error().message; packageHash_.clear();
                if (downloaded || result.error().code == rutool::ErrorCode::Cancelled) { packagePath_.clear(); packageName_.clear(); session_.reset(); }
                if (result.error().code == rutool::ErrorCode::Cancelled) {
                    selectedDownloadLease_.reset();
                    operationalSettings_[QStringLiteral("PackagePath")] = QString{};
                    operationalSettings_[QStringLiteral("PendingDownloadedPackage")] = false;
                    operationalSettings_.remove(QStringLiteral("PendingTransferPath")); operationalSettings_.remove(QStringLiteral("PendingTransferSha256"));
                    saveOperations();
                }
                cleanDownloads(packagePath_);
            }
            if (failed) logError(addonWork ? QStringLiteral("Addon") : QStringLiteral("Operation"), QStringLiteral("NATIVE"), result.error().message, result.error().details);
        }
        else {
            operationStatus_ = result->status;
            if (!result->helper.isEmpty()) {
                auto started = rutool::platform::launchHidden(result->helper, {QStringLiteral("--plan"), result->plan}, QCoreApplication::applicationDirPath());
                if (!started) logError(QStringLiteral("Updater"), QStringLiteral("START"), started.error().message);
                else { QCoreApplication::exit(0); return; }
            }
            if (result->session) {
                session_ = result->session; packagePath_ = QDir::toNativeSeparators(session_->package.source); packageHash_ = session_->package.sourceHash; packageStatus_ = session_->trustDetail; packageError_ = false;
                operationalSettings_[QStringLiteral("PackagePath")] = session_->package.source;
                operationalSettings_[QStringLiteral("PendingDownloadedPackage")] = session_->ownedDownload;
                operationalSettings_.remove(QStringLiteral("PendingTransferPath")); operationalSettings_.remove(QStringLiteral("PendingTransferSha256"));
                if (latestTranslation_ && session_->package.sourceHash == latestTranslation_->sha256) operationalSettings_[QStringLiteral("LatestTranslationSequence")] = latestTranslation_->sequence;
                saveOperations();
            }
            if (result->session && session_->official && latestTranslation_ && latestTranslation_->files.isEmpty() &&
                session_->package.sourceHash == latestTranslation_->sha256) {
                const auto& package = session_->package;
                latestTranslation_->files = {{QStringLiteral("ExcelDB.db"), package.originalHash, package.patchedHash}};
                if (package.bundle) {
                    latestTranslation_->files.append({QStringLiteral("Excel.zip"), package.bundleHashes[3], package.bundleHashes[1]});
                    latestTranslation_->files.append({QStringLiteral("resources.assets"), package.bundleHashes[4], package.bundleHashes[2]});
                }
                if (strictTranslationPackage_) refreshLocalization();
            }
            if (installAfterDownload && result->session) QTimer::singleShot(0, this, [this, checked = result->session, backgroundInstall] {
                if (session_ == checked && (!backgroundInstall || autoUpdates())) {
                    if (strictTranslationPackage_) runInstall(false);
                    else installTranslation();
                }
            });
            if (!result->mismatch.empty()) {
                approvedBefore_ = result->mismatch;
                askConfirmation(2, QStringLiteral("Версии файлов не совпадают"), QStringLiteral("Файлы игры отличаются от версии, для которой подготовлен перевод. Принудительная установка может не работать после обновления игры. Изменённые файлы не попадут в резервные копии оригинала. Продолжить?"));
            }
            if (result->installed && session_ && session_->official && latestTranslation_ &&
                session_->package.sourceHash == latestTranslation_->sha256) {
                const auto& package = session_->package;
                QJsonObject translated{{QStringLiteral("ExcelDB.db"), package.patchedHash}};
                if (package.bundle) {
                    translated[QStringLiteral("Excel.zip")] = package.bundleHashes[1];
                    translated[QStringLiteral("resources.assets")] = package.bundleHashes[2];
                }
                operationalSettings_[QStringLiteral("VerifiedTranslation")] = QJsonObject{
                    {QStringLiteral("Package"), latestTranslation_->sha256}, {QStringLiteral("Files"), translated},
                    {QStringLiteral("Game"), gameFolder_},
                    {QStringLiteral("Originals"), [&] {
                        QJsonObject originals{{QStringLiteral("ExcelDB.db"), package.originalHash}};
                        if (package.bundle) {
                            originals[QStringLiteral("Excel.zip")] = package.bundleHashes[3];
                            originals[QStringLiteral("resources.assets")] = package.bundleHashes[4];
                        }
                        return originals;
                    }()}};
            }
            if (result->installed || result->restored) {
                backupPath_ = result->backup; operationalSettings_[QStringLiteral("BackupPath")] = backupPath_;
                if (result->installed && !operationalSettings_.value(QStringLiteral("InstallationRegistered")).toBool()) operationalSettings_[QStringLiteral("InstallationPending")] = true;
                operationalSettings_[QStringLiteral("PackagePath")] = QString{}; if (session_) session_->downloadLease.reset(); session_.reset(); selectedDownloadLease_.reset(); packagePath_.clear(); packageName_.clear(); packageHash_.clear();
                operationalSettings_[QStringLiteral("PendingDownloadedPackage")] = false;
                saveOperations(); cleanDownloads(); refreshRestore(); refreshCount(); refreshLocalization();
            }
        }
        emit changed();
    });
    connect(&catalogWatcher_, &QFutureWatcherBase::finished, this, [this] {
        const auto result = catalogWatcher_.result();
        if (result) {
            auto files = result->files;
            if (files.isEmpty() && latestTranslation_ && latestTranslation_->sha256 == result->sha256)
                files = latestTranslation_->files;
            if (files.isEmpty()) {
                const auto previous = operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject();
                if (previous.value(QStringLiteral("Package")).toString() == result->sha256) {
                    const auto originals = previous.value(QStringLiteral("Originals")).toObject();
                    const auto patched = previous.value(QStringLiteral("Files")).toObject();
                    for (const auto& name : {QStringLiteral("ExcelDB.db"), QStringLiteral("Excel.zip"), QStringLiteral("resources.assets")}) {
                        if (originals.value(name).toString().size() == 64 && patched.value(name).toString().size() == 64)
                            files.append({name, originals.value(name).toString(), patched.value(name).toString()});
                    }
                    if (files.size() != patched.size() || (files.size() != 1 && files.size() != 3) ||
                        files.first().original != result->originalHash) files.clear();
                }
            }
            latestTranslation_ = *result;
            latestTranslation_->files = std::move(files);
            primaryRelease_ = {{QStringLiteral("id"), result->id}, {QStringLiteral("name"), QStringLiteral("Перевод Blue Archive · %1").arg(result->version)},
                {QStringLiteral("author"), result->author}, {QStringLiteral("publishedAt"), result->published.toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"))}};
            recordTranslationRelease(result->sequence, result->version);
        } else {
            operationStatus_ = result.error().message;
            manualTranslationUpdate_ = false;
            emit changed();
            return;
        }
        refreshLocalization();
        if (latestTranslation_->files.isEmpty()) tryTranslationUpdate();
        emit changed();
    });
    connect(&countWatcher_, &QFutureWatcherBase::finished, this, [this] {
        const auto result = countWatcher_.result();
        if (result) { installationCount_ = QString::number(*result); if (countRegistering_) { operationalSettings_[QStringLiteral("InstallationPending")] = false; operationalSettings_[QStringLiteral("InstallationRegistered")] = true; saveOperations(); } }
        else logError(QStringLiteral("InstallationCount"), QStringLiteral("NETWORK"), result.error().message);
        emit changed();
    });
    connect(&restoreWatcher_, &QFutureWatcherBase::finished, this, [this] {
        if (restoreAgain_) { restoreAgain_ = false; refreshRestore(); }
        else {
            const auto result = restoreWatcher_.result();
            if (result) {
                restoreAvailable_ = result->available;
                if (result->recoveredBackup) { backupPath_ = *result->recoveredBackup; operationalSettings_[QStringLiteral("BackupPath")] = backupPath_; saveOperations(); }
            } else { restoreAvailable_ = false; operationStatus_ = result.error().message; logError(QStringLiteral("Recovery"), QStringLiteral("IO"), result.error().message, result.error().details); }
        }
        emit changed();
    });
    connect(&reportWatcher_, &QFutureWatcherBase::finished, this, [this] {
        const auto result = reportWatcher_.result();
        if (result) { operationalSettings_[QStringLiteral("ReportNextAllowedAtUtc")] = result->nextAllowed.toUTC().toString(Qt::ISODateWithMs); saveOperations(); emit reportSent(result->accepted, result->message); }
        else { logError(QStringLiteral("Report"), QStringLiteral("NETWORK"), result.error().message); emit reportSent(false, result.error().message); }
        emit changed();
    });
    connect(&cooldownTimer_, &QTimer::timeout, this, [this] { emit changed(); });
    connect(&updateWatcher_, &QFutureWatcherBase::finished, this, [this] {
        const auto result = updateWatcher_.result();
        if (result) { applicationRelease_ = result->release; applicationEnvelope_ = result->envelope; }
        else logError(QStringLiteral("ApplicationUpdate"), QStringLiteral("CHECK"), result.error().message);
        emit changed();
    });
}
void ClientController::start(const QString& isolatedDataRoot) {
    if (operationalStarted_) return;
    operationalStarted_ = true; dataRoot_ = isolatedDataRoot.isEmpty() ? operationalRoot() : QFileInfo(isolatedDataRoot).absoluteFilePath();
    launcherSupport_.configure(dataRoot_);
    portalAccount_.configure(dataRoot_);
    const auto nativeSettings = QDir(dataRoot_).filePath(QStringLiteral("client-v2-settings.json"));
    if (QFileInfo::exists(nativeSettings)) {
        QFile settings(nativeSettings); QJsonParseError parseError;
        const bool readable = rutool::platform::requireSafeFile(nativeSettings).has_value() && settings.open(QIODevice::ReadOnly) && settings.size() <= 64 * 1024;
        const auto document = readable ? QJsonDocument::fromJson(settings.readAll(), &parseError) : QJsonDocument{}; settings.close();
        if (!readable || parseError.error != QJsonParseError::NoError || !document.isObject()) {
            const auto preserved = nativeSettings + QStringLiteral(".invalid-") + QUuid::createUuid().toString(QUuid::Id128);
            if (!readable || !QFile::copy(nativeSettings, preserved)) { operationalStarted_ = false; logError(QStringLiteral("Settings"), QStringLiteral("IO"), QStringLiteral("Настройки недоступны; исходный файл сохранён без изменений.")); return; }
            logError(QStringLiteral("Settings"), QStringLiteral("JSON"), QStringLiteral("Повреждённые настройки сохранены отдельно. Загружены прежние настройки."));
            operationalSettings_ = settingsFile(QDir(dataRoot_).filePath(QStringLiteral("settings.json")));
        } else operationalSettings_ = document.object();
    } else
    operationalSettings_ = settingsFile(QFileInfo::exists(nativeSettings) ? nativeSettings : QDir(dataRoot_).filePath(QStringLiteral("settings.json")));
    const auto selectedDownload = operationalSettings_.value(QStringLiteral("PackagePath")).toString();
    if (isTranslationDownload(dataRoot_, selectedDownload)) {
        auto lease = rutool::platform::FileLock::cacheEntry(selectedDownload);
        if (lease) selectedDownloadLease_ = std::move(*lease);
    }
    cleanDownloads(selectedDownload);
    QFile updateResult(QDir(dataRoot_).filePath(QStringLiteral("native-update-result.txt")));
    if (updateResult.open(QIODevice::ReadOnly) && updateResult.size() <= 64 * 1024) {
        const auto bytes = updateResult.readAll(); const auto digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        if (operationalSettings_.value(QStringLiteral("UpdateResultSha256")).toString() != digest) {
            operationalSettings_[QStringLiteral("UpdateResultSha256")] = digest;
            if (bytes.startsWith("ERROR:")) { operationStatus_ = QStringLiteral("Предыдущее обновление не завершилось. Сохраните подробный лог."); logError(QStringLiteral("Updater"), QStringLiteral("APPLY"), operationStatus_, QString::fromUtf8(bytes)); }
        }
    }
    backupPath_ = operationalSettings_.value(QStringLiteral("BackupPath")).toString();
    static const QRegularExpression uuidN(QStringLiteral("^[0-9a-fA-F]{32}$"));
    if (!uuidN.match(operationalSettings_.value(QStringLiteral("ReportClientId")).toString()).hasMatch()) operationalSettings_[QStringLiteral("ReportClientId")] = QUuid::createUuid().toString(QUuid::Id128);
    setGameFolder(operationalSettings_.value(QStringLiteral("GameFolder")).toString()); refreshRestore(); saveOperations();
    if (gameFolder_.isEmpty())
        detectionWatcher_.setFuture(QtConcurrent::run([] { return rutool::detectSteamGame(rutool::launcherGames().first(), rutool::steamRoots()); }));
    if (!busy_ && QFileInfo::exists(selectedDownload)) inspectPackage(QUrl::fromLocalFile(selectedDownload));
    cooldownTimer_.start(1000); refreshNews(); loadCatalog(); startPremium(); refreshCount(); checkApplicationUpdate(); emit changed();
}
void ClientController::cleanDownloads(const QString& preservedPath) {
    if (dataRoot_.isEmpty()) return;
    auto previous = cacheCleanup_;
    const auto preserved = preservedPath.isEmpty() ? operationalSettings_.value(QStringLiteral("PendingTransferPath")).toString() : preservedPath;
    cacheCleanup_ = QtConcurrent::run([previous, root = dataRoot_, preserved]() mutable {
        previous.waitForFinished();
        cleanupTranslationDownloads(root, preserved);
        cleanupAbandonedUpdates(root);
    });
}
void ClientController::saveOperations() {
    if (!operationalStarted_ || dataRoot_.isEmpty()) return;
    operationalSettings_[QStringLiteral("GameFolder")] = gameFolder_; QDir().mkpath(dataRoot_);
    operationalSettings_[QStringLiteral("BackupPath")] = backupPath_;
    if (!gameFolder_.isEmpty() && (gameValid_ || !backupPath_.isEmpty())) {
        auto backups = operationalSettings_.value(QStringLiteral("GameBackups")).toObject();
        backups[QDir::fromNativeSeparators(QFileInfo(gameFolder_).absoluteFilePath()).toCaseFolded()] = backupPath_;
        operationalSettings_[QStringLiteral("GameBackups")] = backups;
    }
    QSaveFile file(QDir(dataRoot_).filePath(QStringLiteral("client-v2-settings.json"))); const auto bytes = QJsonDocument(operationalSettings_).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) logError(QStringLiteral("Settings"), QStringLiteral("IO"), QStringLiteral("Не удалось сохранить настройки нового клиента."), file.errorString());
}
void ClientController::refreshCount() {
    if (!operationalStarted_ || countWatcher_.isRunning()) return;
    countRegistering_ = operationalSettings_.value(QStringLiteral("InstallationPending")).toBool(); const auto registering = countRegistering_; const auto cancel = lifetime_;
    countWatcher_.setFuture(QtConcurrent::run([registering, cancel]() -> rutool::Result<qint64> {
        rutool::InstallerApi api(cancel); rutool::Result<QJsonObject> response;
        if (registering) { auto device = rutool::platform::installationDeviceId(); if (!device) return std::unexpected(device.error()); response = api.post(QStringLiteral("api/installer/installations"), {{QStringLiteral("deviceHash"), *device}}); }
        else response = api.get(QStringLiteral("api/installer/installations"));
        if (!response) return std::unexpected(response.error());
        const auto count = response->value(QStringLiteral("count")).toInteger(-1);
        if (count < 0) return std::unexpected(failure(QStringLiteral("Некорректный счётчик установок.")));
        return count;
    }));
}
void ClientController::refreshRestore() {
    if (restoreWatcher_.isRunning()) { restoreAgain_ = true; restoreAvailable_ = false; return; }
    const auto game = gameFolder_, backup = backupPath_, backupRoot = QDir(dataRoot_).filePath(QStringLiteral("Backups")); const auto cancel = lifetime_; restoreAvailable_ = false;
    restoreWatcher_.setFuture(QtConcurrent::run([game, backup, backupRoot, cancel]() -> rutool::Result<RestoreWork> {
        if (game.isEmpty()) return RestoreWork{};
        auto recovered = rutool::recoverInstallation(game); if (!recovered) return std::unexpected(recovered.error());
        auto selected = recovered->has_value() ? **recovered : backup;
        if (selected.isEmpty() || !rutool::originalReceipt(game, selected, cancel)) {
            auto discovered = rutool::findOriginalBackup(game, backupRoot, cancel); if (!discovered) return std::unexpected(discovered.error());
            selected = *discovered;
        }
        return RestoreWork{!selected.isEmpty(), std::optional<QString>{selected}};
    }));
}
void ClientController::loadCatalog() {
    if (catalogWatcher_.isRunning()) return;
    const auto minimum = operationalSettings_.value(QStringLiteral("LatestTranslationSequence")).toInteger(0); const auto cancel = lifetime_;
    catalogWatcher_.setFuture(QtConcurrent::run([minimum, cancel]() -> rutool::Result<rutool::TranslationRelease> {
        rutool::InstallerApi api(cancel); auto response = api.get(QStringLiteral("api/installer/releases/latest")); if (!response) return std::unexpected(response.error());
        auto release = rutool::parseTranslationRelease(*response, minimum);
        if (release && !release->files.isEmpty()) {
            auto verified = api.post(QStringLiteral("api/verify"), release->filesAttestation);
            if (!verified || !rutool::apiValue(*verified, QStringLiteral("Valid")).toBool()) release->files.clear();
        }
        return release;
    }));
}
rutool::Result<std::shared_ptr<ClientController::Session>> ClientController::prepare(const QString& path, const QString& keysPath, const rutool::Cancellation& cancel, rutool::InstallerApi* transport) {
    auto password = rutool::readPackagePassword(keysPath); if (!password) return std::unexpected(password.error());
    rutool::InstallerApi defaultApi(cancel); auto& api = transport ? *transport : defaultApi;
    auto session = std::make_shared<Session>(); session->staging = std::make_shared<QTemporaryDir>();
    if (!session->staging->isValid()) return std::unexpected(failure(QStringLiteral("Не удалось создать временный каталог пакета.")));
    auto package = rutool::decryptPackage(path, session->staging->path(), *password, cancel); if (!package) return std::unexpected(package.error());
    session->package = *package; auto verified = api.verifyPackage(*package); session->official = verified && *verified;
    if (!verified && verified.error().code == rutool::ErrorCode::Cancelled) return std::unexpected(verified.error());
    auto latest = api.get(QStringLiteral("api/installer/releases/latest"));
    if (!latest && latest.error().code == rutool::ErrorCode::Cancelled) return std::unexpected(latest.error());
    if (latest) {
        auto publication = rutool::parseTranslationRelease(*latest, 0);
        if (publication && publication->originalHash == package->originalHash && (!package->bundle || (session->official && publication->sha256 == package->sourceHash))) {
            auto trusted = api.post(QStringLiteral("api/verify"), publication->attestation);
            if (!trusted && trusted.error().code == rutool::ErrorCode::Cancelled) return std::unexpected(trusted.error());
            session->originalVerified = trusted && rutool::apiValue(*trusted, QStringLiteral("Valid")).toBool();
        }
    }
    session->trustDetail = session->official ? QStringLiteral("Официальный перевод команды · %1").arg(package->signature.value(QStringLiteral("SignerId")).toString()) : package->signature.isEmpty() ? QStringLiteral("Пакет без подписи команды") : QStringLiteral("Подпись не подтверждена сервером");
    if (cancel && cancel->load()) return std::unexpected(rutool::Error{rutool::ErrorCode::Cancelled, QStringLiteral("Проверка пакета отменена.")});
    return session;
}
void ClientController::downloadAndInstallVersion(const QString& releaseId) {
    if (busy() || !gameValid_ || restoreWatcher_.isRunning()) return;
    downloadTranslation(releaseId);
    autoInstallAfterDownload_ = packageDownloading();
}

void ClientController::setInTray(bool enabled) {
    if (inTray_ == enabled) return;
    inTray_ = enabled;
    if (enabled) {
        translationPoll_.start();
        if (operationalStarted_) {
            if (operationalSettings_.value(QStringLiteral("AutoUpdates")).toBool()) verifyBoostyCode();
            loadCatalog();
        }
    }
    else translationPoll_.stop();
}

void ClientController::recordTranslationRelease(qint64 sequence, const QString& version) {
    const auto observed = operationalSettings_.value(QStringLiteral("ObservedTranslationSequence"))
        .toInteger(operationalSettings_.value(QStringLiteral("LatestTranslationSequence")).toInteger());
    if (sequence <= observed) return;
    operationalSettings_[QStringLiteral("ObservedTranslationSequence")] = sequence;
    saveOperations();
    if (inTray_ && observed > 0) emit translationPublished(version);
}

void ClientController::updateTranslation() {
    if (busy() || !gameValid_ || restoreWatcher_.isRunning() || !latestTranslation_) return;
    manualTranslationUpdate_ = true;
    manualAllowSteam_ = true;
    if (latestTranslation_->files.isEmpty()) tryTranslationUpdate();
    else refreshLocalization();
}

void ClientController::tryTranslationUpdate() {
    const bool manual = std::exchange(manualTranslationUpdate_, false);
    const bool prepared = strictTranslationPackage_ && session_ && latestTranslation_ && session_->package.sourceHash == latestTranslation_->sha256;
    if ((!manual && (!inTray_ || !autoUpdates() || premiumWatcher_.isRunning() || (session_ && !prepared) || !confirmationToken_.isEmpty())) ||
        busy() || restoreWatcher_.isRunning() || !gameValid_ || !latestTranslation_ ||
        checkedLocalization_ == QStringLiteral("Перевод установлен")) return;
    if (!manual && !translationUpdateAvailable()) return;
    if (!rutool::platform::requireGameClosed()) {
        if (manual) operationStatus_ = QStringLiteral("Закройте Blue Archive перед обновлением перевода.");
        return;
    }
    const auto manifest = rutool::steamManifest(rutool::launcherGames().first(), gameFolder_);
    if (manifest.isEmpty()) {
        if (manual) operationStatus_ = QStringLiteral("Не удалось проверить состояние Blue Archive в Steam.");
        return;
    }
    if (latestTranslation_->files.isEmpty()) {
        if (rutool::steamManifestValue(manifest, QStringLiteral("StateFlags")) != QStringLiteral("4") && !manual) return;
        downloadTranslation(QString{});
        strictTranslationPackage_ = packageDownloading();
        manualTranslationUpdate_ = strictTranslationPackage_ && manual;
        return;
    }
    if (!compatibleTranslation_ || rutool::steamManifestValue(manifest, QStringLiteral("StateFlags")) != QStringLiteral("4")) {
        operationStatus_ = QStringLiteral("Ожидаем совместимую версию игры в Steam.");
        if (manual && std::exchange(manualAllowSteam_, false)) startSteamVerification(true);
        return;
    }
    if (prepared) runInstall(false);
    else {
        downloadAndInstallVersion(QString{});
        strictTranslationPackage_ = packageDownloading();
        backgroundInstallAfterDownload_ = strictTranslationPackage_ && !manual;
    }
}
void ClientController::reportDownload(qint64 done, qint64 total, const rutool::Cancellation& operation, bool addon) {
    QMetaObject::invokeMethod(this, [this, done, total, operation, addon] {
        if (cancel_ != operation || !busy_ || total <= 0 || (addon ? !addonWork_ : !packageDownloading())) return;
        downloadProgress_ = std::clamp(static_cast<qreal>(done) / static_cast<qreal>(total), 0.0, 1.0);
        operationStatus_ = (addon ? QStringLiteral("Скачиваем экраны загрузки: %1 / %2 МБ")
                                 : QStringLiteral("Скачиваем перевод: %1 / %2 МБ")).arg(done / (1024 * 1024)).arg(total / (1024 * 1024));
        if (addon) addonStatus_ = operationStatus_;
        emit changed();
    }, Qt::QueuedConnection);
}
void ClientController::downloadTranslation(const QString& releaseId) {
    if (busy()) return;
    strictTranslationPackage_ = false;
    std::optional<rutool::TranslationRelease> selectedRelease;
    if (releaseId == QStringLiteral("main")) { if (premiumMainAvailable()) selectedRelease = premiumMain_; }
    else if (releaseId.isEmpty() || (latestTranslation_ && releaseId == latestTranslation_->id)) selectedRelease = latestTranslation_;
    else for (const auto& candidate : premiumTranslations_) if (candidate.id == releaseId) { selectedRelease = candidate; break; }
    if (!selectedRelease) return;
    const auto release = *selectedRelease;
    if (release.premium && !premiumActive()) { operationStatus_ = QStringLiteral("Для тестового перевода введите действующий код бусти."); emit changed(); return; }
    const auto premiumCode = release.premium ? boostyCode_.toUtf8() : QByteArray{};
    const auto pending = operationalSettings_.value(QStringLiteral("PendingTransferPath")).toString();
    const bool resumable = isTranslationDownload(dataRoot_, pending) && operationalSettings_.value(QStringLiteral("PendingTransferSha256")).toString() == release.sha256;
    if (session_) session_->downloadLease.reset();
    session_.reset(); selectedDownloadLease_.reset(); confirmationToken_.clear(); packageError_ = false; packageHash_.clear(); packagePath_.clear();
    operationalSettings_[QStringLiteral("PackagePath")] = QString{};
    operationalSettings_[QStringLiteral("PendingDownloadedPackage")] = false;
    const auto keysPath = rutool::installerConfigPath(QStringLiteral("installer-keys.json"));
    const auto cache = QDir(dataRoot_).filePath(QStringLiteral("TranslationDownloads")); const auto path = resumable ? pending : QDir(cache).filePath(QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".rut"));
    operationalSettings_[QStringLiteral("PendingTransferPath")] = path; operationalSettings_[QStringLiteral("PendingTransferSha256")] = release.sha256;
    saveOperations(); cleanDownloads(path);
    busy_ = true; cancellable_ = true; cancel_ = std::make_shared<std::atomic_bool>(false); const auto cancellation = cancel_;
    packageName_ = release.premium ? release.name + QStringLiteral(" · Premium") : QStringLiteral("Blue Archive · %1").arg(release.version);
    packagePhase_ = PackagePhase::Downloading;
    downloadProgress_ = 0;
    packageStatus_ = QStringLiteral("Проверка целостности и подписи начнётся после завершения скачивания.");
    operationStatus_ = QStringLiteral("Скачиваем перевод…"); emit changed();
    workWatcher_.setFuture(QtConcurrent::run([this, release, keysPath, path, cancellation, premiumCode]() -> rutool::Result<Work> {
        auto password = rutool::readPackagePassword(keysPath); if (!password) return std::unexpected(password.error());
        rutool::InstallerApi api(cancellation);
        if (release.premium) {
            auto status = api.post(QStringLiteral("api/installer/premium/check"), {{QStringLiteral("Code"), QString::fromUtf8(premiumCode)}});
            if (!status) return std::unexpected(status.error());
            auto access = rutool::parsePremiumStatus(*status);
            if (!access || !access->valid) return std::unexpected(rutool::Error{rutool::ErrorCode::AccessDenied, QStringLiteral("Код бусти истек или отозван. Premium-загрузка недоступна.")});
        }
        if (!release.attestation.isEmpty()) { auto verified = api.post(QStringLiteral("api/verify"), release.attestation); if (!verified || !rutool::apiValue(*verified, QStringLiteral("Valid")).toBool()) return std::unexpected(failure(QStringLiteral("Подпись публикации .rut не подтверждена."))); }
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) return std::unexpected(failure(QStringLiteral("Не удалось создать кэш загрузок.")));
        auto lease = rutool::platform::FileLock::cacheEntry(path); if (!lease) return std::unexpected(lease.error());
        auto downloaded = rutool::downloadAsset(release.url, release.bytes, release.sha256, path, cancellation, [this, cancellation](qint64 done, qint64 total) {
            reportDownload(done, total, cancellation, false);
        }, nullptr, premiumCode);
        if (!downloaded) return std::unexpected(downloaded.error());
        QMetaObject::invokeMethod(this, [this, cancellation] {
            if (cancel_ != cancellation || !busy_ || !packageDownloading()) return;
            downloadProgress_ = -1;
            packagePhase_ = PackagePhase::Checking; packageStatus_ = QStringLiteral("Файл скачан. Проверяем целостность и подпись автора…");
            operationStatus_ = QStringLiteral("Проверяем скачанный перевод…"); emit changed();
        }, Qt::QueuedConnection);
        auto selected = prepare(*downloaded, keysPath, cancellation);
        if (!selected) { QFile::remove(path); return std::unexpected(selected.error()); }
        if (!(*selected)->official) { QFile::remove(path); return std::unexpected(rutool::Error{rutool::ErrorCode::Signature,QStringLiteral("Сервер не подтвердил подпись скачанного перевода. Повторите проверку при доступном сервере.")}); }
        if ((*selected)->package.originalHash != release.originalHash) { QFile::remove(path); return std::unexpected(rutool::Error{rutool::ErrorCode::Signature,QStringLiteral("Хеш исходной БД в каталоге не совпадает с описанием скачанного перевода."),QStringLiteral("CatalogOriginal=%1; PackageOriginal=%2").arg(release.originalHash,(*selected)->package.originalHash)}); }
        (*selected)->ownedDownload = true;
        if (release.premium) (*selected)->originalVerified = true;
        (*selected)->downloadLease = std::move(*lease);
        return Work{*selected, QStringLiteral("Перевод проверен. Нажмите «Установить перевод»."), {}, false, false, {}};
    }));
}
void ClientController::askConfirmation(int action, const QString& heading, const QString& message) {
    confirmationToken_ = QUuid::createUuid().toString(QUuid::Id128); confirmationAction_ = action; emit confirmationRequested(confirmationToken_, heading, message);
}
void ClientController::installTranslation() {
    if (!canInstall()) return;
    if (recoveryMode() == 2 && !session_->originalVerified && !restoreAvailable_) {
        askConfirmation(1, QStringLiteral("Локальное восстановление недоступно"),
            QStringLiteral("Исходные файлы этого пакета не подтверждены. Постоянная копия оригинала не будет создана; для возврата файлов потребуется проверка Steam. Продолжить установку?") +
            (session_->official ? QString{} : QStringLiteral("\nПодлинность перевода также не подтверждена.")));
        return;
    }
    if (!session_->official) { askConfirmation(1, QStringLiteral("Непроверенный перевод"), QStringLiteral("Подлинность этого перевода не подтверждена. При установке неподписанного или повреждённого пакета возможны проблемы. Всё равно установить?")); return; }
    runInstall(false);
}
void ClientController::runInstall(bool unverified, std::vector<QString> approved) {
    if (!canInstall() || (!session_->official && !unverified)) return;
    const auto session = session_; const auto game = gameFolder_, previous = backupPath_, backupRoot = QDir(dataRoot_).filePath(QStringLiteral("Backups"));
    const bool keepOriginal = recoveryMode() == 2;
    const bool strict = strictTranslationPackage_;
    const auto recorded = operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject();
    const auto steam = strict ? rutool::steamManifest(rutool::launcherGames().first(), game) : QString{};
    installingUnverified_ = unverified; busy_ = true; cancellable_ = true; operationStatus_ = QStringLiteral("Устанавливаем перевод…"); cancel_ = std::make_shared<std::atomic_bool>(false); const auto cancel = cancel_;
    emit changed();
    workWatcher_.setFuture(QtConcurrent::run([this, session, game, previous, backupRoot, approved = std::move(approved), cancel, keepOriginal, strict, recorded, steam]() mutable -> rutool::Result<Work> {
        const auto commitGuard = [&]() -> rutool::Result<void> {
            if (strict && (steam.isEmpty() || rutool::steamManifestValue(steam, QStringLiteral("StateFlags")) != QStringLiteral("4")))
                return std::unexpected(failure(QStringLiteral("Steam изменяет файлы игры. Повторим проверку после завершения.")));
            return rutool::platform::requireGameClosed();
        };
        if (auto ready = commitGuard(); !ready) return std::unexpected(ready.error());
        auto observed = rutool::installationHashes(game, session->package.bundle, cancel); if (!observed) return std::unexpected(observed.error());
        std::vector<QString> originals{session->package.originalHash}, patched{session->package.patchedHash};
        if (session->package.bundle) { originals.push_back(session->package.bundleHashes[3]); originals.push_back(session->package.bundleHashes[4]); patched.push_back(session->package.bundleHashes[1]); patched.push_back(session->package.bundleHashes[2]); }
        if (approved.empty() && *observed != originals && *observed != patched) {
            if (!strict) return Work{{}, {}, {}, false, false, *observed};
            const auto oldFiles = recorded.value(QStringLiteral("Files")).toObject();
            const auto oldOriginals = recorded.value(QStringLiteral("Originals")).toObject();
            const std::array names{QStringLiteral("ExcelDB.db"), QStringLiteral("Excel.zip"), QStringLiteral("resources.assets")};
            for (size_t i = 0; i < observed->size(); ++i) {
                if ((*observed)[i] == originals[i]) continue;
                if (recorded.value(QStringLiteral("Game")).toString() != game ||
                    oldOriginals.value(names[i]).toString() != originals[i] || oldFiles.value(names[i]).toString() != (*observed)[i])
                    return std::unexpected(failure(QStringLiteral("Файлы игры изменились. Обновление перевода отложено.")));
            }
            approved = *observed;
        }
        rutool::InstallationRequest request{game, session->package, backupRoot, previous, approved, approved.empty() ? QString{} : session->package.patchedHash};
        request.originalVerified = session->originalVerified && keepOriginal;
        auto installed = rutool::installPackage(request, [&] {
            const auto ready = commitGuard();
            if (ready) QMetaObject::invokeMethod(this, [this, cancel] {
                if (cancel_ == cancel && busy_) { cancellable_ = false; emit changed(); }
            }, Qt::QueuedConnection);
            return ready;
        }, cancel);
        if (!installed) return std::unexpected(installed.error());
        if (!installed->originalBackup.isEmpty() && !installed->alreadyInstalled) {
            auto cleaned = rutool::pruneOriginalBackups(backupRoot, installed->originalBackup);
            if (!cleaned)
                return Work{{}, QStringLiteral("Перевод установлен. Не удалось удалить одну из прежних резервных копий."), installed->originalBackup, true, false, {}};
        }
        if (session->ownedDownload) QFile::remove(session->package.source);
        return Work{{}, installed->alreadyInstalled ? QStringLiteral("Этот перевод уже установлен. Файлы игры не изменены.") : installed->originalBackup.isEmpty() ? QStringLiteral("Перевод установлен. Для возврата оригинала используйте проверку Steam.") : QStringLiteral("Перевод установлен. Исходная копия сохранена."), installed->originalBackup, true, false, {}};
    }));
}
void ClientController::restoreFiles() {
    if (!canRestore()) return;
    if (recoveryMode() == 1) askConfirmation(5, QStringLiteral("Восстановление Steam"), QStringLiteral("Steam проверит файлы Blue Archive и вернёт изменённые файлы. Продолжить?"));
    else askConfirmation(3, QStringLiteral("Восстановление"), QStringLiteral("Восстановить подтверждённые исходные файлы игры?"));
}
void ClientController::runRestore() {
    if (!canRestore()) return;
    const auto game = gameFolder_, backup = backupPath_;
    busy_ = true; cancellable_ = false; operationStatus_ = QStringLiteral("Восстанавливаем исходные файлы…"); emit changed();
    workWatcher_.setFuture(QtConcurrent::run([game, backup]() -> rutool::Result<Work> {
        auto restored = rutool::restoreOriginal(game, backup); if (!restored) return std::unexpected(restored.error());
        return Work{{}, QStringLiteral("Исходные файлы восстановлены."), {}, false, true, {}};
    }));
}
void ClientController::confirmAction(const QString& token, bool accepted) {
    if (token.isEmpty() || token != confirmationToken_ || busy_) return;
    const auto action = confirmationAction_; confirmationToken_.clear(); confirmationAction_ = 0;
    if (!accepted) { approvedBefore_.clear(); operationStatus_ = QStringLiteral("Операция отменена."); emit changed(); return; }
    if (action == 1) runInstall(true); else if (action == 2) { auto approved = std::move(approvedBefore_); runInstall(installingUnverified_, std::move(approved)); } else if (action == 3) runRestore(); else if (action == 4) runApplicationUpdate(); else if (action == 5) startSteamVerification();
}
QString ClientController::reportCooldown() const {
    const auto next = QDateTime::fromString(operationalSettings_.value(QStringLiteral("ReportNextAllowedAtUtc")).toString(), Qt::ISODateWithMs); const auto seconds = QDateTime::currentDateTimeUtc().secsTo(next);
    return next.isValid() && seconds > 0 ? QStringLiteral("Следующий репорт через %1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0')) : QString{};
}
void ClientController::submitReport(const QString& username, const QString& text, const QString& topic, const QList<QUrl>& urls) {
    if (!operationalStarted_ || sendingReport()) return;
    if (!reportCooldown().isEmpty()) { emit reportSent(false, reportCooldown()); return; }
    const rutool::ReportRequest request{operationalSettings_.value(QStringLiteral("ReportClientId")).toString(), username, text, topic, urls}; const auto cancel = lifetime_;
    reportWatcher_.setFuture(QtConcurrent::run([request, cancel] { return rutool::sendReport(request, cancel); })); emit changed();
}

QString ClientController::localizationState() const {
    if (detectionWatcher_.isRunning() || localizationWatcher_.isRunning() || catalogWatcher_.isRunning()) return QStringLiteral("Проверка файлов…");
    if (gameFolder_.isEmpty()) return QStringLiteral("Не выбрана папка");
    if (!gameValid_) return QStringLiteral("Не найдена игра");
    if (translationUpdateAvailable()) return QStringLiteral("Перевод установлен");
    return checkedLocalization_.isEmpty() ? QStringLiteral("Манифест недоступен") : checkedLocalization_;
}
bool ClientController::translationUpdateAvailable() const {
    if (checkedLocalization_ == QStringLiteral("Обновление доступно")) return true;
    if (!latestTranslation_ || !latestTranslation_->files.isEmpty() || !gameValid_) return false;
    const auto recorded = operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject();
    const auto previous = recorded.value(QStringLiteral("Package")).toString();
    return recorded.value(QStringLiteral("Game")).toString() == gameFolder_ && !previous.isEmpty() && previous != latestTranslation_->sha256;
}
bool ClientController::autoUpdates() const { return premiumActive() && operationalSettings_.value(QStringLiteral("AutoUpdates")).toBool(); }
void ClientController::setAutoUpdates(bool enabled) {
    if (enabled && !premiumActive()) { emit changed(); return; }
    operationalSettings_[QStringLiteral("AutoUpdates")] = enabled; saveOperations(); emit changed();
}
int ClientController::recoveryMode() const {
    return std::clamp(operationalSettings_.value(QStringLiteral("RecoveryMode")).toInt(2), 0, 2);
}
void ClientController::setRecoveryMode(int mode) {
    if (!operationalStarted_ || busy() || restoreWatcher_.isRunning() || mode == recoveryMode() || mode < 0 || mode > 2) return;
    const bool removeBackups = recoveryMode() == 2 && mode != 2;
    operationalSettings_[QStringLiteral("RecoveryMode")] = mode; saveOperations();
    if (removeBackups) {
        const auto root = QDir(dataRoot_).filePath(QStringLiteral("Backups"));
        restoreWatcher_.setFuture(QtConcurrent::run([root]() -> rutool::Result<RestoreWork> {
            auto purged = rutool::pruneOriginalBackups(root, {}, true);
            if (!purged) return std::unexpected(purged.error());
            return RestoreWork{false, QString{}};
        }));
    }
    emit changed();
}
void ClientController::refreshLocalization() {
    if (localizationWatcher_.isRunning()) { localizationAgain_ = true; return; }
    checkedLocalization_.clear();
    if (!gameValid_ || !latestTranslation_ || latestTranslation_->files.isEmpty()) return;
    const auto game = gameFolder_; const auto files = latestTranslation_->files; const auto cancel = lifetime_;
    const auto previous = operationalSettings_.value(QStringLiteral("VerifiedTranslation")).toObject();
    const auto previousFiles = previous.value(QStringLiteral("Files")).toObject();
    const auto previousPackage = previous.value(QStringLiteral("Package")).toString();
    const bool newer = !previousPackage.isEmpty() && previousPackage != latestTranslation_->sha256;
    const bool knownGame = previous.value(QStringLiteral("Game")).toString() == game;
    const auto previousOriginals = knownGame ? previous.value(QStringLiteral("Originals")).toObject() : QJsonObject{};
    localizationWatcher_.setFuture(QtConcurrent::run([this, game, files, cancel, previousFiles, previousOriginals, newer, knownGame] () -> LocalizationCheck {
        qsizetype matched{}, translated{}, older{}, olderTranslated{};
        bool compatible = true;
        for (const auto& file : files) {
            QString path = rutool::gameDatabasePath(game);
            if (file.name == QStringLiteral("Excel.zip")) path = QFileInfo(path).dir().filePath(file.name);
            if (file.name == QStringLiteral("resources.assets")) path = QDir(game).filePath(QStringLiteral("BlueArchive_Data/") + file.name);
            const QFileInfo info(path);
            if (!info.isFile()) { compatible = false; continue; }
            auto found = localizationHashes_.constFind(path);
            QString digest;
            if (found != localizationHashes_.cend() && info.size() == found->size && info.lastModified() == found->modified &&
                info.metadataChangeTime() == found->changed) digest = found->hash;
            else {
                const auto hashed = rutool::hashFile(path, cancel);
                if (!hashed) return {QStringLiteral("Не удалось проверить файлы")};
                const QFileInfo after(path);
                if (info.size() != after.size() || info.lastModified() != after.lastModified() ||
                    info.metadataChangeTime() != after.metadataChangeTime()) return {QStringLiteral("Steam изменяет файлы игры")};
                digest = *hashed;
                if (localizationHashes_.size() >= 24) localizationHashes_.clear();
                localizationHashes_.insert(path, {info.size(), info.lastModified(), info.metadataChangeTime(), digest});
            }
            if (digest == file.patched) { ++matched; if (file.patched != file.original) ++translated; }
            const bool oldPatch = digest == previousFiles.value(file.name).toString();
            if (oldPatch) { ++older; if (digest != file.original) ++olderTranslated; }
            compatible &= digest == file.original || (oldPatch && previousOriginals.value(file.name).toString() == file.original);
        }
        if (matched == files.size() && translated > 0)
            return {QStringLiteral("Перевод установлен"), compatible};
        const bool recognizedPrevious = olderTranslated > 0 && older == previousFiles.size();
        if (newer && (knownGame || recognizedPrevious))
            return {QStringLiteral("Обновление доступно"), compatible, recognizedPrevious};
        if (translated > 0 || olderTranslated > 0) return {QStringLiteral("Перевод установлен частично"), compatible};
        return {QStringLiteral("Перевод не установлен"), compatible};
    }));
}
void ClientController::launchGame() {
    if (!gameValid_ || busy() || gameLaunchBlocked_) return;
    const auto running = rutool::platform::gameRunning();
    if (!running) { operationStatus_ = running.error().message; emit changed(); return; }
    gameLaunchBlocked_ = true;
    emit changed();
    if (!*running && !QDesktopServices::openUrl(QUrl(QStringLiteral("steam://rungameid/") + rutool::launcherGames().first().appId))) {
        gameLaunchBlocked_ = false;
        operationStatus_ = QStringLiteral("Не удалось запустить Steam."); emit changed();
        return;
    }
    QObject::disconnect(&gameLaunchPoll_, &QTimer::timeout, this, nullptr);
    QElapsedTimer wait;
    wait.start();
    connect(&gameLaunchPoll_, &QTimer::timeout, this, [this, wait, seen = *running]() mutable {
        const auto running = rutool::platform::gameRunning();
        if (!running) return;
        if (*running) { seen = true; return; }
        if (!seen && !wait.hasExpired(45'000)) return;
        gameLaunchPoll_.stop();
        gameLaunchBlocked_ = false;
        emit changed();
    });
    gameLaunchPoll_.start(1000);
}
void ClientController::startSteamVerification(bool forTranslation) {
    if (forTranslation ? busy() : (!canRestore() || recoveryMode() != 1)) return;
    const auto entry = rutool::launcherGames().first();
    const auto path = rutool::steamManifest(entry, gameFolder_);
    constexpr auto steamWorkFlags = 128U | 256U | 512U | 1024U | 2048U | 4096U | 65536U;
    const bool alreadyWorking = (rutool::steamManifestValue(path, QStringLiteral("StateFlags")).toUInt() & steamWorkFlags) != 0;
    if (path.isEmpty() || ((!forTranslation || !alreadyWorking) && !QDesktopServices::openUrl(QUrl(QStringLiteral("steam://validate/") + entry.appId)))) {
        operationStatus_ = QStringLiteral("Не удалось запустить проверку. Проверьте папку установки и клиент Steam."); emit changed(); return;
    }
    steamVerifying_ = true; operationStatus_ = QStringLiteral("Steam проверяет целостность файлов…"); emit changed();
    auto* timer = new QTimer(this);
    auto elapsed = std::make_shared<QElapsedTimer>(); elapsed->start();
    connect(timer, &QTimer::timeout, this, [this, timer, path, elapsed, forTranslation, observed = alreadyWorking]() mutable {
        bool valid = false;
        const auto flags = rutool::steamManifestValue(path, QStringLiteral("StateFlags")).toUInt(&valid);
        if (valid && (flags & steamWorkFlags) != 0) observed = true;
        const bool completed = observed && valid && flags == 4U;
        const bool timedOut = elapsed->hasExpired(observed ? 45 * 60 * 1000 : 90 * 1000);
        if (!completed && !timedOut) return;
        timer->stop(); timer->deleteLater(); steamVerifying_ = false;
        operationStatus_ = completed ? QStringLiteral("Steam завершил проверку. Сверяем файлы…")
            : QStringLiteral("Steam не подтвердил завершение проверки. Проверьте состояние в Steam.");
        manualTranslationUpdate_ = forTranslation;
        refreshLocalization();
        if (!forTranslation) refreshRestore();
        emit changed();
    });
    timer->start(1000);
}
