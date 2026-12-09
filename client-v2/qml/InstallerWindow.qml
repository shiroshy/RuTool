import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Window

ApplicationWindow {
    id: window
    objectName: "installerWindow"
    width: 1100; height: 825; minimumWidth: 940; minimumHeight: 700
    visible: false
    property bool startHidden: false
    property bool trayAvailable: false
    property bool exitConfirmed: false
    property string operationalDataRoot: ""
    function minimizeLauncher() {
        if (trayAvailable) client.requestTray()
        else window.showMinimized()
    }
    title: "RuTool"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: Theme.color("#e6f3ff")
    font.family: "Segoe UI"; font.pixelSize: 15
    property string statusOverride: ""
    readonly property bool packagePending: client.packagePending
    readonly property bool packageDownloading: client.packageDownloading
    readonly property bool working: client.busy
    readonly property bool packageError: client.packageError
    readonly property bool packageChosen: client.hasPackage
    onWorkingChanged: if (working) statusOverride = ""
    readonly property color chromeColor: Theme.color("#f6faff")
    readonly property real backdropProgress: Math.max(disclaimer.progress, translations.progress, report.progress)
    property string preferredRelease: ""
    readonly property var preferredVersion: client.premiumReleases.find(release => release.id === preferredRelease)
    function openCatalog() {
        client.loadCatalog()
        client.loadPremiumCatalog()
        translations.show()
    }
    function runPrimaryAction() {
        if (window.working) return
        if (!client.gameValid) gamePicker.open()
        else if (client.translationUpdateAvailable && !window.preferredRelease.length) client.updateTranslation()
        else if (client.canInstall) client.installTranslation()
        else if (window.preferredRelease === "main" || window.preferredVersion) client.downloadAndInstallVersion(window.preferredRelease)
        else if (client.localizationState === "Перевод установлен" && !client.translationUpdateAvailable) client.launchGame()
        else if (client.primaryRelease.id) client.downloadAndInstallVersion()
        else openCatalog()
    }
    FileDialog {
        id: logPicker; title: "Сохранить подробный лог ошибки"; fileMode: FileDialog.SaveFile
        nameFilters: ["Диагностический лог (*.txt)"]; defaultSuffix: "txt"
        onAccepted: client.exportLog(selectedFile)
    }
    function saveErrorLog() {
        logPicker.parentWindow = window
        logPicker.currentFile = client.suggestedLogFile()
        logPicker.open()
    }
    Connections {
        target: client
        function onConfirmationRequested(token, heading, message) {
            confirmation.token = token; confirmation.heading = heading; confirmation.message = message; confirmation.show()
        }
        function onLogExported(url, ok, message) {
            window.statusOverride = message
            if (ok) report.addDiagnostic(url)
        }
    }
    FileDialog {
        id: packagePicker; title: "Выберите файл .rut"; nameFilters: ["Пакет RuTool (*.rut)"]
        onAccepted: { window.statusOverride = ""; client.inspectPackage(selectedFile) }
    }
    FolderDialog { id: gamePicker; title: "Выберите папку Blue Archive"; onAccepted: client.chooseGameFolder(selectedFolder) }
    CreditsWindow { id: credits; transientParent: window; entries: client.credits; onOpenedChanged: if (opened) client.refreshContent() }
    DisclaimerWindow { id: disclaimer; transientParent: window; onAgreementRequested: license.show(); onConsentGiven: uiState.acceptAgreement(client.licenseHash) }
    TextContentPanel { id: faq; objectName: "faqPanel"; transientParent: window; heading: "FAQ"; body: client.faqText }
    TextContentPanel { id: license; objectName: "licensePanel"; transientParent: window; heading: "Лицензия Apache-2.0"; body: client.licenseText; z: 60 }
    Connections {
        target: client
        function onContentChanged() {
            if (window.visible && !uiState.hasAcceptedAgreement(client.licenseHash)) disclaimer.showMandatory()
        }
    }
    ReportWindow { id: report; transientParent: window; onExportLogRequested: window.saveErrorLog() }
    TranslationsWindow {
        id: translations
        transientParent: window
        primaryRelease: client.primaryRelease.id ? client.primaryRelease : null
        releases: client.premiumReleases
        loadingScreensAvailable: client.loadingScreensAvailable
        gameReady: client.gameValid
        selectionMode: true
        chosenId: window.preferredRelease
        addonRunning: client.addonInProgress
        addonProgress: client.downloadProgress
        addonStatus: client.addonStatus
        onVersionSelected: releaseId => { window.preferredRelease = releaseId; translations.close() }
        onLoadingScreensRequested: client.downloadAndInstallLoadingScreens()
        onManualRequested: packagePicker.open()
        onDownloadRequested: function(releaseId) { translations.close(); client.downloadTranslation(releaseId) }
        onCodeRequested: { translations.close(); boostyDialog.show() }
    }
    BoostyWindow { id: boostyDialog; transientParent: window }
    ConfirmationWindow { id: confirmation; transientParent: window; z: 65 }
    onClosing: event => {
        if (exitConfirmed) return
        event.accepted = false
        closeChoice.open()
    }
    Dialog {
        id: closeChoice
        objectName: "closeChoice"
        modal: true
        anchors.centerIn: Overlay.overlay
        padding: 19
        width: 412
        background: LegacySurface { radius: 12 }
        contentItem: ColumnLayout {
            spacing: 13
            LegacyText {
                Layout.fillWidth: true
                text: "Закрыть RuTool?"; font.pixelSize: 20; font.bold: true
                horizontalAlignment: Text.AlignHCenter
            }
            RowLayout {
                Layout.fillWidth: true
                uniformCellSizes: true
                spacing: 8
                LegacyButton {
                    Layout.fillWidth: true
                    text: "Выйти из приложения"
                    enabled: !window.working
                    onClicked: { window.exitConfirmed = true; closeChoice.close(); Qt.quit() }
                }
                LegacyButton {
                    Layout.fillWidth: true
                    text: "Свернуть в трей"
                    visible: window.trayAvailable
                    primary: true
                    onClicked: { closeChoice.close(); window.minimizeLauncher() }
                }
            }
        }
    }
    Component.onCompleted: {
        uiState.restoreWindow(window)
        visible = !startHidden
        if (visible && !uiState.hasAcceptedAgreement(client.licenseHash)) disclaimer.showMandatory()
        client.refreshContent()
        client.start(operationalDataRoot)
    }
    onVisibleChanged: if (visible && startHidden && !uiState.hasAcceptedAgreement(client.licenseHash)) disclaimer.showMandatory()

    Rectangle {
        id: settings
        objectName: "settingsWindow"
        property bool opened: false
        function show() { opened = !opened }
        function close() { opened = false }
        anchors.top: parent.top; anchors.topMargin: 63
        anchors.right: parent.right; anchors.rightMargin: 24
        width: 465
        height: opened ? settingsContent.implicitHeight + 36 : 0
        opacity: opened ? 1 : 0
        enabled: opened && !boostyDialog.visible
        visible: opacity > 0
        radius: 12; color: window.chromeColor; border.color: Theme.color("#a4c6df"); clip: true
        z: 38
        Behavior on height { NumberAnimation { duration: 215; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 170 } }

        ColumnLayout {
            id: settingsContent
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 19
            spacing: 11

            LegacyText { text: "Настройки"; font.pixelSize: 20; font.bold: true }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16; rowSpacing: 10

                LegacyText { text: "Автообновления"; font.pixelSize: 15 }
                LauncherToggle {
                    Layout.fillWidth: true
                    checked: client.autoUpdates
                    enabled: client.premiumActive
                    activeLabel: "Включены"; inactiveLabel: client.premiumActive ? "Выключены" : "Только Premium"
                    Accessible.name: "Автообновления"
                    onToggled: client.autoUpdates = checked
                }
                LegacyText { text: "Автозапуск"; font.pixelSize: 15 }
                LauncherToggle {
                    objectName: "autoStartToggle"
                    Layout.fillWidth: true
                    enabled: window.trayAvailable
                    checked: uiState.autoStart
                    activeLabel: "Включён"; inactiveLabel: "Выключен"
                    Accessible.name: "Автозапуск RuTool в трее"
                    onToggled: uiState.autoStart = checked
                }
                LegacyText { text: "Тема"; font.pixelSize: 15 }
                LauncherToggle {
                    objectName: "themeToggle"
                    Layout.fillWidth: true
                    checked: Theme.dark
                    activeLabel: "Тёмная"; inactiveLabel: "Светлая"
                    Accessible.name: "Тема"
                    onToggled: uiState.darkTheme = checked
                }
                LegacyText { text: "Восстановление"; font.pixelSize: 15 }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 9
                    RecoverySelector {
                        Layout.preferredWidth: implicitWidth
                        currentIndex: client.recoveryMode
                        enabled: !window.working
                        onSelected: index => client.recoveryMode = index
                    }
                    LegacyButton {
                        objectName: "restoreButton"
                        text: "Запустить"
                        hint: "Восстановить файлы игры"
                        enabled: client.canRestore
                        onClicked: { settings.close(); client.restoreFiles() }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 7
                LegacyButton {
                    objectName: "boostyButton"
                    Layout.fillWidth: true
                    text: "Код boosty"
                    enabled: !window.working
                    hint: client.premiumStatus
                    onClicked: { settings.close(); boostyDialog.show() }
                }
                LegacyButton {
                    objectName: "choosePackage"
                    Layout.fillWidth: true
                    text: "Ручная установка"
                    enabled: !window.working
                    onClicked: { settings.close(); packagePicker.open() }
                }
                LegacyButton {
                    objectName: "chooseGame"
                    Layout.fillWidth: true
                    text: "Папка игры"
                    hint: client.gameFolder
                    enabled: !window.working
                    onClicked: { settings.close(); gamePicker.open() }
                }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 37.5
        visible: settings.opened
        onPressed: mouse => {
            const position = settings.mapFromItem(parent, mouse.x, mouse.y)
            if (settings.contains(position)) {
                mouse.accepted = false
                return
            }
            settings.close()
        }
    }

    Item {
        id: mainContent
        anchors.fill: parent
        anchors.margins: 1
        layer.enabled: window.backdropProgress > 0 && GraphicsInfo.api !== GraphicsInfo.Software
        layer.effect: MultiEffect {
            autoPaddingEnabled: false
            blurEnabled: true
            blurMax: 16
            blur: window.backdropProgress * 0.45
        }
        enabled: !disclaimer.visible && !report.visible && !credits.visible && !translations.visible
                 && !boostyDialog.visible && !faq.visible && !license.visible && !confirmation.visible

        Item {
            id: header
            objectName: "launcherHeader"
            width: parent.width
            height: 72
            z: 1

            MouseArea {
                anchors.fill: parent
                onPressed: window.startSystemMove()
                onDoubleClicked: window.visibility = window.visibility === Window.Maximized ? Window.Windowed : Window.Maximized
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 6
                spacing: 10
                Rectangle {
                    objectName: "brandPlate"
                    Layout.preferredWidth: brand.implicitWidth + 24
                    Layout.preferredHeight: 48
                    radius: 7
                    color: Theme.color("#eaf6faff")
                    border.color: Theme.border
                    RowLayout {
                        id: brand
                        anchors.centerIn: parent
                        spacing: 10
                        Shape {
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 18
                            ShapePath {
                                strokeWidth: 0; strokeColor: "transparent"; fillColor: Theme.color("#1464b9")
                                PathSvg { path: "M0,18 L12,0 21,0 9,18 Z M15,18 L27,0 36,0 24,18 Z" }
                            }
                        }
                        LegacyText { id: brandName; Layout.alignment: Qt.AlignBaseline; text: "RuTool"; color: Theme.text; font.pixelSize: 30; font.weight: Font.Black; font.italic: true }
                        LegacyText {
                            objectName: "versionLabel"
                            Layout.alignment: Qt.AlignBaseline
                            text: "v" + client.applicationVersion
                            color: Theme.muted
                            font.pixelSize: 14
                            HoverHandler { id: versionHover; enabled: mainContent.enabled }
                            ToolTip.visible: mainContent.enabled && versionHover.hovered
                            ToolTip.text: "Версия установленной программы"
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                LegacyButton {
                    objectName: "applicationUpdateButton"
                    visible: !!client.applicationUpdateVersion
                    enabled: !window.working
                    font.pixelSize: 13
                    text: "Обновить до " + client.applicationUpdateVersion
                    onClicked: client.requestApplicationUpdate()
                }
                Row {
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 10
                    spacing: 4
                    Repeater {
                        model: [{ label: "Настройки", name: "settingsButton" },
                                { label: "Свернуть", name: "minimizeButton" },
                                { label: "Закрыть", name: "closeButton" }]
                        LegacyButton {
                            id: windowButton
                            required property int index
                            required property var modelData
                            readonly property bool closingButton: index === 2
                            readonly property bool closeHovered: closingButton && hovered
                            objectName: modelData.name
                            width: 32; height: 32
                            padding: 0
                            leftPadding: 0; rightPadding: 0
                            hint: modelData.label
                            Accessible.name: hint
                            ink: closeHovered ? "white" : enabled ? Theme.text : Theme.muted
                            normalEdge: Theme.border
                            surfaceFirst: closeHovered ? "#b4243f" : Theme.color("#f8ffffff")
                            surfaceLast: closeHovered ? surfaceFirst : Theme.color("#eef1f9ff")
                            onClicked: {
                                if (closingButton) window.close()
                                else if (index === 1) window.minimizeLauncher()
                                else settings.show()
                            }
                            contentItem: Item {
                                Rectangle {
                                    objectName: "minimizeIcon"
                                    visible: windowButton.index === 1
                                    anchors.centerIn: parent
                                    width: 10; height: 2; radius: 1
                                    color: windowButton.ink
                                }
                                Image {
                                    objectName: "settingsIcon"
                                    visible: windowButton.index === 0
                                    anchors.centerIn: parent
                                    width: 18; height: width
                                    fillMode: Image.PreserveAspectFit
                                    source: Theme.dark ? "qrc:/assets/settings-sliders-dark.svg" : "qrc:/assets/settings-sliders.svg"
                                }
                                LegacyIcon {
                                    objectName: "closeIcon"
                                    visible: windowButton.closingButton
                                    anchors.centerIn: parent
                                    kind: "close"
                                    width: 10; height: width
                                    lineWidth: 1.6
                                    stroke: windowButton.ink
                                }
                            }
                        }
                    }
                }
            }
        }

        LegacyText {
            objectName: "installationCount"
            anchors.top: header.bottom
            anchors.left: gameRail.right
            anchors.leftMargin: 13
            anchors.topMargin: -9
            z: 3
            text: "Установок: " + client.installationCount
            font.pixelSize: 13
            color: Theme.muted
        }
        Item {
            id: gameRail
            width: 72
            anchors.top: header.bottom; anchors.bottom: footer.top
            z: 2
            property int selectedGame: 0
            Rectangle {
                anchors.right: parent.right; anchors.top: parent.top
                width: 15; height: 15
                color: Theme.color("#e2f2ff")
            }
            Shape {
                anchors.fill: parent
                antialiasing: true
                ShapePath {
                    fillColor: window.chromeColor
                    strokeWidth: 0; strokeColor: "transparent"
                    startX: 0; startY: 0
                    PathLine { x: gameRail.width - 15; y: 0 }
                    PathQuad { x: gameRail.width; y: 15; controlX: gameRail.width; controlY: 0 }
                    PathLine { x: gameRail.width; y: gameRail.height }
                    PathLine { x: 0; y: gameRail.height }
                    PathLine { x: 0; y: 0 }
                }
            }
            Column {
                id: gameList
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top; anchors.topMargin: 13; spacing: 3
                readonly property point sceneOrigin: Qt.point(mainContent.x + gameRail.x + x,
                                                              mainContent.y + gameRail.y + y)
                Repeater {
                    model: [{ title: "Blue Archive", image: "image://launcher-artwork/game-icon" }]
                    delegate: AbstractButton {
                        id: gameButton
                        required property int index
                        required property var modelData
                        width: 56; height: width
                        padding: 0
                        hoverEnabled: true
                        checked: gameRail.selectedGame === index
                        Accessible.name: modelData.title
                        ToolTip.visible: hovered; ToolTip.text: modelData.title
                        onClicked: gameRail.selectedGame = index
                        background: null
                        contentItem: Item {
                            Image {
                                objectName: "gameIcon"
                                readonly property real pixelRatio: Screen.devicePixelRatio
                                readonly property real sceneX: gameList.sceneOrigin.x + gameButton.x + parent.x + parent.width / 2
                                readonly property real sceneY: gameList.sceneOrigin.y + gameButton.y + parent.y + parent.height / 2
                                // Keep the center on a device-pixel boundary while the rounded texture scales.
                                anchors.centerIn: parent
                                anchors.alignWhenCentered: false
                                anchors.horizontalCenterOffset: Math.round(sceneX * pixelRatio) / pixelRatio - sceneX
                                anchors.verticalCenterOffset: Math.round(sceneY * pixelRatio) / pixelRatio - sceneY
                                width: 50; height: width
                                source: gameButton.modelData.image
                                sourceSize: Qt.size(224, 224)
                                mipmap: true; smooth: true
                                scale: gameButton.down ? .94 : gameButton.hovered ? 1.12 : 1
                                Behavior on scale {
                                    NumberAnimation { duration: 175; easing.type: Easing.OutCubic }
                                }
                            }
                        }
                    }
                }
            }
            LegacyButton {
                id: account
                objectName: "accountButton"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom; anchors.bottomMargin: 15
                width: 42; height: width
                text: client.portalAccount.signedIn ? client.portalAccount.displayName.slice(0, 1).toUpperCase() : "?"
                ink: "#215174"
                readonly property string accountName: client.portalAccount.signedIn ? client.portalAccount.displayName : "Войти в BlueHalo"
                hint: restrictionHover.hovered ? "" : accountName
                Accessible.name: accountName; font.pixelSize: 21
                background: Rectangle {
                    radius: 21; border.color: "#80b9d7"
                    color: account.hovered ? "#c4ebff" : "#e4f3fa"
                    Behavior on color { ColorAnimation { duration: 150 } }
                }
                Rectangle {
                    objectName: "accountRestrictionBadge"
                    visible: supportChat.authenticated && supportChat.operatorRestricted
                    enabled: visible
                    anchors.right: parent.right; anchors.rightMargin: -2
                    anchors.top: parent.top; anchors.topMargin: -2
                    width: 16; height: width; radius: width / 2
                    antialiasing: true
                    color: "#ffd453"; border.color: "#a66f08"
                    Accessible.name: "Учетная запись ограничена."
                    LegacyText {
                        anchors.centerIn: parent
                        text: "!"; color: "#543706"; font.pixelSize: 12; font.bold: true
                    }
                    HoverHandler { id: restrictionHover }
                    ToolTip.visible: restrictionHover.hovered
                    ToolTip.text: "Учетная запись ограничена."
                }
                onClicked: { client.portalAccount.clearMessage(); loginPanel.open() }
            }
        }

        Rectangle {
            id: hero
            objectName: "launcherHero"
            color: window.chromeColor
            anchors.top: parent.top
            anchors.bottom: actions.top
            anchors.left: gameRail.right; anchors.right: parent.right
            clip: true

            ThemedBackground {
                objectName: "mainBackground"
                anchors.fill: parent
                verticalAlignment: Image.AlignBottom
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.color("#e8e9f6ff") }
                    GradientStop { position: 0.43; color: Theme.color("#a8e6f3ff") }
                    GradientStop { position: 1; color: Theme.color("#12e6f3ff") }
                }
            }
            Item {
                anchors.left: parent.left; anchors.leftMargin: 38
                anchors.bottom: parent.bottom; anchors.bottomMargin: 48
                width: Math.min(hero.width * .49, 500); height: width * .376
                Image {
                    id: gameLogo
                    objectName: "gameLogo"
                    anchors.fill: parent
                    source: "image://launcher-artwork/logo-light"
                    sourceSize: Qt.size(1024, 384)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true; smooth: true; mipmap: true
                    Accessible.name: "Blue Archive Russian Localization"
                    layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
                    layer.effect: MultiEffect {
                        shadowEnabled: true
                        shadowColor: "#f9feff"; shadowOpacity: .66 * (1 - Theme.mix)
                        shadowHorizontalOffset: 0; shadowVerticalOffset: 0
                        shadowBlur: .15; shadowScale: 1.006
                    }
                }
                Image {
                    objectName: "darkGameLogo"
                    anchors.fill: gameLogo
                    source: "image://launcher-artwork/logo-dark"
                    sourceSize: gameLogo.sourceSize
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true; smooth: true; mipmap: true
                    opacity: Theme.mix
                }
                LegacyText {
                    objectName: "steamVersion"
                    x: gameLogo.width * .224
                    y: gameLogo.height * .46 - height + 13
                    text: "Steam ver."
                    color: Theme.color("#405e7e"); font.pixelSize: 16
                }
            }
            LauncherNews {
                objectName: "launcherNews"
                anchors.right: parent.right; anchors.rightMargin: 28
                anchors.bottom: parent.bottom; anchors.bottomMargin: 11
                width: Math.min(392, parent.width * .43)
                height: width * 9 / 19 + 26
                items: client.launcherNews
                onRetryRequested: client.refreshNews()
            }
        }

        Rectangle {
            id: actions
            objectName: "actions"
            anchors.bottom: footer.top
            anchors.left: gameRail.right; anchors.right: parent.right
            height: 110
            color: window.chromeColor

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 32
                anchors.rightMargin: 32
                spacing: 16
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    LegacyText {
                        Layout.fillWidth: true
                        objectName: "gameLocalizationState"
                        text: client.localizationState
                        color: Theme.color("#075995")
                        font.pixelSize: 17; font.weight: Font.DemiBold
                    }
                    LegacyText {
                        objectName: "trustTitle"
                        Layout.fillWidth: true
                        visible: window.packagePending || window.packageError || window.packageChosen
                        text: window.packagePending ? (window.packageDownloading ? "Скачиваем файл…" : "Проверяем пакет…")
                              : window.packageError ? "Ошибка пакета"
                              : client.officialPackage ? "Подпись подтверждена" : "Подпись не подтверждена"
                        color: window.packageError ? Theme.color("#a3314a") : Theme.color("#075995")
                        font.pixelSize: 13; font.weight: Font.DemiBold
                    }
                    LegacyText {
                        id: operationStatus
                        Layout.fillWidth: true
                        text: (window.working ? client.operationStatus : window.statusOverride || client.operationStatus) || (window.packageChosen || window.packageError ? client.packageStatus : "Готово к работе.")
                        color: Theme.muted
                        font.pixelSize: 14
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        HoverHandler { id: statusHover }
                        ToolTip.visible: mainContent.enabled && statusHover.hovered && truncated
                        ToolTip.text: text
                    }
                    LauncherProgress {
                        objectName: "operationProgress"
                        visible: window.working && !client.addonInProgress
                        Layout.fillWidth: true
                        Layout.maximumWidth: 360
                        indeterminate: !window.packageDownloading && client.downloadProgress < 0
                        value: Math.max(0, client.downloadProgress)
                        Accessible.name: operationStatus.text
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: 236
                    Layout.minimumWidth: 236
                    Layout.maximumWidth: 236
                    spacing: 6
                    LauncherAction {
                        id: primaryAction
                        objectName: "installButton"
                        Layout.preferredWidth: 236
                        Layout.preferredHeight: 54
                        enabled: !window.working && !client.gameLaunchBlocked && client.localizationState !== "Проверка файлов…" && (!client.gameValid || !window.packageChosen || client.canInstall)
                        text: window.working ? (client.steamVerifying ? "Проверка" : window.packageDownloading ? "Загрузка" : "Обработка")
                            : !client.gameValid ? "Выбрать"
                            : client.translationUpdateAvailable && !window.preferredRelease.length ? "Обновить"
                            : window.packageChosen ? "Установить"
                            : window.preferredRelease.length ? "Установить"
                            : client.localizationState === "Перевод установлен" ? "Играть"
                            : client.localizationState === "Перевод установлен частично" ? "Исправить" : "Установить"
                        font.pixelSize: 19; font.weight: Font.DemiBold
                        onClicked: window.runPrimaryAction()
                    }
                    LauncherAction {
                        objectName: "serverPackage"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 27
                        neutral: true
                        text: window.working ? "Отменить" : "Выбрать версию"
                        font.pixelSize: 12
                        hint: window.working ? "" : window.preferredRelease === "main" ? "Основной перевод · Premium"
                            : window.preferredVersion?.name ?? "Актуальная версия"
                        enabled: !window.working || client.canCancel
                        onClicked: {
                            if (window.working) client.cancel()
                            else window.openCatalog()
                        }
                    }
                }
            }
        }

        Rectangle {
            id: footer
            objectName: "footer"
            anchors.bottom: parent.bottom
            width: parent.width
            height: 49
            color: window.chromeColor
            Rectangle { width: parent.width; height: 1; color: Theme.color("#cbddeb") }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 23
                spacing: 9
                Item {
                    Layout.preferredWidth: reportButton.x + reportButton.width
                    Layout.preferredHeight: supportButton.height
                    LegacyButton {
                        id: infoButton
                        objectName: "disclaimerButton"
                        width: 28; height: 28
                        anchors.verticalCenter: parent.verticalCenter
                        chrome: true
                        hint: "Открыть дисклеймер"
                        Accessible.name: hint
                        background: null
                        contentItem: Image {
                            source: Theme.dark ? "qrc:/assets/information-dark.svg" : "qrc:/assets/information.svg"
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                        onClicked: { disclaimer.mandatory = false; disclaimer.show() }
                    }
                    FooterPill {
                        id: supportButton
                        objectName: "supportButton"
                        x: infoButton.width - overlap
                        anchors.verticalCenter: parent.verticalCenter
                        width: 126
                        previousRadius: infoButton.width / 2
                        text: "Поддержка"
                        highlighted: supportChat.opened
                        onClicked: { report.close(); supportChat.opened = !supportChat.opened }
                    }
                    FooterPill {
                        id: reportButton
                        objectName: "reportButton"
                        x: supportButton.x + supportButton.width - overlap
                        anchors.verticalCenter: parent.verticalCenter
                        width: 151
                        previousRadius: supportButton.height / 2 - supportButton.edge
                        text: "Отправить репорт"
                        highlighted: report.opened
                        onClicked: { supportChat.opened = false; report.show() }
                    }
                }
                Item { Layout.fillWidth: true }
                LegacyButton { objectName: "faqButton"; text: "FAQ"; link: true; font.pixelSize: 13; onClicked: faq.show() }
                LegacyButton { text: "На чай"; link: true; font.pixelSize: 13; onClicked: Qt.openUrlExternally("https://boosty.to/shizukax") }
                LegacyButton { objectName: "creditsButton"; text: "Credits"; link: true; font.pixelSize: 13; onClicked: credits.show() }
                LegacyButton { text: "Telegram ↗"; link: true; font.pixelSize: 13; onClicked: Qt.openUrlExternally("https://t.me/bluearchive_ru") }
                LegacyButton { text: "Discord ↗"; link: true; font.pixelSize: 13; onClicked: Qt.openUrlExternally("https://discord.gg/yZUcSD7KPe") }
            }
        }
    }
    LauncherChat {
        id: supportChat
        objectName: "launcherSupportChat"
        z: 37
        anchors.left: parent.left; anchors.leftMargin: 16
        anchors.bottom: parent.bottom; anchors.bottomMargin: 54
        support: client.launcherSupport
        gameState: client.localizationState
        authenticated: client.portalAccount.signedIn
        onLoginRequested: { client.portalAccount.clearMessage(); loginPanel.open() }
    }
    Popup {
        id: loginPanel
        objectName: "loginPanel"
        anchors.centerIn: parent
        modal: true; width: 372; padding: 23
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { radius: 12; color: window.chromeColor; border.color: "#87b6d7" }
        function submit() {
            if (client.portalAccount.busy || !username.text.trim() || !password.text) return
            client.portalAccount.login(username.text, password.text)
            password.clear()
        }
        onOpened: if (!client.portalAccount.signedIn) username.forceActiveFocus()
        onClosed: password.clear()
        Connections {
            target: client.portalAccount
            function onSignedInSuccessfully() { loginPanel.close() }
        }
        contentItem: ColumnLayout {
            spacing: 11
            LegacyText {
                Layout.fillWidth: true
                text: client.portalAccount.signedIn ? client.portalAccount.displayName : "Вход в BlueHalo"
                textFormat: Text.PlainText; elide: Text.ElideRight; font.pixelSize: 21; font.bold: true
            }
            LegacyField {
                id: username
                objectName: "accountUsername"
                Layout.fillWidth: true
                visible: !client.portalAccount.signedIn
                enabled: !client.portalAccount.busy
                placeholderText: "Имя пользователя"
                Accessible.name: placeholderText
                maximumLength: 64
                onAccepted: password.forceActiveFocus()
            }
            LegacyField {
                id: password
                objectName: "accountPassword"
                Layout.fillWidth: true
                visible: !client.portalAccount.signedIn
                enabled: !client.portalAccount.busy
                placeholderText: "Пароль"
                Accessible.name: placeholderText
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                maximumLength: 256
                onAccepted: loginPanel.submit()
            }
            LegacyText {
                Layout.fillWidth: true
                visible: text.length > 0
                text: client.portalAccount.message
                textFormat: Text.PlainText; wrapMode: Text.WordWrap
                font.pixelSize: 14; color: Theme.muted
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                LauncherAction { text: "Закрыть"; neutral: true; onClicked: loginPanel.close() }
                LauncherAction {
                    objectName: "accountSubmit"
                    text: client.portalAccount.busy ? "Подождите…" : client.portalAccount.signedIn ? "Выйти" : "Войти"
                    enabled: !client.portalAccount.busy && (client.portalAccount.signedIn || (username.text.trim().length > 0 && password.text.length > 0))
                    onClicked: client.portalAccount.signedIn ? client.portalAccount.logout() : loginPanel.submit()
                }
            }
        }
    }
    Rectangle { anchors.fill: parent; color: "transparent"; border.color: Theme.color("#95bde5"); border.width: 1 }
    Repeater {
        model: [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool leftEdge: (modelData & Qt.LeftEdge) !== 0
            readonly property bool rightEdge: (modelData & Qt.RightEdge) !== 0
            readonly property bool topEdge: (modelData & Qt.TopEdge) !== 0
            readonly property bool bottomEdge: (modelData & Qt.BottomEdge) !== 0
            x: rightEdge ? window.width - 6 : 0; y: bottomEdge ? window.height - 6 : 0
            width: leftEdge || rightEdge ? 6 : window.width; height: topEdge || bottomEdge ? 6 : window.height
            cursorShape: (leftEdge || rightEdge) && (topEdge || bottomEdge) ? (leftEdge === topEdge ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor) : leftEdge || rightEdge ? Qt.SizeHorCursor : Qt.SizeVerCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
