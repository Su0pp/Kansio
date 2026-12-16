import QtQuick
import QtQuick.Controls
import Kansio

// Small one-field prompt (bookmark names, etc.).
Popup {
    id: root

    property string title
    property string hint
    property string acceptText: "Save"
    property var onAccept: null

    function ask(t, value, h, okText, callback) {
        title = t
        hint = h || ""
        acceptText = okText || "Save"
        onAccept = callback
        field.text = value || ""
        open()
        field.forceActiveFocus()
        field.selectAll()
    }
    function accept() {
        const cb = onAccept
        const v = field.text
        close()
        if (cb) cb(v)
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
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: root.title
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Text {
            visible: root.hint.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: root.hint
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        }
        Rectangle {
            width: parent.width
            height: 48
            radius: Theme.radiusLg
            color: Theme.surfaceContainerHighest
            border.width: 2
            border.color: field.activeFocus ? Theme.primary : "transparent"
            TextInput {
                id: field
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                verticalAlignment: TextInput.AlignVCenter
                font.family: Theme.font
                font.pixelSize: Theme.textLg
                color: Theme.textColor
                selectionColor: Theme.primaryContainer
                selectByMouse: true
                clip: true
                Keys.onReturnPressed: root.accept()
                Keys.onEnterPressed: root.accept()
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button { style: "filled"; text: root.acceptText; onClicked: root.accept() }
        }
    }
}
