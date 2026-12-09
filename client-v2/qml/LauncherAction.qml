import QtQuick

LegacyButton {
    id: action
    property bool neutral: false
    ink: neutral ? Theme.text : "#153c59"
    hoverOpacity: 1; pressedOpacity: 1
    background: Item {
        opacity: action.enabled ? 1 : 0.52
        Rectangle {
            anchors.fill: plate; anchors.topMargin: 2; anchors.bottomMargin: -2
            antialiasing: true
            radius: 8; color: action.hovered ? "#50173e5a" : "#38173e5a"
            transform: Matrix4x4 { matrix: Qt.matrix4x4(1, -.1584, 0, plate.height * .0792, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1) }
        }
        Rectangle {
            id: plate
            antialiasing: true
            anchors.fill: parent; anchors.leftMargin: 7; anchors.rightMargin: 7
            radius: 8; border.width: 1; border.color: action.neutral ? Theme.border : "#52b5d7"; clip: true
            transform: Matrix4x4 { matrix: Qt.matrix4x4(1, -.1584, 0, plate.height * .0792, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1) }
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: action.neutral ? Theme.card : action.down ? "#75c7da" : action.hovered ? "#92eaff" : "#89dff0"
                    Behavior on color { ColorAnimation { duration: 160 } }
                }
                GradientStop {
                    position: 1
                    color: action.neutral ? Theme.cardEnd : action.down ? "#55bfde" : action.hovered ? "#6bdeff" : "#64cfee"
                    Behavior on color { ColorAnimation { duration: 160 } }
                }
            }
            Image { visible: !action.neutral; anchors.left: parent.left; anchors.top: parent.top; height: Math.min(parent.height * .7, 32); width: height * 2; fillMode: Image.PreserveAspectFit; horizontalAlignment: Image.AlignLeft; source: "qrc:/assets/button-upper-corner.svg" }
            Image { visible: !action.neutral; anchors.right: parent.right; anchors.bottom: parent.bottom; height: Math.min(parent.height * .74, 34); width: height * 2; fillMode: Image.PreserveAspectFit; horizontalAlignment: Image.AlignRight; source: "qrc:/assets/button-lower-corner.svg" }
        }
    }
}
