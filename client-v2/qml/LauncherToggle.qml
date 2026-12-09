import QtQuick
import QtQuick.Controls

Switch {
    id: control
    property string activeLabel: ""
    property string inactiveLabel: ""
    spacing: 11
    indicator: Rectangle {
        implicitWidth: 44; implicitHeight: 24; radius: 12
        x: control.leftPadding; y: (control.height - height) / 2
        color: control.checked ? "#49bddd" : Theme.color("#bed1e1")
        border.color: control.hovered ? "#119dec" : "transparent"
        Behavior on color { ColorAnimation { duration: 180 } }
        Rectangle {
            x: control.checked ? 23 : 3
            y: 3; width: 18; height: 18; radius: 9
            color: "#ffffff"
            Behavior on x { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        }
    }
    contentItem: LegacyText {
        leftPadding: control.indicator.width + control.spacing
        text: control.checked ? control.activeLabel : control.inactiveLabel
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 14
    }
}
