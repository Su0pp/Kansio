import QtQuick
import QtQuick.Controls
import Kansio

// Frame for the big tools (disk usage, duplicates): nearly the whole window, with a header.
Popup {
    id: root
    property string title
    property string icon
    property alias headerExtra: extra.data
    default property alias content: area.data

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1240, parent.width - 48)
    height: Math.min(860, parent.height - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle { color: Theme.surfaceContainer; radius: Theme.radiusXl }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.94; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    contentItem: Item {
        Rectangle {
            id: tile
            x: 20; y: 16
            width: 40; height: 40
            radius: 14
            color: Theme.primaryContainer
            Text {
                anchors.centerIn: parent
                text: root.icon
                font.family: Theme.iconFont
                font.pixelSize: 20
                color: Theme.primaryContainerText
            }
        }
        Text {
            id: titleText
            anchors.left: tile.right
            anchors.leftMargin: 14
            anchors.verticalCenter: tile.verticalCenter
            text: root.title
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Item {
            id: extra
            anchors.left: titleText.right
            anchors.leftMargin: 20
            anchors.right: closeButton.left
            anchors.rightMargin: 8
            anchors.verticalCenter: tile.verticalCenter
            height: 44
        }
        IconButton {
            id: closeButton
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: tile.verticalCenter
            icon: Icons.close
            tip: "Close (Esc)"
            onClicked: root.close()
        }
        Item {
            id: area
            anchors.fill: parent
            anchors.topMargin: 72
        }
    }
}
