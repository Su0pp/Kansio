import QtQuick
import QtQuick.Controls
import Kansio

// Files with the same contents, in groups. Ticked ones go to the Trash; one copy of each
// always stays.
BigDialog {
    id: root
    title: "Duplicates"
    icon: Icons.duplicates

    property string folder: ""
    property bool showHidden: false
    property double minSize: 1000000

    signal showRequested(string path)
    signal trashRequested(var paths)

    function show(path) {
        folder = path
        trashedHere = false
        open()
        scan()
        keys.forceActiveFocus()
    }
    property bool trashedHere: false
    onTrashRequested: (paths) => { if (paths.length) trashedHere = true }
    function rescan() { if (opened) scan() }
    function scan() { finder.start(folder, minSize, showHidden) }
    function forget() { if (opened) finder.forgetMissing() }
    onClosed: finder.clear()

    DuplicateFinder { id: finder }

    headerExtra: [
        Text {
            anchors.left: parent.left
            anchors.right: sizes.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideMiddle
            text: "in " + Fs.prettyPath(root.folder)
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        },
        SettingsDialog.Segmented {
            id: sizes
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            options: [{ id: 1, label: "Any size" }, { id: 1000000, label: "Over 1 MB" }, { id: 100000000, label: "Over 100 MB" }]
            value: root.minSize
            onPicked: (id) => { root.minSize = id; root.scan() }
        }
    ]

    Item {
        id: keys
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Delete && finder.checkedCount > 0) root.trashRequested(finder.takeChecked())
            else return
            e.accepted = true
        }

        Column {
            visible: finder.running
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -30
            width: Math.min(460, parent.width - 60)
            spacing: 16
            BusyDots { anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                text: finder.phase
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
            }
            Rectangle {
                width: parent.width
                height: 6
                radius: 3
                color: Theme.secondaryContainer
                opacity: finder.progress >= 0 ? 1 : 0
                Rectangle {
                    width: Math.max(6, parent.width * Math.max(0, finder.progress))
                    height: 6
                    radius: 3
                    color: Theme.primary
                }
            }
            M3Button {
                anchors.horizontalCenter: parent.horizontalCenter
                style: "text"
                text: "Cancel"
                onClicked: root.close()
            }
        }

        EmptyState {
            visible: finder.finished && finder.groups === 0
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -30
            glyph: Icons.check
            accent: Theme.green
            title: "No duplicates"
            subtitle: "Every file here" + (root.minSize > 1 ? " over " + Fs.formatSize(root.minSize) : "") + " is one of a kind"
        }

        // ---- which ones to tick
        Item {
            id: tools
            visible: finder.finished && finder.groups > 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            height: 44
            Text {
                anchors.left: parent.left
                anchors.right: keepRow.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: (finder.groups === 1 ? "1 file has" : finder.groups + " files have") + " copies, taking " + Fs.formatSize(finder.wasted) + " extra"
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
            }
            Row {
                id: keepRow
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Tick all but the"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
                M3Button { height: 34; style: "text"; text: "oldest"; onClicked: finder.keep("oldest") }
                M3Button { height: 34; style: "text"; text: "newest"; onClicked: finder.keep("newest") }
                M3Button { height: 34; style: "text"; text: "shortest path"; onClicked: finder.keep("shortest") }
            }
        }

        ListView {
            id: list
            visible: tools.visible
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            anchors.top: tools.bottom
            anchors.topMargin: 4
            anchors.bottom: foot.top
            clip: true
            model: finder
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: row
                required property int index
                required property bool header
                required property string name
                required property string filePath
                required property string folder
                required property double size
                required property int copies
                required property double modified
                required property bool checked
                required property bool last
                readonly property string kind: {
                    const d = name.lastIndexOf(".")
                    return Icons.kindOf(false, "", d > 0 ? name.substring(d + 1).toLowerCase() : "", false, name)
                }
                width: list.width - 14
                height: header ? 60 : last ? 48 : 42

                // Header: the file itself
                FileGlyph {
                    id: glyph
                    visible: row.header
                    x: 8; y: 16
                    size: 36
                    kind: row.kind
                    filePath: row.header ? row.filePath : ""
                    modified: row.modified
                    thumbnail: true
                }
                Text {
                    visible: row.header
                    anchors.left: glyph.right
                    anchors.leftMargin: 12
                    anchors.right: headInfo.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: glyph.verticalCenter
                    elide: Text.ElideMiddle
                    text: row.name
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd + 1
                    font.weight: Font.Medium
                    color: Theme.textColor
                }
                Text {
                    id: headInfo
                    visible: row.header
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: glyph.verticalCenter
                    text: row.copies + " × " + Fs.formatSize(row.size)
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }

                // One of the copies
                Rectangle {
                    visible: !row.header
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.right: parent.right
                    height: 40
                    radius: Theme.radiusMd
                    color: row.checked ? Theme.alpha(Theme.red, 0.13) : rowMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            keys.forceActiveFocus()
                            if (!finder.toggle(row.index)) nudge.restart()
                        }
                    }
                    // The last copy can't be ticked: a small shake says no.
                    SequentialAnimation {
                        id: nudge
                        NumberAnimation { target: box; property: "x"; to: 18; duration: 50 }
                        NumberAnimation { target: box; property: "x"; to: 8; duration: 70 }
                        NumberAnimation { target: box; property: "x"; to: 12; duration: 60 }
                    }
                    Text {
                        id: box
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.checked ? Icons.trash : Icons.checkOff
                        font.family: Theme.iconFont
                        font.pixelSize: 18
                        color: row.checked ? Theme.red : Theme.outline
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 44
                        anchors.right: when.left
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: Fs.prettyPath(row.filePath)
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        font.strikeout: row.checked
                        color: row.checked ? Theme.textVariant : Theme.textColor
                    }
                    Text {
                        id: when
                        anchors.right: showButton.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: Fs.formatDate(row.modified)
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.textVariant
                    }
                    IconButton {
                        id: showButton
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        size: 34; iconSize: 17
                        icon: Icons.folderOpen
                        tip: "Show in folder"
                        onClicked: root.showRequested(row.filePath)
                    }
                }
            }
        }

        Item {
            id: foot
            visible: finder.finished && (tools.visible || root.trashedHere)
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 64
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.right: footRow.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: !tools.visible ? "" : finder.checkedCount ? finder.checkedCount + (finder.checkedCount === 1 ? " file" : " files") + " ticked, " + Fs.formatSize(finder.checkedBytes)
                                          : "Tick the copies you don't need. One of each always stays"
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textVariant
            }
            Row {
                id: footRow
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                M3Button {
                    style: "text"; icon: Icons.undo; text: "Undo"
                    visible: root.trashedHere && FileOps.undoLabel === "Undo move to Trash"
                    onClicked: FileOps.undo()
                }
                M3Button { visible: finder.checkedCount > 0; style: "text"; text: "Untick all"; onClicked: finder.keep("") }
                M3Button { visible: finder.checkedCount > 0; style: "danger"; icon: Icons.trash; text: "Move to Trash"; onClicked: root.trashRequested(finder.takeChecked()) }
            }
        }
    }
}
