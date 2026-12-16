import QtQuick
import Kansio

// M3 snackbar: short message, optional Undo, slides up from the bottom.
Item {
    id: root

    property string text
    property bool undoable: false
    property bool isError: false
    property bool shown: false

    function show(msg, canUndo, error) {
        text = msg
        undoable = canUndo
        isError = error
        shown = true
        hideTimer.interval = error ? 8000 : 5000
        hideTimer.restart()
    }
    function hide() { shown = false }

    implicitWidth: Math.min(560, card.implicitWidth)
    implicitHeight: 48
    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }

    Timer {
        id: hideTimer
        onTriggered: if (!hover.containsMouse) root.shown = false; else restart()
    }

    Rectangle {
        id: card
        width: parent.width
        height: parent.height
        y: root.shown ? 0 : 24
        Behavior on y {
            NumberAnimation {
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
        implicitWidth: msg.implicitWidth + 32 + (action.visible ? action.implicitWidth + 8 : 0) + 44
        radius: Theme.radiusLg
        color: root.isError ? Theme.errorContainerColor : Theme.fg

        MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true }

        Text {
            id: icon
            visible: root.isError
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: Icons.alert
            font.family: Theme.iconFont
            font.pixelSize: 18
            color: Theme.red
        }
        Text {
            id: msg
            anchors.left: root.isError ? icon.right : parent.left
            anchors.leftMargin: root.isError ? 10 : 18
            anchors.right: action.visible ? action.left : close.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            elide: Text.ElideRight
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: root.isError ? Theme.fg : Theme.bg
        }
        M3Button {
            id: action
            visible: root.undoable
            anchors.right: close.left
            anchors.verticalCenter: parent.verticalCenter
            style: "text"
            text: "Undo"
            textStyleColor: Theme.blue0
            height: 36
            onClicked: { root.hide(); FileOps.undo() }
        }
        IconButton {
            id: close
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            size: 34
            iconSize: 16
            icon: Icons.close
            iconColor: root.isError ? Theme.fgDark : Theme.terminal
            onClicked: root.hide()
        }
    }
}
