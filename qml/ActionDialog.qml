import QtQuick
import QtQuick.Controls
import Kansio

// Makes or edits a custom action: a command of the user's own for the right-click menu.
Popup {
    id: root

    property var original: ({})
    readonly property bool isNew: !original.id
    property string icon: "flash"
    property var types: ["any"]
    property string mode: "background"
    property bool confirm: false
    property string shortcut
    property var shortcutFrom: ({}) // what has that key until this is saved
    property var verdict: ({})
    readonly property bool complete: nameField.text.trim().length > 0 && commandField.text.trim().length > 0
                                     && (types.length > 0 || extField.text.trim().length > 0) && !verdict.error

    // An action to edit, or nothing for a new one.
    function show(action) {
        original = action || {}
        fill(original)
        flick.contentY = 0
        open()
        nameField.forceActiveFocus()
    }
    function fill(a) {
        nameField.text = a.name || ""
        commandField.text = a.command || ""
        extField.text = a.extensions || ""
        icon = a.icon || "flash"
        types = a.types ? Array.from(a.types) : ["any"]
        mode = a.mode || "background"
        confirm = !!a.confirm
        shortcut = a.shortcut || ""
        shortcutFrom = {}
        verdict = Actions.check(commandField.text)
    }
    function accept() {
        if (!complete) return
        keyChips.release(shortcut, shortcutFrom)
        // Anything else that was in the file by hand stays.
        Actions.save(Object.assign({}, original, {
            name: nameField.text.trim(), command: commandField.text.trim(), icon: icon, types: types,
            extensions: extField.text.trim(), mode: mode, confirm: confirm, shortcut: shortcut
        }))
        close()
    }
    function toggleType(id) {
        if (id === "any") { types = types.includes("any") ? [] : ["any"]; return }
        const t = types.filter(x => x !== "any" && x !== id)
        if (!types.includes(id)) t.push(id)
        types = t
    }

    readonly property var iconNames: ["flash", "wand", "music", "videos", "pictures", "fileText", "codeTags", "terminal",
        "swapSides", "refresh", "fileArchive", "link", "send", "openWith", "history"]
    readonly property var typeOptions: [
        { id: "any", label: "Everything" }, { id: "file", label: "Files" }, { id: "folder", label: "Folders" },
        { id: "image", label: "Pictures" }, { id: "video", label: "Videos" }, { id: "audio", label: "Music" },
        { id: "text", label: "Text and code" }, { id: "archive", label: "Archives" }]
    readonly property var placeholders: [
        { id: "{file}", tip: "The file with its folder. Runs the command once for each file" },
        { id: "{files}", tip: "All selected files at once" },
        { id: "{name}", tip: "The file's name: song.mp3" },
        { id: "{stem}", tip: "The name without its ending: song" },
        { id: "{ext}", tip: "The ending: mp3" },
        { id: "{folder}", tip: "The folder the file is in" }]

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(600, parent.width - 48)
    height: Math.min(head.height + form.implicitHeight + 16 + foot.height, parent.height - 32)
    modal: true
    focus: true
    padding: 0
    closePolicy: keyChips.busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle { color: Theme.surfaceContainerHigh; radius: Theme.radiusXl }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.92; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    Timer { id: checkSoon; interval: 350; onTriggered: root.verdict = Actions.check(commandField.text) }

    component Label: Text {
        topPadding: 6
        leftPadding: 4
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        font.weight: Font.DemiBold
        color: Theme.primary
    }

    component Chip: Rectangle {
        id: chip
        property string text
        property bool on: false
        property bool mono: false
        property string tip
        signal clicked
        width: chipRow.implicitWidth + 24
        height: 32
        radius: on ? 16 : 8
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial } }
        color: on ? Theme.secondaryContainer : chipMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainer
        Row {
            id: chipRow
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
                anchors.verticalCenter: parent.verticalCenter
                text: chip.text
                font.family: chip.mono ? Theme.monoFont : Theme.font
                font.pixelSize: Theme.textSm
                color: chip.on ? Theme.secondaryContainerText : Theme.textColor
            }
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.clicked()
        }
        TipM3 {
            visible: chip.tip.length > 0 && chipMouse.containsMouse && !chipMouse.pressed
            text: chip.tip
        }
    }

    component Field: Rectangle {
        property alias text: input.text
        property alias input: input
        property string hint
        height: 44
        radius: Theme.radiusMd
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: input.activeFocus ? Theme.primary : "transparent"
        Text {
            visible: !input.text.length
            anchors.fill: input
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: parent.hint
            font: input.font
            color: Theme.outline
        }
        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            verticalAlignment: TextInput.AlignVCenter
            font.family: Theme.font
            font.pixelSize: Theme.textMd + 1
            color: Theme.textColor
            selectionColor: Theme.primaryContainer
            selectByMouse: true
            clip: true
            Keys.onReturnPressed: root.accept()
            Keys.onEnterPressed: root.accept()
        }
    }

    contentItem: Item {
        Item {
            id: head
            width: parent.width
            height: 68
            Text {
                x: 28
                anchors.verticalCenter: parent.verticalCenter
                text: root.isNew ? "New action" : "Edit action"
                font.family: Theme.font
                font.pixelSize: Theme.textTitle
                color: Theme.textColor
            }
        }

        Flickable {
            id: flick
            anchors.top: head.bottom
            anchors.bottom: foot.top
            width: parent.width
            contentHeight: form.implicitHeight + 16
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBarM3 {}

            Column {
                id: form
                x: 24
                width: parent.width - 48
                spacing: 8

                Label { visible: root.isNew; topPadding: 0; text: "Start from an example" }
                Flow {
                    visible: root.isNew
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: root.isNew ? Actions.examples() : []
                        delegate: Chip {
                            required property var modelData
                            text: modelData.name
                            onClicked: root.fill(modelData)
                        }
                    }
                }

                Label { text: "Name" }
                Field { id: nameField; width: parent.width; hint: "What the menu says" }
                Flow {
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: root.iconNames
                        delegate: Rectangle {
                            required property string modelData
                            readonly property bool on: root.icon === modelData
                            width: 32; height: 32
                            radius: on ? 10 : 16
                            color: on ? Theme.primary : iconMouse.containsMouse ? Theme.surfaceContainerHighest : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: Icons[parent.modelData]
                                font.family: Theme.iconFont
                                font.pixelSize: 17
                                color: parent.on ? Theme.primaryText : Theme.textVariant
                            }
                            MouseArea {
                                id: iconMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.icon = parent.modelData
                            }
                        }
                    }
                }

                Label { text: "Command" }
                Rectangle {
                    width: parent.width
                    height: Math.max(64, commandField.implicitHeight + 24)
                    radius: Theme.radiusMd
                    color: Theme.surfaceContainerHighest
                    border.width: 2
                    border.color: root.verdict.error ? Theme.red : commandField.activeFocus ? Theme.primary : "transparent"
                    TextEdit {
                        id: commandField
                        x: 14; y: 12
                        width: parent.width - 28
                        wrapMode: TextEdit.WrapAnywhere
                        textFormat: TextEdit.PlainText
                        font.family: Theme.monoFont
                        font.pixelSize: Theme.textMd
                        color: Theme.textColor
                        selectionColor: Theme.primaryContainer
                        selectByMouse: true
                        onTextChanged: checkSoon.restart()
                        Keys.onTabPressed: extField.input.forceActiveFocus()
                        Text {
                            visible: !commandField.text.length
                            text: "convert {file} {folder}/{stem}.png"
                            font: commandField.font
                            color: Theme.outline
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        cursorShape: Qt.IBeamCursor
                        onClicked: commandField.forceActiveFocus()
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: root.placeholders
                        delegate: Chip {
                            required property var modelData
                            mono: true
                            text: modelData.id
                            tip: modelData.tip
                            onClicked: {
                                commandField.remove(commandField.selectionStart, commandField.selectionEnd)
                                commandField.insert(commandField.cursorPosition, modelData.id)
                                commandField.forceActiveFocus()
                            }
                        }
                    }
                }
                Text {
                    width: parent.width
                    leftPadding: 4
                    wrapMode: Text.Wrap
                    text: root.verdict.error || root.verdict.warning
                          || "Click one to put it in the command. Spaces and quotes in file names are taken care of."
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: root.verdict.error ? Theme.red : root.verdict.warning ? Theme.yellow : Theme.textVariant
                }

                Label { text: "Show it for" }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: root.typeOptions
                        delegate: Chip {
                            required property var modelData
                            text: modelData.label
                            on: root.types.includes(modelData.id)
                            onClicked: root.toggleType(modelData.id)
                        }
                    }
                }
                Field {
                    id: extField
                    // Always there, so the dialog doesn't jump
                    enabled: !root.types.includes("any")
                    opacity: enabled ? 1 : 0.4
                    width: parent.width
                    hint: "Other endings too: blend, kra, psd"
                }

                Label { text: "How it runs" }
                SettingsDialog.Segmented {
                    restColor: Theme.surfaceContainer
                    options: [{ id: "background", label: "In the background" }, { id: "app", label: "Start an app" },
                              { id: "terminal", label: "In a terminal" }]
                    value: root.mode
                    onPicked: (id) => root.mode = id
                }
                Text {
                    width: parent.width
                    leftPadding: 4
                    wrapMode: Text.Wrap
                    text: root.mode === "app" ? "Starts it and leaves it alone, for programs with a window of their own"
                        : root.mode === "terminal" ? "Opens your terminal, and keeps it open until you press Enter"
                        : "With a progress card you can cancel, and a message when it's done or went wrong"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
                Item {
                    width: parent.width
                    height: Math.max(48, keyChips.implicitHeight + 16)
                    Text {
                        x: 4
                        height: 48
                        verticalAlignment: Text.AlignVCenter
                        text: "Shortcut"
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd + 1
                        color: Theme.textColor
                    }
                    KeyChips {
                        id: keyChips
                        anchors.right: parent.right
                        y: 8
                        single: true
                        owner: root.original.id ? "action:" + root.original.id : ""
                        keys: root.shortcut ? [root.shortcut] : []
                        onEdited: (keys, key, holder) => { root.shortcut = keys[0] || ""; root.shortcutFrom = holder }
                    }
                }
                Item {
                    width: parent.width
                    height: 48
                    Text {
                        x: 4
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Ask before running"
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd + 1
                        color: Theme.textColor
                    }
                    SettingsDialog.Switch_ {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        checked: root.confirm
                        onToggled: root.confirm = !root.confirm
                    }
                }
            }
        }

        Item {
            id: foot
            anchors.bottom: parent.bottom
            width: parent.width
            height: 72
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
                M3Button {
                    style: "filled"
                    text: root.isNew ? "Add" : "Save"
                    enabled: root.complete
                    opacity: enabled ? 1 : 0.4
                    onClicked: root.accept()
                }
            }
        }
    }
}
