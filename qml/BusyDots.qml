import QtQuick
import Kansio

// Three dots that pulse in turn: something is in progress.
Row {
    id: root
    property color color: Theme.primary
    spacing: 5
    Repeater {
        model: 3
        delegate: Rectangle {
            required property int index
            width: 7
            height: 7
            radius: 3.5
            color: root.color
            opacity: 0.3
            SequentialAnimation on opacity {
                loops: Animation.Infinite
                running: root.visible
                PauseAnimation { duration: index * 160 }
                NumberAnimation { to: 1; duration: 280; easing.type: Easing.OutQuad }
                NumberAnimation { to: 0.3; duration: 420; easing.type: Easing.InQuad }
                PauseAnimation { duration: (2 - index) * 160 }
            }
        }
    }
}
