import QtQuick
import QtQuick.Controls
import Kansio

// A server asks something while connecting (most often: an SSH server Kansio hasn't seen
// before, with its key fingerprint). One button per answer it offers.
Popup {
    id: root

    property int request: 0
    property string title
    property string body
    property var choices: []
    property bool answered: false

    function ask(req, message, list) {
        request = req
        // GVfs sends a headline, a blank line, then the details.
        const parts = message.split(/\n\s*\n/)
        title = parts.length > 1 ? parts[0].trim() : "The server asks"
        // GVfs indents its details with tabs; even them out.
        body = (parts.length > 1 ? parts.slice(1).join("\n\n") : message)
            .split("\n").map(l => l.trim()).join("\n").trim()
        choices = list
        answered = false
        open()
    }
    function answer(i) {
        answered = true
        Drives.answerQuestion(request, i)
        close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent.width - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape
    onClosed: if (!answered) Drives.answerQuestion(request, -1)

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
        spacing: 14
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: 20
            color: Theme.alpha(Theme.yellow, 0.18)
            Text {
                anchors.centerIn: parent
                text: Icons.serverNet
                font.family: Theme.iconFont
                font.pixelSize: 28
                color: Theme.yellow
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
        TextEdit {
            width: parent.width
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            text: root.body
            // Fingerprints line up better in a fixed-width font.
            font.family: /[0-9a-f]{2}([: ][0-9a-f]{2}){7,}|SHA256:/i.test(root.body) ? Theme.monoFont : Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textVariant
            selectionColor: Theme.primaryContainer
        }
        Flow {
            anchors.right: parent.right
            layoutDirection: Qt.RightToLeft
            width: parent.width
            spacing: 8
            Repeater {
                model: root.choices
                delegate: M3Button {
                    required property string modelData
                    required property int index
                    // The first choice is the go-ahead; the rest step back.
                    style: index === 0 ? "filled" : "text"
                    text: modelData
                    onClicked: root.answer(index)
                }
            }
        }
    }
}
