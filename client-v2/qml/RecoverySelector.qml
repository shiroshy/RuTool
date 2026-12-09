import QtQuick
import QtQuick.Controls

FocusScope {
    id: picker
    objectName: "recoverySelector"
    property int currentIndex: 2
    signal selected(int index)
    implicitWidth: 176; implicitHeight: 31
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: "Восстановление файлов"
    Accessible.description: ["Выкл.", "Steam", "RuTool"][currentIndex]
    Keys.onLeftPressed: if (currentIndex > 0) selected(currentIndex - 1)
    Keys.onRightPressed: if (currentIndex < 2) selected(currentIndex + 1)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.color("#dfeefa")
        border.color: picker.activeFocus ? "#38a9df" : Theme.color("#b4cfe3")
    }
    Rectangle {
        objectName: "recoveryThumb"
        x: 3 + picker.currentIndex * width
        y: 3; width: (picker.width - 6) / 3; height: picker.height - 6
        color: Theme.color("#76cfea"); radius: height / 2
        Behavior on x { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    }
    Row {
        anchors.fill: parent; anchors.margins: 3
        Repeater {
            model: ["Выкл.", "Steam", "RuTool"]
            delegate: AbstractButton {
                id: option
                required property string modelData
                required property int index
                width: parent.width / 3; height: parent.height
                text: modelData
                Accessible.checked: picker.currentIndex === index
                onClicked: if (picker.currentIndex !== index) picker.selected(index)
                background: Rectangle { radius: height / 2; color: option.hovered ? Theme.color("#b9e8fa") : "transparent"
                    opacity: .28 }
                contentItem: LegacyText {
                    text: option.text
                    font.pixelSize: 12; font.bold: picker.currentIndex === option.index
                    color: picker.currentIndex === option.index ? Theme.color("#12354b") : Theme.text
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
