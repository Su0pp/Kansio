import QtQuick
import QtQuick.Controls
import Kansio

// A server wants a login (GVfs asks while connecting): user name, domain and password
// as the server needs them, guest access where it's allowed, and whether to remember it.
Popup {
    id: root

    property int request: 0
    property string uri
    property string message
    property bool needUser: true
    property bool needDomain: false
    property bool needPassword: true
    property bool anonymousOk: false
    property bool canSave: false
    property bool retry: false
    property bool guest: false
    property int remember: 1       // 0 never, 1 until logout, 2 always (keyring)
    property bool answered: false

    function ask(req, u, msg, user, domain, nUser, nDomain, nPassword, anon, save, isRetry) {
        request = req
        uri = u
        message = msg
        needUser = nUser
        needDomain = nDomain
        needPassword = nPassword
        anonymousOk = anon
        canSave = save
        retry = isRetry
        guest = false
        answered = false
        userField.text = user || ""
        domainField.text = domain || ""
        passField.text = ""
        remember = Number(Fs.setting("network/rememberPassword", 1))
        open()
        if (needUser && !userField.text.length) userField.input.forceActiveFocus()
        else passField.input.forceActiveFocus()
        if (isRetry) shake.restart()
    }
    function submit() {
        if (!guest && needUser && !userField.text.trim().length) return
        answered = true
        if (canSave) Fs.setSetting("network/rememberPassword", remember)
        Drives.answerLogin(request, userField.text.trim(), domainField.text.trim(), passField.text, guest,
                           canSave ? remember : 0)
        passField.text = ""
        close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, parent.width - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape
    // Closed without logging in: stop connecting.
    onClosed: if (!answered) Drives.cancelConnect()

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

    component Field: Rectangle {
        id: fld
        property alias input: inp
        property alias text: inp.text
        property string label
        property bool secret: false
        property bool showSecret: false
        property bool error: false
        signal accepted
        signal edited
        width: parent ? parent.width : 0
        height: 52
        radius: Theme.radiusLg
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: error ? Theme.red : inp.activeFocus ? Theme.primary : "transparent"
        TapHandler { onTapped: inp.forceActiveFocus() }
        Text {
            x: 16
            y: 7
            text: fld.label
            font.family: Theme.font
            font.pixelSize: 11
            color: inp.activeFocus ? Theme.primary : Theme.textVariant
        }
        TextInput {
            id: inp
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 16
            anchors.rightMargin: fld.secret ? 48 : 16
            anchors.bottomMargin: 8
            echoMode: fld.secret && !fld.showSecret ? TextInput.Password : TextInput.Normal
            passwordCharacter: "•"
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textColor
            selectionColor: Theme.primaryContainer
            selectByMouse: true
            activeFocusOnTab: true
            clip: true
            Keys.onReturnPressed: fld.accepted()
            Keys.onEnterPressed: fld.accepted()
            onTextEdited: fld.edited()
        }
        IconButton {
            visible: fld.secret
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            size: 36
            iconSize: 18
            icon: fld.showSecret ? Icons.eyeOff : Icons.eye
            tip: fld.showSecret ? "Hide password" : "Show password"
            onClicked: fld.showSecret = !fld.showSecret
        }
    }
    component Chip: Rectangle {
        id: chip
        property string label
        property bool on: false
        signal clicked
        width: chipText.implicitWidth + (on ? 40 : 26)
        height: 34
        radius: on ? 17 : Theme.radiusSm
        color: on ? Theme.secondaryContainer : chipMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainer
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on width { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Row {
            anchors.centerIn: parent
            spacing: 6
            Text {
                visible: chip.on
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.check
                font.family: Theme.iconFont
                font.pixelSize: 13
                color: Theme.secondaryContainerText
            }
            Text {
                id: chipText
                anchors.verticalCenter: parent.verticalCenter
                text: chip.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: chip.on ? Theme.secondaryContainerText : Theme.textColor
            }
        }
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
    }

    contentItem: Column {
        id: col
        spacing: 14

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: 20
            color: Theme.primaryContainer
            Text {
                anchors.centerIn: parent
                text: Icons.account
                font.family: Theme.iconFont
                font.pixelSize: 28
                color: Theme.primaryContainerText
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: "Log in to " + (Fs.urlHost(root.uri) || "the server")
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.retry ? "That didn't work. Check the user name and password, and try again."
                             : root.message.split("\n").filter(l => l.trim().length).slice(-1)[0] || ""
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: root.retry ? Theme.red : Theme.textVariant
        }

        Row {
            visible: root.anonymousOk
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            Chip { label: "Registered user"; on: !root.guest; onClicked: root.guest = false }
            Chip { label: "Guest"; on: root.guest; onClicked: root.guest = true }
        }

        Item {
            id: box
            width: parent.width
            height: fields.implicitHeight
            visible: !root.guest
            Column {
                id: fields
                width: parent.width
                spacing: 10
                Field { id: userField; visible: root.needUser; label: "User name"; onAccepted: root.submit() }
                Field { id: domainField; visible: root.needDomain; label: "Domain (or workgroup)"; onAccepted: root.submit() }
                Field {
                    id: passField
                    visible: root.needPassword
                    label: "Password"
                    secret: true
                    error: root.retry
                    onAccepted: root.submit()
                    onEdited: root.retry = false
                }
            }
            SequentialAnimation {
                id: shake
                NumberAnimation { target: box; property: "x"; to: 10; duration: 50 }
                NumberAnimation { target: box; property: "x"; to: -8; duration: 70 }
                NumberAnimation { target: box; property: "x"; to: 4; duration: 60 }
                NumberAnimation { target: box; property: "x"; to: 0; duration: 60 }
            }
        }

        Column {
            visible: root.canSave && !root.guest && root.needPassword
            width: parent.width
            spacing: 6
            Text {
                text: "Remember the password"
                font.family: Theme.font
                font.pixelSize: 11
                color: Theme.textVariant
            }
            Flow {
                width: parent.width
                spacing: 6
                Chip { label: "No"; on: root.remember === 0; onClicked: root.remember = 0 }
                Chip { label: "Until I log out"; on: root.remember === 1; onClicked: root.remember = 1 }
                Chip { label: "Always"; on: root.remember === 2; onClicked: root.remember = 2 }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button {
                style: "filled"
                text: "Log in"
                enabled: root.guest || !root.needUser || userField.text.trim().length > 0
                onClicked: root.submit()
            }
        }
    }
}
