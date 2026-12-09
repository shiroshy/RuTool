import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

LegacyDialogWindow {
    id: dialog
    objectName: "translationsWindow"
    dock: "right"
    backdropOpacity: 0.24
    panelWidth: 530
    title: "Скачать перевод · RuTool"
    caption: selectionMode ? "Выбрать версию" : "Скачать перевод"
    wash: Theme.color("#f6faff")
    property bool selectionMode: false
    property string chosenId: ""
    property bool addonRunning: false
    property real addonProgress: -1
    property string addonStatus: ""
    signal versionSelected(string releaseId)
    property var primaryRelease: null
    property var releases: []
    property bool loadingScreensAvailable: false
    property bool gameReady: false
    property bool mainServerAvailable: client.premiumMainAvailable
    readonly property var orderedReleases: {
        var additional = releases.slice().sort(function(a, b) { return String(b.publishedAt).localeCompare(String(a.publishedAt)) })
        return primaryRelease ? [primaryRelease].concat(additional.filter(function(r) { return r.id !== primaryRelease.id })) : additional
    }
    signal manualRequested()
    signal downloadRequested(string releaseId)
    signal codeRequested()
    signal loadingScreensRequested()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 26
        anchors.topMargin: 82
        spacing: 12

        LegacyText {
            Layout.fillWidth: true
            text: dialog.selectionMode ? "Выбранная версия будет установлена основной кнопкой." : "После скачивания RuTool проверит пакет и предложит установить его."
            wrapMode: Text.WordWrap
            font.pixelSize: 14
            color: Theme.muted
        }
        Flickable {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: cards.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: LegacyScrollBar { anchors.right: list.right }

            Column {
                id: cards
                width: list.width - 12
                spacing: 12
                LegacySurface {
                    visible: !dialog.primaryRelease
                    width: cards.width
                    height: unavailable.implicitHeight + 34
                    firstColor: Theme.card; lastColor: Theme.cardEnd
                    Column {
                        id: unavailable
                        x: 17; y: 17
                        width: parent.width - 34
                        spacing: 6
                        LegacyText { text: "Основной перевод"; font.pixelSize: 18; font.bold: true }
                        LegacyText {
                            width: parent.width
                            text: "Основной перевод пока недоступен в каталоге. Если у вас есть файл .rut, выберите его вручную."
                            color: Theme.muted
                            font.pixelSize: 14
                            wrapMode: Text.WordWrap
                        }
                    }
                }
                Component {
                    id: releaseCard
                    LegacySurface {
                        id: card
                        required property var modelData
                        readonly property bool mainRelease: dialog.primaryRelease !== null && modelData.id === dialog.primaryRelease.id
                        width: cards.width
                        height: releaseDetails.implicitHeight + 34
                        edgeColor: mainRelease ? Theme.color("#299ffc") : Theme.border

                        ColumnLayout {
                            id: releaseDetails
                            x: 17; y: 17
                            width: parent.width - 34
                            spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                LegacyText {
                                    Layout.fillWidth: true
                                    text: card.mainRelease ? "Основной перевод" : card.modelData.premium ? "Тестовая сборка" : "Перевод"
                                    color: Theme.color("#2485cc")
                                    font.pixelSize: 13
                                    font.bold: true
                                }
                                Rectangle {
                                    objectName: "premiumBadge-" + card.modelData.id
                                    visible: card.modelData.premium === true
                                    Layout.preferredWidth: 78; Layout.preferredHeight: 24
                                    radius: 12
                                    color: "#fff1c8"
                                    border.color: "#d7a644"
                                    LegacyText { anchors.centerIn: parent; text: "Premium"; font.pixelSize: 12; font.bold: true; color: "#805810" }
                                }
                            }
                            LegacyText {
                                Layout.fillWidth: true
                                text: card.modelData.name
                                font.pixelSize: 19
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            LegacyText {
                                Layout.fillWidth: true
                                text: "Автор: " + card.modelData.author + "  ·  " + card.modelData.publishedAt
                                font.pixelSize: 13
                                color: Theme.muted
                                wrapMode: Text.Wrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                LegacyButton {
                                    objectName: "translationDownload-" + card.modelData.id
                                    text: card.modelData.premium && !client.premiumActive ? "Ввести код бусти"
                                        : dialog.selectionMode ? ((dialog.chosenId || dialog.primaryRelease?.id) === card.modelData.id ? "Выбрана" : "Выбрать")
                                        : card.mainRelease ? "Скачать перевод" : "Скачать"
                                    primary: true
                                    enabled: !client.busy
                                    hint: card.mainRelease ? "Скачать с GitHub" : ""
                                    onClicked: {
                                        if (card.modelData.premium && !client.premiumActive) dialog.codeRequested()
                                        else if (dialog.selectionMode) dialog.versionSelected(card.mainRelease ? "" : card.modelData.id)
                                        else dialog.downloadRequested(card.modelData.id)
                                    }
                                }
                                LegacyButton {
                                    objectName: "translationMainServer"
                                    visible: card.mainRelease && dialog.mainServerAvailable
                                    text: "С сервера · Premium"
                                    enabled: !client.busy
                                    onClicked: {
                                        if (!client.premiumActive) dialog.codeRequested()
                                        else if (dialog.selectionMode) dialog.versionSelected("main")
                                        else dialog.downloadRequested("main")
                                    }
                                }
                            }
                        }
                    }
                }
                Repeater {
                    model: dialog.primaryRelease ? dialog.orderedReleases.slice(0, 1) : []
                    delegate: releaseCard
                }
                LegacySurface {
                    visible: dialog.loadingScreensAvailable
                    width: cards.width
                    height: addonDetails.implicitHeight + 34
                    edgeColor: Theme.color("#299ffc")

                    ColumnLayout {
                        id: addonDetails
                        x: 17; y: 17
                        width: parent.width - 34
                        spacing: 8
                        LegacyText {
                            text: "Дополнение"
                            color: Theme.color("#2485cc")
                            font.pixelSize: 13
                            font.bold: true
                        }
                        LegacyText { text: "Русские экраны загрузки"; font.pixelSize: 19; font.bold: true }
                        LegacyText {
                            Layout.fillWidth: true
                            text: dialog.gameReady ? "Устанавливается отдельно от основного перевода." : "Для установки укажите папку игры в настройках."
                            wrapMode: Text.WordWrap
                            color: Theme.muted
                            font.pixelSize: 13
                        }
                        LegacyText {
                            Layout.fillWidth: true
                            visible: dialog.addonStatus.length > 0
                            text: dialog.addonStatus
                            wrapMode: Text.WordWrap; textFormat: Text.PlainText
                            color: Theme.muted; font.pixelSize: 13
                        }
                        LauncherProgress {
                            Layout.fillWidth: true
                            visible: dialog.addonRunning
                            value: Math.max(0, dialog.addonProgress)
                            indeterminate: dialog.addonProgress < 0
                            Accessible.name: dialog.addonStatus
                        }
                        LegacyButton {
                            objectName: "loadingScreensAction"
                            text: "Скачать и установить"
                            enabled: !client.busy && dialog.gameReady
                            primary: true
                            onClicked: dialog.loadingScreensRequested()
                        }
                    }
                }
                Repeater {
                    model: dialog.orderedReleases.slice(dialog.primaryRelease ? 1 : 0)
                    delegate: releaseCard
                }
            }
        }
        LegacyButton {
            Layout.alignment: Qt.AlignLeft
            text: "Выбрать файл .rut"
            enabled: !client.busy
            onClicked: { dialog.close(); dialog.manualRequested() }
        }
    }
}
