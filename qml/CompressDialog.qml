import QtQuick
import QtQuick.Controls
import Kansio

// Compress…: archive name, format, optional password (zip).
Popup {
    id: root

    property var paths: []
    property string destDir
    property string format: String(Fs.setting("archive/format", "zip"))
    property bool usePassword: false

    readonly property var formats: [
        { id: "zip", label: ".zip", hint: "Opens everywhere" },
        { id: "tar.zst", label: ".tar.zst", hint: "Fast, small (Linux)" },
        { id: "tar.gz", label: ".tar.gz", hint: "Classic Linux archive" },
        { id: "tar.xz", label: ".tar.xz", hint: "Smallest, slower" },
        { id: "7z", label: ".7z", hint: "Small, needs 7-Zip on Windows" }
    ]

    function show(list, dest) {
        paths = list
        destDir = dest
        nameField.text = list.length === 1 ? Fs.fileName(list[0]).replace(/\.[^.\/]+$/, "") || Fs.fileName(list[0])
                                           : Fs.displayName(dest) === "Home" ? "Archive" : Fs.displayName(dest)
        passField.text = ""
        usePassword = false
        open()
        nameField.forceActiveFocus()
        nameField.selectAll()
    }
    function accept() {
        const name = nameField.text.trim()
        if (!name.length) return
        Fs.setSetting("archive/format", format)
        FileOps.compress(paths, destDir, name, format, format === "zip" && usePassword ? passField.text : "")
        close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(460, parent.width - 48)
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
        spacing: 14

        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: root.paths.length === 1 ? "Compress “" + Fs.fileName(root.paths[0] || "") + "”"
                                          : "Compress " + root.paths.length + " items"
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }

        // Name + extension
        Rectangle {
            width: parent.width
            height: 48
            radius: Theme.radiusLg
            color: Theme.surfaceContainerHighest
            border.width: 2
            border.color: nameField.activeFocus ? Theme.primary : "transparent"
            TextInput {
                id: nameField
                anchors.left: parent.left
                anchors.right: extLabel.left
                anchors.leftMargin: 16
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                font.family: Theme.font
                font.pixelSize: Theme.textLg
                color: Theme.textColor
                selectionColor: Theme.primaryContainer
                selectByMouse: true
                clip: true
                Keys.onReturnPressed: root.accept()
                Keys.onEnterPressed: root.accept()
            }
            Text {
                id: extLabel
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "." + root.format
                font.family: Theme.font
                font.pixelSize: Theme.textLg
                color: Theme.outline
            }
        }

        // Format choice: a list of pill rows
        Column {
            width: parent.width
            spacing: 4
            Repeater {
                model: root.formats
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: root.format === modelData.id
                    width: parent.width
                    height: 40
                    radius: on ? Theme.radiusMd : 20
                    color: on ? Theme.secondaryContainer : fm.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
                    Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                    Text {
                        id: radio
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.on ? Icons.check : Icons.fileArchive
                        font.family: Theme.iconFont
                        font.pixelSize: 16
                        color: parent.on ? Theme.secondaryContainerText : Theme.orange
                    }
                    Text {
                        anchors.left: radio.right
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        font.weight: Font.Medium
                        color: parent.on ? Theme.secondaryContainerText : Theme.textColor
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.hint
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: parent.on ? Theme.secondaryContainerText : Theme.outline
                    }
                    MouseArea { id: fm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.format = modelData.id }
                }
            }
        }

        // Password (zip only: AES-256)
        Item {
            visible: root.format === "zip"
            width: parent.width
            height: 32
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text {
                    text: root.usePassword ? Icons.checkOn : Icons.checkOff
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: root.usePassword ? Theme.primary : Theme.outline
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Protect with a password (AES-256)"
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: { root.usePassword = !root.usePassword; if (root.usePassword) passField.forceActiveFocus() }
            }
        }
        Rectangle {
            visible: root.format === "zip" && root.usePassword
            width: parent.width
            height: 44
            radius: Theme.radiusLg
            color: Theme.surfaceContainerHighest
            border.width: 2
            border.color: passField.activeFocus ? Theme.primary : "transparent"
            TextInput {
                id: passField
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                verticalAlignment: TextInput.AlignVCenter
                echoMode: TextInput.Password
                passwordCharacter: "•"
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
                clip: true
                Keys.onReturnPressed: root.accept()
                Text {
                    visible: !passField.text.length
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Password"
                    font: passField.font
                    color: Theme.outline
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button {
                style: "filled"
                text: "Compress"
                enabled: nameField.text.trim().length > 0 && !(root.format === "zip" && root.usePassword && !passField.text.length)
                onClicked: root.accept()
            }
        }
    }
}
