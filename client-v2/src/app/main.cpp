#include "ClientController.hpp"
#include "LauncherArtwork.hpp"
#include "UiState.hpp"
#include <rutool/platform/Runtime.hpp>
#include <QDir>
#include <QCryptographicHash>
#include <QApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMenu>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QWindow>

#ifdef RUTOOL_NATIVE_PAYLOAD
extern "C" __declspec(dllexport) int rutoolMain(int argc, char* argv[]) {
    const auto payload = QDir(rutool::platform::applicationRoot()).filePath(QStringLiteral("app"));
    for (const auto* name : {"QT_QPA_PLATFORM_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH", "QT_QUICK_CONTROLS_CONF", "QML_DISK_CACHE_PATH"}) qunsetenv(name);
    const auto plugins = QDir(payload).filePath(QStringLiteral("plugins"));
    qputenv("QT_PLUGIN_PATH", plugins.toUtf8());
    QCoreApplication::setLibraryPaths({plugins});
#else
int main(int argc, char* argv[]) {
#endif
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("RuTool 2 Preview"));
    QCoreApplication::setOrganizationName(QStringLiteral("RuTool"));
    QCoreApplication::setApplicationVersion(QStringLiteral(RUTOOL_APP_VERSION));
    app.setWindowIcon(QIcon(QStringLiteral(":/assets/RuTool.ico")));
    const auto arguments = app.arguments();
    const auto profileIndex = arguments.indexOf(QStringLiteral("--profile-dir"));
    const QString profile = profileIndex >= 0 ? arguments.value(profileIndex + 1) : QString{};
    if (profileIndex >= 0 && !QDir::isAbsolutePath(profile)) return 2;
    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    const bool launchInTray = arguments.contains(QStringLiteral("--tray"));
    const QDir instanceDir(profile.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : profile);
    QDir().mkpath(instanceDir.absolutePath());
    const auto instanceId = QStringLiteral("RuTool-") + QString::fromLatin1(QCryptographicHash::hash(instanceDir.absolutePath().toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    QLockFile instanceLock(instanceDir.filePath(QStringLiteral("launcher.lock")));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock() && instanceLock.error() == QLockFile::LockFailedError) {
        if (!launchInTray) {
            QLocalSocket existing;
            existing.connectToServer(instanceId);
            existing.waitForConnected(1000);
        }
        return 0;
    }
    QLocalServer instance;
    instance.setSocketOptions(QLocalServer::UserAccessOption);
    if (instanceLock.isLocked()) instance.listen(instanceId);
    app.setQuitOnLastWindowClosed(!trayAvailable && !launchInTray);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    ClientController controller;
    UiState uiState(instanceDir.filePath(QStringLiteral("settings.ini")), true);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &uiState, &UiState::saveWindow);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("trayAvailable"), trayAvailable}, {QStringLiteral("startHidden"), launchInTray},
                                 {QStringLiteral("operationalDataRoot"), profile}});
    engine.addImageProvider(QStringLiteral("launcher-artwork"), new LauncherArtwork);
#ifdef RUTOOL_NATIVE_PAYLOAD
    engine.addImportPath(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("app/qml")));
#endif
    QObject::connect(&engine, &QQmlEngine::warnings, &app, [&controller](const QList<QQmlError>& errors) {
        for (const auto& error : errors) controller.recordRuntimeError(error.toString());
    });
    engine.rootContext()->setContextProperty(QStringLiteral("client"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("uiState"), &uiState);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(2); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("RuTool.App"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) return 2;
    QMenu trayMenu;
    QSystemTrayIcon tray(app.windowIcon());
    QTimer trayAvailability;
    auto* window = qobject_cast<QWindow*>(engine.rootObjects().first());
    if (window) {
        const auto openWindow = [window, &controller] {
            controller.setInTray(false);
            window->showNormal();
            window->raise();
            window->requestActivate();
        };
        QObject::connect(&instance, &QLocalServer::newConnection, window, [&instance, openWindow] {
            while (auto* socket = instance.nextPendingConnection()) socket->deleteLater();
            openWindow();
        });
        if (!trayAvailable && !launchInTray) return app.exec();
        tray.setToolTip(QStringLiteral("RuTool"));
        tray.setContextMenu(&trayMenu);
        trayMenu.addAction(QStringLiteral("Открыть RuTool"), window, openWindow);
        auto* quit = trayMenu.addAction(QStringLiteral("Выход"), window, [window] {
            window->setProperty("exitConfirmed", true);
            QCoreApplication::quit();
        });
        QObject::connect(&controller, &ClientController::changed, quit, [&controller, quit] { quit->setEnabled(!controller.busy()); });
        QObject::connect(&tray, &QSystemTrayIcon::activated, window, [openWindow](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) openWindow();
        });
        QObject::connect(&tray, &QSystemTrayIcon::messageClicked, window, openWindow);
        QObject::connect(&controller, &ClientController::translationPublished, &tray, [&tray](const QString& version) {
            tray.showMessage(QStringLiteral("RuTool · Новый перевод"), QStringLiteral("Вышла версия %1 перевода Blue Archive.").arg(version));
        });
        const auto enterTray = [window, &tray, &controller] {
            tray.show();
            window->hide();
            controller.setInTray(true);
        };
        QObject::connect(&controller, &ClientController::trayRequested, window, enterTray);
        QObject::connect(window, &QWindow::visibilityChanged, &tray, [window, enterTray](QWindow::Visibility visibility) {
            if (visibility != QWindow::Minimized || !QSystemTrayIcon::isSystemTrayAvailable()) return;
            QTimer::singleShot(0, window, [window, enterTray] {
                if (window->visibility() == QWindow::Minimized) enterTray();
            });
        });
        if (launchInTray) {
            enterTray();
            if (!trayAvailable) {
                QObject::connect(&trayAvailability, &QTimer::timeout, window, [&trayAvailability, window] {
                    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
                    window->setProperty("trayAvailable", true);
                    trayAvailability.stop();
                });
                trayAvailability.start(1000);
            }
        }
    }
    return app.exec();
}
