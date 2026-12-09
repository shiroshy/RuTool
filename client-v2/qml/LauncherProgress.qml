import QtQuick
import QtQuick.Controls

ProgressBar {
    id: progress
    implicitHeight: 6
    from: 0; to: 1
    indeterminate: false
    padding: 0
    background: Rectangle { implicitHeight: 6; radius: 3; color: Theme.color("#c4dcea") }
    contentItem: Item {
        clip: true
        Rectangle {
            height: parent.height
            visible: !progress.indeterminate
            width: parent.width * progress.visualPosition
            radius: 3; color: "#26b7e7"
        }
        Rectangle {
            id: activity
            visible: progress.indeterminate
            height: parent.height; width: parent.width * .28
            radius: 3; color: "#26b7e7"
            NumberAnimation on x {
                running: progress.visible && progress.indeterminate
                loops: Animation.Infinite
                from: -activity.width; to: activity.parent.width; duration: 1150
            }
        }
    }
}
