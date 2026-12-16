import QtQuick
import QtQuick.Controls
import Kansio

// Compress…: archive name, format, optional password (zip, and 7z when 7-Zip is installed).
Popup {
    id: root

    property var paths: []
    property string destDir
    property string format: String(Fs.setting("archive/format", "zip"))
    property bool usePassword: false
    property bool showPassword: false
    property bool hideNames: String(Fs.setting("archive/hideNames", "true")) !== "false"
    property bool have7z: false
    readonly property bool passwordFormat: format === "zip" || format === "7z"
    readonly property bool canPassword: format === "zip" || (format === "7z" && have7z)
    readonly property bool withPassword: canPassword && usePassword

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
        showPassword = false
        have7z = FileOps.has7z()
        open()
        nameField.forceActiveFocus()
        nameField.selectAll()
    }
    function accept() {
        const name = nameField.text.trim()
        if (!name.length) return
        Fs.setSetting("archive/format", format)
        if (format === "7z") Fs.setSetting("archive/hideNames", hideNames ? "true" : "false")
        FileOps.compress(paths, destDir, name, format, withPassword ? passField.text : "", hideNames)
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

        // Password (AES-256): zip by itself, 7z through 7-Zip
        component CheckRow: Item {
            id: cr
            property string label
            property string note
            property bool checked: false
            signal toggled
            width: parent ? parent.width : 0
            height: Math.max(32, crCol.implicitHeight + 6)
            opacity: enabled ? 1 : 0.5
            Text {
                id: crBox
                anchors.verticalCenter: parent.verticalCenter
                text: cr.checked && cr.enabled ? Icons.checkOn : Icons.checkOff
                font.family: Theme.iconFont
                font.pixelSize: 20
                color: cr.checked && cr.enabled ? Theme.primary : Theme.outline
            }
            Column {
                id: crCol
                anchors.left: crBox.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: cr.label
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
                Text {
                    visible: cr.note.length > 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: cr.note
                    font.family: Theme.font
                    font.pixelSize: 11
                    color: Theme.textVariant
                }
            }
            MouseArea {
                anchors.fill: parent
                enabled: cr.enabled
                cursorShape: Qt.PointingHandCursor
                onClicked: cr.toggled()
            }
        }
        CheckRow {
            visible: root.passwordFormat
            enabled: root.canPassword
            label: "Protect with a password (AES-256)"
            note: root.canPassword ? "" : "Needs 7-Zip for .7z (the 7zip package)"
            checked: root.usePassword
            onToggled: { root.usePassword = !root.usePassword; if (root.usePassword) passField.forceActiveFocus() }
        }
        Rectangle {
            visible: root.withPassword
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
                anchors.rightMargin: 48
                verticalAlignment: TextInput.AlignVCenter
                echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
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
            // A typo here would lock the archive for good: let it be checked.
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                size: 36
                iconSize: 18
                icon: root.showPassword ? Icons.eyeOff : Icons.eye
                tip: root.showPassword ? "Hide password" : "Show password"
                onClicked: root.showPassword = !root.showPassword
            }
        }

        CheckRow {
            visible: root.format === "7z" && root.withPassword
            label: "Hide the file names too"
            note: "Without the password, nobody can see what's inside"
            checked: root.hideNames
            onToggled: root.hideNames = !root.hideNames
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
            M3Button {
                style: "filled"
                text: "Compress"
                enabled: nameField.text.trim().length > 0 && !(root.withPassword && !passField.text.length)
                onClicked: root.accept()
            }
        }
    }
}
