import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: chat
    required property var support
    required property string gameState
    property bool opened: false
    property bool authenticated: false
    signal loginRequested()
    readonly property bool inTicket: support.ticket === "waiting" || support.ticket === "active"
    readonly property bool operatorRestricted: support.operatorRestricted === true
    property string sentDraft: ""
    property bool operatorDraft: false
    readonly property string operatorWarning: "Поддержка может ответить не сразу, напишите ваш вопрос, который хотите ей задать, желательно подробнее."
    function requestOperator() {
        if (!authenticated) { loginRequested(); return }
        if (!support.available || support.waiting || operatorRestricted) return
        operatorDraft = true
        message.forceActiveFocus()
        Qt.callLater(history.positionViewAtEnd)
    }
    function submitMessage() {
        if (!authenticated) { loginRequested(); return }
        if (!send.enabled || !message.text.trim()) return
        sentDraft = message.text
        message.clear()
        if (operatorDraft && !inTicket) support.handoff(sentDraft, gameState)
        else support.send(sentDraft, gameState)
    }
    width: 360; height: opened ? 449 : 0
    opacity: opened ? 1 : 0
    visible: opacity > 0; enabled: opened
    radius: 13; clip: true
    color: Theme.color("#f6faff"); border.color: Theme.color("#8db8d3")
    Behavior on height { NumberAnimation { duration: 230; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: 160 } }
    onOpenedChanged: if (opened && authenticated) support.refresh()
    onAuthenticatedChanged: {
        operatorDraft = false
        sentDraft = ""
        if (!authenticated) message.clear()
        else if (opened) support.refresh()
    }
    onOperatorRestrictedChanged: if (operatorRestricted) operatorDraft = false
    Timer {
        running: chat.authenticated && chat.support.available
        interval: chat.opened ? 4000 : 30000
        repeat: true; triggeredOnStart: true
        onTriggered: chat.support.refresh()
    }
    Connections {
        target: chat.support
        function onChanged() { if (history.count > 0) history.positionViewAtEnd() }
        function onActionFinished(accepted) {
            if (chat.sentDraft.length > 0) {
                if (accepted) chat.operatorDraft = false
                else if (!message.text.length) message.text = chat.sentDraft
            }
            chat.sentDraft = ""
        }
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 15; anchors.topMargin: 9; spacing: 8
        RowLayout {
            Layout.fillWidth: true
            LegacyButton {
                id: operatorButton
                objectName: "supportOperator"
                visible: !chat.inTicket
                Layout.preferredWidth: 32; Layout.preferredHeight: 32
                enabled: (!chat.authenticated || (chat.support.available && !chat.operatorRestricted)) && !chat.support.waiting
                opacity: chat.operatorRestricted ? .42 : down ? pressedOpacity : hovered ? hoverOpacity : 1
                hint: "Позвать оператора"; Accessible.name: hint
                background: Rectangle { radius: 9; color: Theme.color(operatorButton.hovered || chat.operatorDraft ? "#b9e8fa" : "#d7f0fa") }
                contentItem: Item {
                    Image {
                        objectName: "supportOperatorIcon"
                        anchors.centerIn: parent; width: 20; height: width
                        source: Theme.dark ? "qrc:/assets/headset-dark.svg" : "qrc:/assets/headset.svg"
                        fillMode: Image.PreserveAspectFit
                    }
                }
                padding: 6
                onClicked: chat.requestOperator()
            }
            LegacyText { text: "Поддержка RuTool"; Layout.fillWidth: true; font.pixelSize: 19; font.bold: true }
            LegacyButton {
                id: minimize
                objectName: "supportMinimize"
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 26; Layout.preferredHeight: 22
                chrome: true; hint: "Свернуть чат"; Accessible.name: hint
                background: Rectangle {
                    radius: 6
                    color: minimize.hovered ? Theme.color("#b9e8fa") : "transparent"
                }
                contentItem: Item {
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 8; width: 11; height: 2; radius: 1; color: Theme.text }
                }
                onClicked: chat.opened = false
            }
        }
        LegacyText {
            Layout.fillWidth: true
            visible: chat.authenticated && text.length > 0
            text: chat.support.status
            wrapMode: Text.WordWrap; color: Theme.muted; font.pixelSize: 13
        }
        RowLayout {
            visible: chat.authenticated && chat.support.available
            Layout.fillWidth: true
            LegacyText {
                objectName: "supportTicketStatus"
                Layout.fillWidth: true
                text: chat.support.ticket === "waiting" ? "Ожидаем оператора" : chat.support.ticket === "active"
                    ? (chat.support.operatorName ? "Оператор " + chat.support.operatorName : "Оператор подключён")
                    : "ИИ Ассистент | осталось " + chat.support.remaining
                color: Theme.color("#08668c"); font.pixelSize: 13
            }
            LegacyButton {
                objectName: "supportCloseTicket"
                visible: chat.inTicket
                enabled: !chat.support.waiting
                text: "Закрыть обращение"
                onClicked: chat.support.closeTicket()
            }
        }
        ListView {
            id: history
            visible: chat.authenticated
            Layout.fillWidth: true; Layout.fillHeight: true
            model: chat.operatorDraft ? chat.support.messages.concat([{role: "notice", text: chat.operatorWarning}]) : chat.support.messages
            spacing: 7; clip: true
            delegate: Item {
                id: bubble
                required property var modelData
                readonly property bool sent: modelData.role === "user"
                readonly property bool notice: modelData.role === "notice" || (modelData.role === "system" && modelData.text === "Вашу жалобу отклонили и вам были выданы ограничения для аккаунта. Будьте аккуратнее.")
                width: history.width
                height: line.implicitHeight + 18
                Rectangle {
                    anchors.right: bubble.sent ? parent.right : undefined
                    anchors.left: bubble.sent ? undefined : parent.left
                    height: parent.height
                    width: Math.min(history.width * .88, line.implicitWidth + 22)
                    radius: 8
                    color: bubble.notice ? Theme.color("#fff2d4")
                        : bubble.sent ? Theme.color("#cbefff") : Theme.color("#e8eef7")
                    LegacyText {
                        id: line
                        x: 11; y: 9; width: parent.width - 22
                        text: bubble.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap; font.pixelSize: 14
                    }
                }
            }
        }
        Item {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: !chat.authenticated
            Column {
                anchors.centerIn: parent; width: parent.width - 36
                spacing: 14
                LegacyText {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: "Войдите в BlueHalo, чтобы написать оператору или ИИ Ассистенту."
                }
                LegacyButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Войти"
                    onClicked: chat.loginRequested()
                }
            }
        }
        LegacyText { visible: chat.support.waiting; text: "Отправляем…"; color: Theme.muted; font.pixelSize: 13 }
        RowLayout {
            Layout.fillWidth: true
            visible: true
            spacing: 8
            LegacyField {
                id: message
                objectName: "supportMessage"
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                placeholderText: "Сообщение"
                maximumLength: 1000
                enabled: chat.authenticated && chat.support.available && !chat.support.waiting
                onAccepted: chat.submitMessage()
            }
            LegacyButton {
                id: send
                objectName: "supportSend"
                Layout.preferredWidth: 38; Layout.preferredHeight: 38
                hint: "Отправить"; Accessible.name: hint
                padding: 7
                enabled: !chat.authenticated || (chat.support.available && message.text.trim().length > 0 && !chat.support.waiting
                    && (chat.inTicket || chat.operatorDraft || chat.support.remaining > 0))
                background: Rectangle {
                    radius: 6
                    color: Theme.color(send.hovered ? "#b9e8fa" : "#d7f0fa")
                    border.color: Theme.color("#9acbdf")
                    opacity: send.enabled ? 1 : .66
                }
                contentItem: Item {
                    Image {
                        objectName: "supportSendIcon"
                        anchors.centerIn: parent; width: 20; height: width
                        source: Theme.dark ? "qrc:/assets/send-dark.svg" : "qrc:/assets/send.svg"
                        fillMode: Image.PreserveAspectFit
                    }
                }
                onClicked: chat.submitMessage()
            }
        }
    }
}
