import QtQuick
import QtQuick.Controls
import Kansio

// Passphrase prompt for encrypted (LUKS) drives.
Popup {
    id: root

    property string driveId
    property string driveName
    property bool retry: false
    property string promptText: "This drive is encrypted. Enter its passphrase."
    property string actionText: "Unlock"
    signal accepted(string driveId, string passphrase)

    function ask(id, name, isRetry) {
        driveId = id
        driveName = name
        retry = isRetry
        field.text = ""
        open()
        field.forceActiveFocus()
        if (isRetry) shake.restart()
    }
    function submit() {
        if (!field.text.length) return
        const p = field.text
        field.text = ""
        close()
        accepted(driveId, p)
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

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: 20
            color: Theme.primaryContainer
            Text {
                anchors.centerIn: parent
                text: Icons.locked
                font.family: Theme.iconFont
                font.pixelSize: 28
                color: Theme.primaryContainerText
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.actionText + " “" + root.driveName + "”"
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.retry ? "That passphrase didn't work. Try again." : root.promptText
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: root.retry ? Theme.red : Theme.textVariant
        }
        Rectangle {
            id: box
            width: parent.width
            height: 48
            radius: Theme.radiusLg
            color: Theme.surfaceContainerHighest
            border.width: 2
            border.color: root.retry ? Theme.red : field.activeFocus ? Theme.primary : "transparent"
            TextInput {
                id: field
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                verticalAlignment: TextInput.AlignVCenter
                echoMode: TextInput.Password
                passwordCharacter: "•"
                font.family: Theme.font
                font.pixelSize: Theme.textLg
                color: Theme.textColor
                clip: true
                Keys.onReturnPressed: root.submit()
                Keys.onEnterPressed: root.submit()
                onTextChanged: if (text.length) root.retry = false
            }
            SequentialAnimation {
                id: shake
                NumberAnimation { target: box; property: "x"; to: 10; duration: 50 }
                NumberAnimation { target: box; property: "x"; to: -8; duration: 70 }
                NumberAnimation { target: box; property: "x"; to: 4; duration: 60 }
                NumberAnimation { target: box; property: "x"; to: 0; duration: 60 }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button { style: "filled"; text: root.actionText; enabled: field.text.length > 0; onClicked: root.submit() }
        }
    }
}
