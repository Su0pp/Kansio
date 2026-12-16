import QtQuick
import QtQuick.Controls
import Kansio

// Who can read, change and run the selected items, and who owns them.
// Items that belong to someone else are changed through polkit (one password prompt).
Popup {
    id: root

    property var paths: []
    property var start: ({})        // FileOps.permissionsOf(paths)
    property int mode: 0
    property string owner: ""
    property string group: ""
    property bool recursive: false
    // Opens a list to pick from (Main's context menu), at window coordinates.
    signal pickRequested(var items, real x, real y)

    function show(list) {
        paths = list
        start = FileOps.permissionsOf(list)
        mode = start.mode
        owner = start.owner
        group = start.group
        recursive = false
        open()
        body.forceActiveFocus()
    }
    function bit(shift) { return (mode >> shift) & 1 }
    function toggle(shift) { mode = mode ^ (1 << shift) }
    function apply() {
        const changedMode = mode !== start.mode || start.mixed || recursive
        FileOps.changePermissions(paths, changedMode ? mode : -1,
                                  owner !== start.owner ? owner : "",
                                  group !== start.group ? group : "", recursive)
        close()
    }
    readonly property string runWord: start.allDir ? "Open" : start.anyDir ? "Run / open" : "Run"
    readonly property string modeText: (mode & 511).toString(8).padStart(3, "0")

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(500, parent.width - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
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

    component Chip: Rectangle {
        id: chip
        property string label
        property bool on: false
        signal clicked
        width: chipText.implicitWidth + (on ? 40 : 28)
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

    // A labelled value you click to pick from a list (owner, group).
    component Picker: Rectangle {
        id: pk
        property string label
        property string value
        signal clicked(real x, real y)
        width: parent ? (parent.width - 8) / 2 : 0
        height: 56
        radius: Theme.radiusLg
        color: pkMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainer
        Column {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 48
            Text { text: pk.label; font.family: Theme.font; font.pixelSize: 11; color: Theme.textVariant }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: pk.value || "Mixed"
                font.family: Theme.font
                font.pixelSize: Theme.textMd + 1
                color: Theme.textColor
            }
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: Icons.chevronDown
            font.family: Theme.iconFont
            font.pixelSize: 16
            color: Theme.textVariant
        }
        MouseArea {
            id: pkMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                const p = pk.mapToItem(null, 0, pk.height + 4)
                pk.clicked(p.x, p.y)
            }
        }
    }

    contentItem: Item {
        id: body
        implicitHeight: col.implicitHeight + 48
        focus: true
        Keys.onReturnPressed: root.apply()
        Keys.onEnterPressed: root.apply()

        Column {
            id: col
            x: 24
            y: 24
            width: parent.width - 48
            spacing: 14

            Column {
                width: parent.width
                spacing: 2
                Text {
                    text: "Permissions"
                    font.family: Theme.font
                    font.pixelSize: Theme.textTitle
                    color: Theme.textColor
                }
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: root.paths.length === 1 ? Fs.fileName(root.paths[0]) : root.paths.length + " items"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
            }

            Row {
                width: parent.width
                spacing: 8
                Picker {
                    label: "Owner"
                    value: root.owner
                    onClicked: (x, y) => root.pickRequested(FileOps.users().map(u => ({
                        label: u.name + (u.me ? " (you)" : ""), icon: u.name === root.owner ? Icons.check : "",
                        action: () => root.owner = u.name })), x, y)
                }
                Picker {
                    label: "Group"
                    value: root.group
                    onClicked: (x, y) => root.pickRequested(FileOps.groups().map(g => ({
                        label: g.name + (g.mine ? " (yours)" : ""), icon: g.name === root.group ? Icons.check : "",
                        action: () => root.group = g.name })), x, y)
                }
            }

            // Access: one row per class, chips for read / write / run
            Rectangle {
                width: parent.width
                height: access.implicitHeight + 16
                radius: Theme.radiusLg
                color: Theme.surfaceContainer
                Column {
                    id: access
                    x: 14
                    y: 8
                    width: parent.width - 28
                    Repeater {
                        model: [["Owner", 6], ["Group", 3], ["Everyone else", 0]]
                        delegate: Item {
                            required property var modelData
                            width: access.width
                            height: 46
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData[0]
                                font.family: Theme.font
                                font.pixelSize: Theme.textSm
                                color: Theme.textVariant
                            }
                            Row {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                // Fixed-width cells so the columns line up from row to row
                                Item { width: 84; height: 34; Chip { anchors.centerIn: parent; label: "Read"; on: root.bit(modelData[1] + 2); onClicked: root.toggle(modelData[1] + 2) } }
                                Item { width: 84; height: 34; Chip { anchors.centerIn: parent; label: "Write"; on: root.bit(modelData[1] + 1); onClicked: root.toggle(modelData[1] + 1) } }
                                Item { width: root.runWord.length > 4 ? 116 : 84; height: 34; Chip { anchors.centerIn: parent; label: root.runWord; on: root.bit(modelData[1]); onClicked: root.toggle(modelData[1]) } }
                            }
                        }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Mode"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
                Rectangle {
                    width: 64
                    height: 34
                    radius: 17
                    color: Theme.surfaceContainer
                    border.width: modeInput.activeFocus ? 2 : 0
                    border.color: Theme.primary
                    TextInput {
                        id: modeInput
                        anchors.centerIn: parent
                        text: root.modeText
                        maximumLength: 3
                        validator: RegularExpressionValidator { regularExpression: /[0-7]{0,3}/ }
                        font.family: Theme.monoFont
                        font.pixelSize: Theme.textMd
                        color: Theme.textColor
                        selectByMouse: true
                        onTextEdited: if (text.length === 3) root.mode = parseInt(text, 8)
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.start.mixed === true
                    text: "Items differ: this sets them all"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.yellow
                }
            }

            // Folders: also change what's inside
            Rectangle {
                visible: root.start.anyDir === true
                width: parent.width
                height: 60
                radius: Theme.radiusLg
                color: recMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainer
                Column {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 100
                    Text { text: "Apply to everything inside"; font.family: Theme.font; font.pixelSize: Theme.textMd; color: Theme.textColor }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "Files inside keep “Run” only if they could already be run"
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.textVariant
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 52; height: 32; radius: 16
                    color: root.recursive ? Theme.primary : Theme.surfaceContainerHighest
                    border.width: root.recursive ? 0 : 2
                    border.color: Theme.outline
                    Rectangle {
                        width: root.recursive ? 24 : 16; height: width; radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        x: root.recursive ? parent.width - 4 - width : 8
                        color: root.recursive ? Theme.primaryText : Theme.outline
                        Behavior on x { NumberAnimation { duration: Theme.durFastSpatial } }
                    }
                }
                MouseArea { id: recMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.recursive = !root.recursive }
            }

            Text {
                visible: root.start.mine === false
                width: parent.width
                wrapMode: Text.Wrap
                text: "Some of this belongs to someone else, so you'll be asked for the administrator password."
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.textVariant
            }

            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
                M3Button { text: "Apply"; onClicked: root.apply() }
            }
        }
    }
}
