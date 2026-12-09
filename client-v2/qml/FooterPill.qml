import QtQuick

LegacyButton {
    id: pill
    required property real previousRadius
    readonly property real overlap: 12
    readonly property real gap: 4
    readonly property real edge: 1
    readonly property real capRadius: height / 2 - edge
    readonly property real notchRadius: previousRadius + gap
    readonly property real notchCenter: overlap - previousRadius
    readonly property real notchAngle: Math.asin(capRadius / notchRadius)
    readonly property real notchEnd: notchCenter + notchRadius * Math.cos(notchAngle)
    readonly property color fillColor: Theme.color(hovered || highlighted ? "#b9e8fa" : "#d7f0fa")
    readonly property color outlineColor: Theme.color("#9acbdf")
    height: 34
    padding: 0
    font.pixelSize: 13
    hoverOpacity: 1
    pressedOpacity: .9

    containmentMask: QtObject {
        function contains(point: point): bool {
            const dy = point.y - pill.height / 2
            if (Math.abs(dy) > pill.capRadius) return false
            const left = pill.notchCenter + Math.sqrt(pill.notchRadius * pill.notchRadius - dy * dy)
            const right = pill.width - pill.edge - pill.capRadius + Math.sqrt(pill.capRadius * pill.capRadius - dy * dy)
            return point.x >= left && point.x <= right
        }
    }

    contentItem: Item {
        LegacyText {
            objectName: pill.objectName + "Label"
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: (pill.notchEnd - pill.edge) / 2
            anchors.verticalCenterOffset: -1
            font: pill.font
            color: pill.ink
            text: pill.text
        }
    }
    background: Canvas {
        id: contour
        antialiasing: true
        Connections {
            target: pill
            function onFillColorChanged() { contour.requestPaint() }
            function onOutlineColorChanged() { contour.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            const cy = height / 2
            const right = width - pill.edge - pill.capRadius
            ctx.clearRect(0, 0, width, height)
            ctx.beginPath()
            ctx.moveTo(pill.notchEnd, pill.edge)
            ctx.lineTo(right, pill.edge)
            ctx.arc(right, cy, pill.capRadius, -Math.PI / 2, Math.PI / 2, false)
            ctx.lineTo(pill.notchEnd, height - pill.edge)
            ctx.arc(pill.notchCenter, cy, pill.notchRadius, pill.notchAngle, -pill.notchAngle, true)
            ctx.closePath()
            ctx.fillStyle = pill.fillColor
            ctx.strokeStyle = pill.outlineColor
            ctx.lineWidth = 1
            ctx.fill()
            ctx.stroke()
        }
    }
}
