import QtQuick
import QtQuick.Controls
import Kansio

Popup {
    id: root

    property string title
    property string body
    property string confirmText: "Delete"
    property string icon: Icons.deleteForever
    property var onConfirm: null

    function askReplace(t, b, confirmLabel, callback) {
        ask(t, b, confirmLabel, callback)
        icon = Icons.fileReplace
    }
    function ask(t, b, confirmLabel, callback) {
        icon = Icons.deleteForever
        title = t
        body = b
        confirmText = confirmLabel
        onConfirm = callback
        open()
        contentItem.forceActiveFocus()
    }
    function accept() {
        const cb = onConfirm
        close()
        if (cb) cb()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(420, parent.width - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle { color: Theme.surfaceContainerHigh; radius: Theme.radiusXl }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.9; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    contentItem: Column {
        spacing: 16
        focus: true
        Keys.onReturnPressed: root.accept()

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: 20
            color: Theme.alpha(Theme.red, 0.15)
            Text {
                anchors.centerIn: parent
                text: root.icon
                font.family: Theme.iconFont
                font.pixelSize: 28
                color: Theme.red
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.title
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.body
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button { style: "danger"; text: root.confirmText; onClicked: root.accept() }
        }
    }
}
