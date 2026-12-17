import QtQuick
import QtQuick.Controls
import Kansio

// Connect to server: pick the kind of server, type its address (or paste a whole
// smb:// / sftp:// … address), and connect through GVfs. Recent servers are one click away.
Popup {
    id: root

    property string scheme: String(Fs.setting("network/lastScheme", "smb"))
    property bool secure: true          // WebDAV: https (davs) or http (dav)
    property string error: ""
    property var recent: []

    readonly property var kinds: [
        { id: "smb", label: "Windows share", hint: "SMB / Samba: other PCs, NAS boxes", port: 445, needsShare: true },
        { id: "sftp", label: "SSH", hint: "SFTP: any computer you can ssh into", port: 22 },
        { id: "ftp", label: "FTP", hint: "Plain FTP (nothing is encrypted)", port: 21 },
        { id: "ftps", label: "FTPS", hint: "FTP over TLS", port: 21 },
        { id: "dav", label: "WebDAV", hint: "Nextcloud, ownCloud and other web storage", port: 443 },
        { id: "nfs", label: "NFS", hint: "Unix network file system", port: 2049, needsShare: true }
    ]
    readonly property var kind: kinds.find(k => k.id === scheme) || kinds[0]

    // A whole address typed or pasted into the server field is used as it is.
    readonly property bool rawAddress: /^[a-z][a-z0-9+.-]*:\/\//i.test(serverField.text.trim())
    readonly property string address: {
        const host = serverField.text.trim()
        if (rawAddress) return host
        if (!host.length) return ""
        const s = scheme === "dav" ? (secure ? "davs" : "dav") : scheme
        const user = userField.text.trim()
        let path = folderField.text.trim()
        if (path.length && !path.startsWith("/")) path = "/" + path
        return s + "://" + (user.length ? encodeURIComponent(user) + "@" : "") + host + (path.length ? path : "/")
    }

    function show() {
        error = ""
        recent = Drives.recentServers()
        open()
        serverField.input.forceActiveFocus()
        serverField.input.selectAll()
    }
    function connect(uri) {
        if (!uri.length || Drives.connecting) return
        error = ""
        if (!rawAddress) Fs.setSetting("network/lastScheme", scheme)
        Drives.connectToServer(uri)
    }
    // Fill the fields back in from an address (clicking a recent server keeps it editable).
    function fillFrom(uri) {
        const m = /^([a-z0-9+.-]+):\/\/(?:([^@\/]*)@)?([^\/]*)(\/.*)?$/i.exec(uri)
        if (!m) { serverField.text = uri; return }
        let s = m[1].toLowerCase()
        if (s === "davs" || s === "dav") { secure = s === "davs"; s = "dav" }
        if (kinds.some(k => k.id === s)) scheme = s
        userField.text = m[2] ? decodeURIComponent(m[2]) : ""
        serverField.text = m[3]
        folderField.text = m[4] && m[4] !== "/" ? m[4].replace(/^\//, "") : ""
    }

    Connections {
        target: Drives
        function onServerConnected(uri, path) { root.close() }
        function onServerFailed(uri, message) { if (root.opened) root.error = message }
        function onRecentServersChanged() { root.recent = Drives.recentServers() }
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent.width - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape
    onClosed: if (Drives.connecting) Drives.cancelConnect()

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
        property string placeholder
        signal accepted
        signal edited
        width: parent ? parent.width : 0
        height: 52
        radius: Theme.radiusLg
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: inp.activeFocus ? Theme.primary : "transparent"
        opacity: enabled ? 1 : 0.5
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
            anchors.rightMargin: 16
            anchors.bottomMargin: 8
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
            Text {
                visible: !inp.text.length
                text: fld.placeholder
                font: inp.font
                color: Theme.outline
            }
        }
    }

    contentItem: Column {
        spacing: 14

        Row {
            spacing: 12
            Rectangle {
                width: 44; height: 44
                radius: 16
                color: Theme.primaryContainer
                Text {
                    anchors.centerIn: parent
                    text: Icons.serverNet
                    font.family: Theme.iconFont
                    font.pixelSize: 22
                    color: Theme.primaryContainerText
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Connect to server"
                font.family: Theme.font
                font.pixelSize: Theme.textTitle
                color: Theme.textColor
            }
        }

        // Kind of server
        Flow {
            width: parent.width
            spacing: 6
            opacity: root.rawAddress ? 0.4 : 1
            enabled: !root.rawAddress
            Repeater {
                model: root.kinds
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: root.scheme === modelData.id
                    width: kindText.implicitWidth + (on ? 40 : 26)
                    height: 34
                    radius: on ? 17 : Theme.radiusSm
                    color: on ? Theme.secondaryContainer : kindMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainer
                    Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                    Behavior on width { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            visible: parent.parent.on
                            anchors.verticalCenter: parent.verticalCenter
                            text: Icons.check
                            font.family: Theme.iconFont
                            font.pixelSize: 13
                            color: Theme.secondaryContainerText
                        }
                        Text {
                            id: kindText
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            font.family: Theme.font
                            font.pixelSize: Theme.textSm
                            color: parent.parent.on ? Theme.secondaryContainerText : Theme.textColor
                        }
                    }
                    MouseArea {
                        id: kindMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.scheme = modelData.id; root.error = "" }
                    }
                }
            }
        }
        Text {
            visible: !root.rawAddress
            width: parent.width
            wrapMode: Text.Wrap
            text: root.kind.hint
            font.family: Theme.font
            font.pixelSize: 11
            color: Theme.textVariant
        }

        Field {
            id: serverField
            onAccepted: root.connect(root.address)
            onEdited: root.error = ""
            label: "Server"
            placeholder: root.scheme === "smb" ? "nas.local, 192.168.1.20 or a full smb:// address"
                       : root.scheme === "dav" ? "cloud.example.com/remote.php/dav/files/me"
                       : "example.com, 192.168.1.20:" + root.kind.port + " or a full address"
        }
        Row {
            width: parent.width
            spacing: 10
            visible: !root.rawAddress
            Field {
                id: folderField
            onAccepted: root.connect(root.address)
            onEdited: root.error = ""
                width: (parent.width - 10) / 2
                label: root.kind.needsShare ? (root.scheme === "nfs" ? "Export path" : "Share") : "Folder (optional)"
                placeholder: root.scheme === "smb" ? "files" : root.scheme === "nfs" ? "srv/nfs" : "home/me"
            }
            Field {
                id: userField
            onAccepted: root.connect(root.address)
            onEdited: root.error = ""
                width: (parent.width - 10) / 2
                enabled: root.scheme !== "nfs"
                label: "User name (optional)"
                placeholder: root.scheme === "smb" ? "asked when needed" : "you"
            }
        }
        // WebDAV: http or https
        Item {
            visible: root.scheme === "dav" && !root.rawAddress
            width: parent.width
            height: 30
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text {
                    text: root.secure ? Icons.checkOn : Icons.checkOff
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: root.secure ? Theme.primary : Theme.outline
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Secure connection (HTTPS)"
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.secure = !root.secure }
        }

        // The address it'll use, so it can be checked (and copied for next time)
        Text {
            visible: root.address.length > 0
            width: parent.width
            elide: Text.ElideMiddle
            text: root.address
            font.family: Theme.monoFont
            font.pixelSize: 11
            color: Theme.textVariant
        }

        Rectangle {
            visible: root.error.length > 0
            width: parent.width
            height: errText.implicitHeight + 20
            radius: Theme.radiusLg
            color: Theme.alpha(Theme.red, 0.12)
            Text {
                id: errText
                x: 14
                y: 10
                width: parent.width - 28
                wrapMode: Text.Wrap
                text: root.error
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.red
            }
        }

        // Recent servers
        Column {
            visible: root.recent.length > 0
            width: parent.width
            spacing: 2
            Text {
                bottomPadding: 4
                text: "RECENT"
                font.family: Theme.font
                font.pixelSize: 10
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
                color: Theme.primary
            }
            Repeater {
                model: root.recent.slice(0, 5)
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 40
                    radius: Theme.radiusSm
                    color: recentMouse.containsMouse ? Theme.surfaceContainerHighest : "transparent"
                    MouseArea {
                        id: recentMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.fillFrom(modelData.uri); root.connect(modelData.uri) }
                    }
                    Text {
                        id: recentIcon
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: Icons.history
                        font.family: Theme.iconFont
                        font.pixelSize: 16
                        color: Theme.textVariant
                    }
                    Text {
                        anchors.left: recentIcon.right
                        anchors.leftMargin: 12
                        anchors.right: schemeText.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        text: modelData.label
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        color: Theme.textColor
                    }
                    Text {
                        id: schemeText
                        anchors.right: forget.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.scheme.toUpperCase()
                        font.family: Theme.font
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        color: Theme.outline
                    }
                    IconButton {
                        id: forget
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: 32
                        iconSize: 16
                        icon: Icons.close
                        tip: "Forget"
                        onClicked: Drives.forgetServer(modelData.uri)
                    }
                }
            }
        }

        Item {
            width: parent.width
            height: 40
            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                visible: Drives.connecting
                BusyDots { anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Connecting…"
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textVariant
                }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                M3Button {
                    style: "text"
                    text: Drives.connecting ? "Stop" : "Cancel"
                    onClicked: Drives.connecting ? Drives.cancelConnect() : root.close()
                }
                M3Button {
                    style: "filled"
                    text: "Connect"
                    enabled: root.address.length > 0 && !Drives.connecting
                    onClicked: root.connect(root.address)
                }
            }
        }
    }
}
