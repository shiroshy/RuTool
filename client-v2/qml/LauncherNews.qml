import QtQuick
import QtQuick.Controls
import QtQuick.Effects

Item {
    id: carousel
    readonly property int intervalMs: 12000
    property double lastTick: 0
    property var items: []
    property int current: 0
    property int adjacent: -1
    property int direction: 1
    property real offset: 0
    property real progress: 0
    property bool advancing: false
    property bool dragged: false
    readonly property int count: items.length
    signal retryRequested()

    function step(index) { return ((index % count) + count) % count }
    function select(index, towards) {
        if (count < 2 || slide.running || index === current) return
        adjacent = index
        direction = towards
        advancing = true
        progress = 0
        slide.to = -direction * viewport.width
        slide.start()
    }
    function resetClock() {
        progress = 0
        lastTick = Date.now()
    }
    onItemsChanged: {
        slide.stop()
        current = 0
        adjacent = -1
        offset = 0
        resetClock()
    }
    Component.onCompleted: resetClock()

    Timer {
        id: clock
        interval: 32
        repeat: true
        running: carousel.visible && carousel.count > 1 && !pointer.containsMouse && !pointer.pressed && !slide.running
        onRunningChanged: carousel.lastTick = Date.now()
        onTriggered: {
            const now = Date.now()
            carousel.progress = Math.min(1, carousel.progress + Math.max(0, now - carousel.lastTick) / carousel.intervalMs)
            carousel.lastTick = now
            if (carousel.progress >= 1) carousel.select(carousel.step(carousel.current + 1), 1)
        }
    }
    NumberAnimation {
        id: slide
        target: carousel; property: "offset"; duration: 380; easing.type: Easing.InOutSine
        onFinished: {
            if (carousel.advancing) carousel.current = carousel.adjacent
            carousel.offset = 0
            carousel.adjacent = -1
            carousel.resetClock()
        }
    }
    component Card: Item {
        property var article
        Rectangle { anchors.fill: parent; color: Theme.color("#a5d2ee") }
        Image {
            anchors.fill: parent
            source: parent.article ? parent.article.image : ""
            asynchronous: true; fillMode: Image.PreserveAspectCrop
            sourceSize.width: 740
        }
        LegacyText {
            visible: !!parent.article && !parent.article.image
            anchors.centerIn: parent
            width: parent.width - 40; horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: parent.article ? parent.article.title : ""
            textFormat: Text.PlainText; font.pixelSize: 18; font.bold: true
        }
    }
    Rectangle {
        id: viewport
        objectName: "newsViewport"
        width: parent.width; height: parent.height - 26
        radius: 9
        color: Theme.color("#daedfa")
        clip: true
        layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
        layer.effect: MultiEffect {
            autoPaddingEnabled: false
            maskEnabled: true; maskSource: roundedMask
        }
        Card {
            x: carousel.offset; width: viewport.width; height: viewport.height
            visible: carousel.count > 0
            article: carousel.items[carousel.current]
        }
        Card {
            x: carousel.offset + carousel.direction * viewport.width
            width: viewport.width; height: viewport.height
            visible: carousel.adjacent >= 0
            article: carousel.items[carousel.adjacent]
        }
        Rectangle {
            anchors.fill: parent
            color: "#a0183048"
            opacity: pointer.containsMouse && !pointer.pressed && !slide.running && carousel.count ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 165 } }
            Column {
                anchors.fill: parent; anchors.margins: 20; anchors.topMargin: 10; spacing: 7
                LegacyText {
                    width: parent.width
                    text: carousel.items[carousel.current]?.title ?? ""
                    textFormat: Text.PlainText; wrapMode: Text.WordWrap
                    color: "white"; font.bold: true; font.pixelSize: 18
                }
                LegacyText { text: "Читать подробнее ↗"; font.pixelSize: 14; color: "#a8edff" }
            }
        }
        LegacyButton {
            anchors.centerIn: parent
            visible: carousel.count === 0
            text: "Новости · повторить"
            onClicked: carousel.retryRequested()
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width * carousel.progress; height: 2
            color: "#60dfff"
            visible: carousel.count > 1
        }
        MouseArea {
            id: pointer
            anchors.fill: parent; enabled: carousel.count > 0
            hoverEnabled: true; cursorShape: pressed && carousel.dragged ? Qt.ClosedHandCursor : Qt.PointingHandCursor
            property real startX: 0
            property double startedAt: 0
            onPressed: mouse => {
                if (slide.running) { mouse.accepted = false; return }
                carousel.dragged = false
                startX = mouse.x; startedAt = Date.now()
            }
            onPositionChanged: mouse => {
                if (!pressed) return
                const dx = mouse.x - startX
                if (Math.abs(dx) > 6) carousel.dragged = true
                if (!carousel.dragged || carousel.count < 2) return
                carousel.direction = dx > 0 ? -1 : 1
                carousel.adjacent = carousel.step(carousel.current + carousel.direction)
                carousel.offset = Math.max(-width, Math.min(width, dx))
            }
            onReleased: mouse => {
                const dx = mouse.x - startX
                const quick = Math.abs(dx) > 24 && Math.abs(dx) / Math.max(1, Date.now() - startedAt) > 0.5
                if (!carousel.dragged) {
                    if (containsMouse) Qt.openUrlExternally(carousel.items[carousel.current].url)
                } else if (carousel.count > 1) {
                    if ((Math.abs(dx) >= width * .22 || quick) && carousel.adjacent >= 0)
                        carousel.select(carousel.adjacent, carousel.direction)
                    else { carousel.advancing = false; slide.to = 0; slide.start() }
                }
            }
            onCanceled: {
                carousel.advancing = false
                slide.to = 0
                slide.start()
            }
        }
    }
    Rectangle {
        id: roundedMask
        width: viewport.width; height: viewport.height; radius: viewport.radius
        visible: false; layer.enabled: true
    }
    Rectangle {
        objectName: "newsDotsBackground"
        visible: carousel.count > 1
        anchors.centerIn: dots
        width: dots.width + 10; height: 19; radius: height / 2
        color: Theme.color("#cbe1f1")
    }
    Row {
        id: dots
        visible: carousel.count > 1
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 2
        spacing: 1
        Repeater {
            model: carousel.count
            delegate: AbstractButton {
                id: dot
                required property int index
                width: 17; height: 21
                Accessible.name: "Новость " + (index + 1)
                onClicked: carousel.select(index, index > carousel.current ? 1 : -1)
                background: Rectangle {
                    anchors.centerIn: parent
                    width: 6; height: 6; radius: 3
                    color: dot.index === carousel.current ? "#119cec" : Theme.color("#88abc3")
                    scale: dot.hovered ? 1.25 : 1
                    Behavior on scale { NumberAnimation { duration: 120 } }
                }
            }
        }
    }
}
