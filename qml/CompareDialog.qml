import QtQuick
import QtQuick.Controls
import Kansio

// The differences between two folders, and which of them to copy where.
BigDialog {
    id: root
    title: "Copy differences"
    icon: Icons.compare

    property FolderCompare compare: null
    property bool keepReplaced: true

    signal showRequested(string rel)
    signal copyRequested(var plan, bool keepReplaced)

    // Shown from the active side's point of view: from there to the other one.
    function show(c, activeSide) {
        compare = c
        c.direction = activeSide === 0 ? "right" : "left"
        c.tick("usual")
        list.positionViewAtBeginning()
        open()
        keys.forceActiveFocus()
    }
    function go() {
        if (!compare || compare.running || !(compare.ticked.count > 0)) return
        const p = compare.plan()
        close()
        copyRequested(p, keepReplaced)
    }
    readonly property var ticked: compare ? compare.ticked : ({ count: 0, bytes: 0, replaced: 0, removed: 0 })

    headerExtra: [
        SettingsDialog.Segmented {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            options: [{ id: "right", label: "Left to right" }, { id: "left", label: "Right to left" }, { id: "both", label: "Both ways" }]
            value: root.compare ? root.compare.direction : "right"
            onPicked: (id) => { root.compare.direction = id; keys.forceActiveFocus() }
        }
    ]

    Item {
        id: keys
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) root.go()
            else if (e.key === Qt.Key_A && (e.modifiers & Qt.ControlModifier)) root.compare.tick("all")
            else return
            e.accepted = true
        }

        // ---- the two folders, as headings
        Item {
            id: heads
            anchors.left: list.left
            width: list.width - 14
            height: 36
            Row {
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0
                M3Button { height: 32; style: "text"; text: "Usual"; onClicked: root.compare.tick("usual") }
                M3Button { height: 32; style: "text"; text: "All"; onClicked: root.compare.tick("all") }
                M3Button { height: 32; style: "text"; text: "None"; onClicked: root.compare.tick("none") }
            }
            Text {
                x: parent.width * 0.46
                width: parent.width * 0.22
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: root.compare ? Fs.prettyPath(root.compare.left) : ""
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                font.weight: Font.DemiBold
                color: Theme.primary
            }
            Text {
                x: parent.width * 0.74
                width: parent.width * 0.26 - 44
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: root.compare ? Fs.prettyPath(root.compare.right) : ""
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                font.weight: Font.DemiBold
                color: Theme.primary
            }
        }

        ListView {
            id: list
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            anchors.top: heads.bottom
            anchors.topMargin: 2
            anchors.bottom: foot.top
            clip: true
            spacing: 2
            model: root.compare
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Rectangle {
                id: row
                required property int index
                required property string name
                required property string folder
                required property string rel
                required property string diff
                required property bool isDir
                required property double files
                required property double leftSize
                required property double leftTime
                required property double rightSize
                required property double rightTime
                required property string action
                required property bool risky
                required property bool checked
                readonly property bool removes: action.startsWith("remove")
                readonly property bool newerLeft: diff === "newerLeft"
                readonly property bool newerRight: diff === "newerRight"
                readonly property string kind: {
                    const d = name.lastIndexOf(".")
                    return Icons.kindOf(isDir, "", d > 0 ? name.substring(d + 1).toLowerCase() : "", false, name)
                }
                width: list.width - 14
                height: 48
                radius: Theme.radiusMd
                color: checked ? Theme.alpha(removes ? Theme.red : risky ? Theme.yellow : Theme.primary, rowMouse.containsMouse ? 0.17 : 0.12)
                               : rowMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh

                component Info: Column {
                    id: info
                    property double size
                    property double time
                    property bool newer
                    visible: size >= 0
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.isDir ? row.files + (row.files === 1 ? " file" : " files") + "  ·  " + Fs.formatSize(info.size) : Fs.formatSize(info.size)
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.textColor
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: Fs.formatDate(info.time) + (info.newer ? "  ·  newer" : "")
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: info.newer ? Theme.cyan : Theme.textVariant
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: row.action.length ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: { keys.forceActiveFocus(); root.compare.toggle(row.index) }
                }
                Text {
                    id: box
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.checked ? Icons.checkOn : Icons.checkOff
                    opacity: row.action.length ? 1 : 0.25
                    font.family: Theme.iconFont
                    font.pixelSize: 18
                    color: !row.checked ? Theme.outline : row.removes ? Theme.red : Theme.primary
                }
                Text {
                    id: kindIcon
                    x: 44
                    anchors.verticalCenter: parent.verticalCenter
                    text: Icons.glyph(row.kind)
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: Icons.color(row.kind)
                }
                Column {
                    x: 76
                    width: row.width * 0.46 - 88
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: row.name
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        color: Theme.textColor
                    }
                    Text {
                        visible: row.folder.length > 0
                        width: parent.width
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: row.folder
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.textVariant
                    }
                }
                Info { x: row.width * 0.46; width: row.width * 0.22; size: row.leftSize; time: row.leftTime; newer: row.newerLeft }
                Rectangle {
                    x: row.width * 0.71 - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32
                    radius: row.checked ? 10 : 16
                    color: !row.checked ? "transparent" : row.removes ? Theme.red : row.risky ? Theme.yellow : Theme.primary
                    Text {
                        anchors.centerIn: parent
                        text: row.removes ? Icons.trash : row.action === "copyRight" ? Icons.arrowRight
                            : row.action === "copyLeft" ? Icons.arrowLeft : Icons.gitLetter("differs")
                        font.family: row.action.length ? Theme.iconFont : Theme.font
                        font.pixelSize: 17
                        color: row.checked ? Theme.bgDark : Theme.outline
                    }
                }
                Info { x: row.width * 0.74; width: row.width * 0.26 - 44; size: row.rightSize; time: row.rightTime; newer: row.newerRight }
                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    size: 34; iconSize: 17
                    icon: Icons.folderOpen
                    tip: "Show on both sides"
                    onClicked: root.showRequested(row.rel)
                }
            }
        }

        // ---- what's going to happen
        Item {
            id: foot
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 72
            Column {
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.right: keepRow.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: {
                        const t = root.ticked, copies = t.count - t.removed, out = []
                        if (copies) out.push("Copies " + copies + (copies === 1 ? " item" : " items") + ", " + Fs.formatSize(t.bytes))
                        if (t.replaced) out.push("replaces " + t.replaced)
                        if (t.removed) out.push((out.length ? "moves " : "Moves ") + t.removed + " to the Trash")
                        return out.length ? out.join("  ·  ") : "Nothing ticked"
                    }
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: root.compare && root.compare.direction === "both"
                          ? "The newer one wins. Files where that isn't clear are left alone"
                          : "Not ticked by itself: what would replace a newer file, or remove one"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
            }
            Row {
                id: keepRow
                anchors.right: buttons.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                visible: root.ticked.replaced > 0
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Keep replaced files in the Trash"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
                SettingsDialog.Switch_ {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: root.keepReplaced
                    onToggled: root.keepReplaced = !root.keepReplaced
                }
            }
            Row {
                id: buttons
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
                M3Button {
                    style: "filled"
                    text: root.ticked.removed && root.ticked.removed === root.ticked.count ? "Move to Trash" : "Copy"
                    enabled: root.ticked.count > 0
                    onClicked: root.go()
                }
            }
        }
    }
}
