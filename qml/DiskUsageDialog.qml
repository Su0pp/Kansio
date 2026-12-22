import QtQuick
import QtQuick.Controls
import Kansio

// What takes up space in a folder: a list, biggest first, next to a map where every tile is as
// large as its share. Double-click a folder to go into it.
BigDialog {
    id: root
    title: "Disk usage"
    icon: Icons.chart

    property string view: ""      // the folder shown, inside what was scanned
    property string selected: ""
    property string hovered: ""
    readonly property var rows: view.length && usage.revision ? usage.items(view) : []
    readonly property var picked: {
        const p = selected
        return rows.find(r => r.path === p) || tileModel.find(t => t.path === p) || null
    }
    property var tileModel: []

    signal showRequested(string path)
    signal openRequested(string path)
    signal trashRequested(string path)

    function show(path) {
        view = ""
        returnTo = ""
        selected = ""
        trashedHere = false
        open()
        usage.start(path)
        keys.forceActiveFocus()
    }
    function goTo(path) {
        view = path
        selected = ""
        hovered = ""
        list.currentIndex = -1
        list.positionViewAtBeginning()
    }
    function up() { if (view !== usage.path) { const from = view; goTo(Fs.parent(view)); selected = from } }
    property bool trashedHere: false
    // After an undo the sizes have to be counted again; stays in the same folder.
    function rescan() {
        if (!opened || !usage.path.length) return
        returnTo = view
        const p = usage.path
        view = ""
        usage.start(p)
        keys.forceActiveFocus()
    }
    property string returnTo: ""
    property var asked: []  // handed over to be trashed
    function checkGone() {
        if (!opened || !asked.length) return
        if (asked.includes(view)) goTo(Fs.parent(view))
        usage.forgetMissing(asked)
        asked = []
        selected = ""
    }
    onTrashRequested: (p) => { asked = asked.concat([p]); trashedHere = true }
    function refill() { tileModel = view.length && map.width > 20 && map.height > 20 ? usage.tiles(view, map.width, map.height) : [] }
    onClosed: { usage.clear(); tileModel = []; view = "" }
    onViewChanged: refill()

    readonly property var crumbs: {
        if (!view.length) return []
        const out = [{ name: Fs.displayName(usage.path), path: usage.path }]
        if (view !== usage.path) {
            let at = usage.path === "/" ? "" : usage.path
            for (const part of view.substring(usage.path === "/" ? 1 : usage.path.length + 1).split("/")) {
                at += "/" + part
                out.push({ name: part, path: at })
            }
        }
        return out
    }
    function kindOf(it) {
        if (!it.path) return "file"
        if (it.isDir) return "folder"
        const d = it.name.lastIndexOf(".")
        return Icons.kindOf(false, "", d > 0 ? it.name.substring(d + 1).toLowerCase() : "", false, it.name)
    }

    DiskUsage {
        id: usage
        onChanged: {
            // Trashed from under the view: go up to what's left.
            if (!running && path.length) {
                if (!root.view.length) { root.goTo(root.returnTo.length ? root.returnTo : path); root.returnTo = "" }
                else root.refill()
            }
        }
        onFailed: root.close()
    }

    headerExtra: [
        Row {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 48
            clip: true
            spacing: 2
            Repeater {
                model: root.crumbs
                delegate: Row {
                    required property var modelData
                    required property int index
                    readonly property bool last: index === root.crumbs.length - 1
                    Text {
                        visible: parent.index > 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: Icons.chevron
                        font.family: Theme.iconFont
                        font.pixelSize: 14
                        color: Theme.outline
                    }
                    Rectangle {
                        width: Math.min(220, crumbText.implicitWidth + 24)
                        height: 32
                        radius: 16
                        color: parent.last ? Theme.primaryContainer : crumbMouse.containsMouse ? Theme.surfaceContainerHighest : "transparent"
                        Text {
                            id: crumbText
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideMiddle
                            text: parent.parent.modelData.name
                            font.family: Theme.font
                            font.pixelSize: Theme.textMd
                            color: parent.parent.last ? Theme.primaryContainerText : Theme.textColor
                        }
                        MouseArea {
                            id: crumbMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.goTo(parent.parent.modelData.path)
                        }
                    }
                }
            }
        },
        IconButton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: !usage.running && root.view.length > 0
            icon: Icons.refresh
            tip: "Scan again"
            onClicked: root.rescan()
        }
    ]

    Item {
        id: keys
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (usage.running) return
            const go = (i) => {
                if (i < 0 || i >= root.rows.length) return
                list.currentIndex = i
                root.selected = root.rows[i].path
                list.positionViewAtIndex(i, ListView.Contain)
            }
            const at = root.rows.findIndex(r => r.path === root.selected)
            if (e.key === Qt.Key_Down) go(at + 1)
            else if (e.key === Qt.Key_Up) go(Math.max(0, at - 1))
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Right) {
                if (root.picked && root.picked.isDir) root.goTo(root.picked.path)
            }
            else if (e.key === Qt.Key_Backspace || e.key === Qt.Key_Left) root.up()
            else if (e.key === Qt.Key_Delete) { if (root.picked && root.picked.path) root.trashRequested(root.picked.path) }
            else return
            e.accepted = true
        }

        // ---- scanning
        Column {
            visible: usage.running
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -30
            width: Math.min(520, parent.width - 60)
            spacing: 12
            BusyDots { anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Fs.formatSize(usage.bytes)
                font.family: Theme.font
                font.pixelSize: 36
                color: Theme.textColor
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: usage.files.toLocaleString(Qt.locale("C"), "f", 0).replace(/,/g, " ") + " files so far"
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textVariant
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                text: Fs.prettyPath(usage.current)
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.outline
            }
            M3Button {
                anchors.horizontalCenter: parent.horizontalCenter
                style: "text"
                text: "Cancel"
                onClicked: root.close()
            }
        }

        // ---- list
        ListView {
            id: list
            visible: !usage.running
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.top: parent.top
            anchors.bottom: foot.top
            width: Math.min(340, parent.width * 0.4)
            clip: true
            model: root.rows
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                readonly property bool on: modelData.path.length > 0 && root.selected === modelData.path
                readonly property string kind: root.kindOf(modelData)
                width: list.width - 12
                height: 48
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: entry.on ? Theme.radiusLg : Theme.radiusMd
                    color: entry.on ? Theme.primaryContainer
                         : entryMouse.containsMouse || (root.hovered.length && root.hovered === entry.modelData.path) ? Theme.alpha(Theme.fg, 0.07) : "transparent"
                }
                Text {
                    id: entryIcon
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    text: Icons.glyph(entry.kind)
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: Icons.color(entry.kind)
                }
                Text {
                    anchors.left: entryIcon.right
                    anchors.leftMargin: 8
                    anchors.right: entrySize.left
                    anchors.rightMargin: 8
                    y: 8
                    elide: Text.ElideMiddle
                    text: entry.modelData.name
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: entry.on ? Theme.primaryContainerText : Theme.textColor
                }
                Text {
                    id: entrySize
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 9
                    text: Fs.formatSize(entry.modelData.size)
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: entry.on ? Theme.primaryContainerText : Theme.textVariant
                }
                Rectangle {
                    x: 44; y: 32
                    width: parent.width - 58
                    height: 5
                    radius: 2.5
                    color: Theme.alpha(Theme.fg, 0.08)
                    Rectangle {
                        width: Math.max(5, parent.width * entry.modelData.share)
                        height: parent.height
                        radius: 2.5
                        color: Icons.color(entry.kind)
                    }
                }
                MouseArea {
                    id: entryMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: entry.modelData.path.length > 0
                    onContainsMouseChanged: root.hovered = containsMouse ? entry.modelData.path : ""
                    onClicked: { root.selected = entry.modelData.path; keys.forceActiveFocus() }
                    onDoubleClicked: if (entry.modelData.isDir) root.goTo(entry.modelData.path)
                }
            }
        }

        // ---- map
        Item {
            id: map
            visible: !usage.running
            anchors.left: list.right
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.top: parent.top
            anchors.bottom: foot.top
            anchors.bottomMargin: 4
            onWidthChanged: resized.restart()
            onHeightChanged: resized.restart()
            Timer { id: resized; interval: 60; onTriggered: root.refill() }

            Repeater {
                model: root.tileModel
                delegate: Rectangle {
                    id: tileItem
                    required property var modelData
                    readonly property string kind: root.kindOf(modelData)
                    readonly property color accent: modelData.path.length ? Icons.color(kind) : Theme.outline
                    readonly property bool on: modelData.path.length > 0 && root.selected === modelData.path
                    readonly property bool hot: modelData.path.length > 0 && root.hovered === modelData.path
                    x: modelData.x; y: modelData.y
                    width: modelData.w; height: modelData.h
                    radius: Math.min(modelData.depth === 0 ? 14 : 8, width / 3, height / 3)
                    color: modelData.holds ? Qt.tint(Theme.surfaceContainer, Theme.alpha(accent, (hot ? 0.16 : 0.1) + modelData.depth * 0.03))
                                           : Qt.tint(Theme.surfaceContainer, Theme.alpha(accent, hot ? 0.5 : 0.34))
                    border.width: on ? 2 : 0
                    border.color: Theme.fg
                    Text {
                        visible: parent.width > 46 && parent.height > 18
                        x: 8
                        y: tileItem.modelData.holds ? 5 : Math.max(2, Math.min(6, (parent.height - implicitHeight) / 2))
                        width: parent.width - 16 - (sizeText.visible && sizeText.beside ? sizeText.implicitWidth + 8 : 0)
                        elide: Text.ElideRight
                        text: tileItem.modelData.name
                        font.family: Theme.font
                        font.pixelSize: tileItem.modelData.depth === 0 ? Theme.textSm : 11
                        font.weight: tileItem.modelData.holds ? Font.DemiBold : Font.Normal
                        color: Theme.textColor
                    }
                    Text {
                        id: sizeText
                        readonly property bool beside: tileItem.modelData.holds
                        visible: beside ? parent.width > 130 : parent.width > 46 && parent.height > 38
                        x: beside ? parent.width - implicitWidth - 9 : 8
                        y: beside ? 6 : 21
                        text: Fs.formatSize(tileItem.modelData.size)
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.textVariant
                    }
                }
            }
            MouseArea {
                id: mapMouse
                anchors.fill: parent
                hoverEnabled: true
                // The innermost tile here: they're listed from the outside in.
                function at(x, y) {
                    let hit = null
                    for (const t of root.tileModel)
                        if (x >= t.x && y >= t.y && x < t.x + t.w && y < t.y + t.h) hit = t
                    return hit
                }
                onPositionChanged: (m) => { const t = at(m.x, m.y); root.hovered = t ? t.path : "" }
                onExited: root.hovered = ""
                onClicked: (m) => {
                    const t = at(m.x, m.y)
                    root.selected = t ? t.path : ""
                    keys.forceActiveFocus()
                }
                onDoubleClicked: (m) => {
                    const t = at(m.x, m.y)
                    if (t && t.path) root.goTo(t.isDir ? t.path : Fs.parent(t.path))
                }
            }
        }
        Text {
            visible: !usage.running && root.view.length > 0 && root.rows.length === 0
            anchors.centerIn: map
            text: "Nothing in here"
            font.family: Theme.font
            font.pixelSize: Theme.textLg
            color: Theme.textVariant
        }

        // ---- what's picked, and what to do with it
        Item {
            id: foot
            visible: !usage.running
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 64
            Column {
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.right: buttons.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                readonly property var it: {
                    if (root.hovered.length) { const h = root.tileModel.find(t => t.path === root.hovered) || root.rows.find(r => r.path === root.hovered); if (h) return h }
                    return root.picked
                }
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: parent.it ? Fs.prettyPath(parent.it.path)
                                    : Fs.formatSize(usage.revision ? usage.sizeOf(root.view) : 0) + " in " + Fs.displayName(root.view)
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: parent.it ? Fs.formatSize(parent.it.size)
                        : usage.unreadable ? (usage.unreadable === 1 ? "1 folder" : usage.unreadable + " folders") + " couldn't be read, so they aren't counted"
                        : "Double-click a folder to go into it, Backspace to go back up"
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
            }
            Row {
                id: buttons
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                readonly property bool some: root.picked !== null && root.selected.length > 0
                M3Button {
                    style: "text"; icon: Icons.undo; text: "Undo"
                    visible: root.trashedHere && FileOps.undoLabel === "Undo move to Trash"
                    onClicked: FileOps.undo()
                }
                M3Button { style: "text"; icon: Icons.openWith; text: "Open"; visible: buttons.some && !root.picked.isDir; onClicked: root.openRequested(root.selected) }
                M3Button { visible: buttons.some; style: "tonal"; icon: Icons.folderOpen; text: "Show in folder"; onClicked: root.showRequested(root.selected) }
                M3Button { visible: buttons.some; style: "danger"; icon: Icons.trash; text: "Move to Trash"; onClicked: root.trashRequested(root.selected) }
            }
        }
    }
}
