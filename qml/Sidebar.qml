import QtQuick
import Kansio
import QtQuick.Controls

Item {
    id: root

    property string currentPath
    signal navigateTo(string path)
    signal openInNewTab(string path)
    signal dropOn(var urls, string path)
    signal driveClicked(string id)
    signal driveEject(string id)
    signal driveMenu(string id, real x, real y)
    // The system drive: always mounted, not one of UDisks2's here
    signal systemMenu(string path, real x, real y)
    signal bookmarkMenu(string path, string name, real x, real y)
    signal placeMenu(string path, real x, real y)
    signal connectRequested
    // True while a drag that started in Kansio is in progress (shows the bookmark drop zone).
    property bool dragActive: false

    function bookmarkUrls(urls) {
        for (let i = 0; i < urls.length; ++i) {
            const u = urls[i].toString()
            if (u.startsWith("file://")) {
                const p = decodeURIComponent(u.substring(7))
                if (Fs.isDir(p)) Fs.addBookmark(p)
            }
        }
    }
    Connections {
        target: Fs
        function onBookmarksChanged() { root.bookmarks = Fs.bookmarks() }
    }

    property var places: Fs.places()
    property var bookmarks: Fs.bookmarks()
    property var drives: Fs.drives()
    property int trashCount: Fs.trashCount()

    function refreshTrash() { trashCount = Fs.trashCount() }

    ListModel { id: bmModel }
    property bool reordering: false
    // Mirror `bookmarks` into the list model (left alone mid-drag).
    function syncBookmarks() {
        if (reordering) return
        let same = bmModel.count === bookmarks.length
        for (let i = 0; same && i < bookmarks.length; ++i)
            same = bmModel.get(i).path === bookmarks[i].path && bmModel.get(i).name === bookmarks[i].name
        if (same) return
        bmModel.clear()
        for (const b of bookmarks) bmModel.append({ name: b.name, path: b.path, kind: b.kind })
    }
    onBookmarksChanged: syncBookmarks()
    Component.onCompleted: syncBookmarks()
    function commitBookmarkOrder() {
        const paths = []
        for (let i = 0; i < bmModel.count; ++i) paths.push(bmModel.get(i).path)
        Fs.reorderBookmarks(paths)
    }
    function reload() {
        places = Fs.places()
        bookmarks = Fs.bookmarks()
        drives = Fs.drives()
    }

    // Drives come and go (USB sticks), bookmarks can be edited by other apps.
    Timer {
        interval: Qt.application.active ? 4000 : 15000
        running: true
        repeat: true
        onTriggered: {
            // Only what's different: a new list makes all its rows again.
            const b = Fs.bookmarks(), d = Fs.drives()
            if (JSON.stringify(b) !== JSON.stringify(root.bookmarks)) root.bookmarks = b
            if (JSON.stringify(d) !== JSON.stringify(root.drives)) root.drives = d
            root.trashCount = Fs.trashCount()
        }
    }

    component SectionLabel: Text {
        leftPadding: 18
        topPadding: 14
        bottomPadding: 6
        font.family: Theme.font
        font.pixelSize: 11
        font.weight: Font.DemiBold
        font.letterSpacing: 0.6
        color: Theme.outline
    }

    // Holds the back / forward / up buttons (placed by Main), aligned with the toolbar.
    property alias headerSlot: header
    Item {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: 18
        anchors.leftMargin: 10
        height: 44
    }

    Flickable {
        id: sideFlick
        anchors.top: header.bottom
        anchors.topMargin: 6
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        contentHeight: col.implicitHeight + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: sideFlick }

        Column {
            id: col
            width: sideFlick.width - 12
            x: 6

            SectionLabel { text: "PLACES" }
            Repeater {
                model: root.places
                delegate: SidebarItem {
                    required property var modelData
                    width: col.width
                    name: modelData.name
                    path: modelData.path
                    kind: modelData.kind
                    active: root.currentPath === modelData.path
                    detail: modelData.kind === "trash" && root.trashCount > 0 ? String(root.trashCount) : ""
                    onClicked: root.navigateTo(modelData.path)
                    onMiddleClicked: root.openInNewTab(modelData.path)
                    onMenuRequested: (x, y) => root.placeMenu(modelData.path, x, y)
                    onFilesDropped: (urls) => root.dropOn(urls, modelData.path)
                }
            }

            // Section label doubles as a drop target for bookmarking folders.
            Item {
                width: col.width
                height: bmLabel.implicitHeight
                visible: root.bookmarks.length > 0 || root.dragActive
                SectionLabel { id: bmLabel; text: "BOOKMARKS" }
                DropArea {
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onEntered: (d) => d.accept(Qt.LinkAction)
                    onDropped: (d) => { root.bookmarkUrls(d.urls); d.accept(Qt.LinkAction) }
                }
            }
            // Bookmarks: drag a row up or down to reorder.
            Column {
                id: bmCol
                width: col.width
                move: Transition {
                    NumberAnimation {
                        properties: "y"
                        duration: Theme.durSpatial
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.curveSpatial
                    }
                }
                Repeater {
                    model: bmModel
                    delegate: Item {
                        id: slot
                        required property string name
                        required property string path
                        required property string kind
                        required property int index
                        width: bmCol.width
                        height: row.implicitHeight

                        SidebarItem {
                            id: row
                            width: slot.width
                            name: slot.name
                            path: slot.path
                            kind: slot.kind
                            active: root.currentPath === slot.path
                            dragTarget: row
                            onClicked: root.navigateTo(slot.path)
                            onMiddleClicked: root.openInNewTab(slot.path)
                            onFilesDropped: (urls) => root.dropOn(urls, slot.path)
                            onMenuRequested: (x, y) => root.bookmarkMenu(slot.path, slot.name, x, y)

                            Drag.active: dragging
                            Drag.source: slot
                            Drag.hotSpot.x: width / 2
                            Drag.hotSpot.y: height / 2
                            Drag.keys: ["kansio-bookmark"]

                            // Lifted while dragging: floats above the list, a bit larger.
                            states: State {
                                when: row.dragging
                                ParentChange { target: row; parent: root }
                                PropertyChanges { target: row; z: 100; scale: 1.04; opacity: 0.95 }
                            }
                            onDraggingChanged: {
                                if (dragging) return
                                x = 0
                                y = 0
                                root.commitBookmarkOrder()
                            }
                        }
                        // Other rows make way as the dragged one passes over them.
                        DropArea {
                            anchors.fill: parent
                            keys: ["kansio-bookmark"]
                            onEntered: (d) => {
                                if (d.source && d.source.index !== slot.index)
                                    bmModel.move(d.source.index, slot.index, 1)
                            }
                        }
                    }
                }
            }
            // While dragging folders: a target to pin them as bookmarks.
            Item {
                width: col.width
                height: visible ? 50 : 0
                visible: root.dragActive || addZone.containsDrag
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    radius: addZone.containsDrag ? Theme.radiusMd : height / 2
                    color: addZone.containsDrag ? Theme.alpha(Theme.magenta, 0.22) : "transparent"
                    border.width: 1.5
                    border.color: addZone.containsDrag ? Theme.magenta : Theme.alpha(Theme.magenta, 0.5)
                    Behavior on radius {
                        NumberAnimation {
                            duration: Theme.durFastSpatial
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: Theme.curveFastSpatial
                        }
                    }
                    Row {
                        anchors.centerIn: parent
                        spacing: 8
                        Text {
                            text: Icons.bookmark
                            font.family: Theme.iconFont
                            font.pixelSize: 16
                            color: Theme.magenta
                        }
                        Text {
                            text: "Drop to bookmark"
                            font.family: Theme.font
                            font.pixelSize: Theme.textSm
                            color: Theme.magenta
                        }
                    }
                }
                DropArea {
                    id: addZone
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onEntered: (d) => d.accept(Qt.LinkAction)
                    onDropped: (d) => { root.bookmarkUrls(d.urls); d.accept(Qt.LinkAction) }
                }
            }

            SectionLabel { text: "DRIVES" }
            // The system disk always comes from the mounted root.
            Repeater {
                model: root.drives.filter(d => d.kind === "system" || !Drives.available)
                delegate: SidebarItem {
                    required property var modelData
                    width: col.width
                    name: modelData.name
                    path: modelData.path
                    kind: modelData.kind
                    active: root.currentPath === modelData.path
                    usage: modelData.total > 0 ? 1 - modelData.free / modelData.total : -1
                    onClicked: root.navigateTo(modelData.path)
                    onMiddleClicked: root.openInNewTab(modelData.path)
                    onMenuRequested: (x, y) => root.systemMenu(modelData.path, x, y)
                    onFilesDropped: (urls) => root.dropOn(urls, modelData.path)
                }
            }
            // Everything else from UDisks2: USB sticks, other partitions, encrypted drives.
            Repeater {
                model: Drives
                delegate: SidebarItem {
                    required property string driveId
                    required name
                    required detail
                    required kind
                    required property string mountPoint
                    required property bool mounted
                    required property bool canEject
                    required property bool locked
                    required busy
                    required property double total
                    required property double free
                    width: col.width
                    path: mountPoint
                    active: mounted && root.currentPath === mountPoint
                    dimmed: !mounted
                    usage: mounted && total > 0 ? 1 - free / total : -1
                    // Removable drives, and things mounted on demand (/run/media): not fstab mounts.
                    ejectable: canEject || (mounted && (mountPoint.startsWith("/run/media/") || mountPoint.startsWith("/media/")))
                    acceptsDrops: mounted
                    onClicked: root.driveClicked(driveId)
                    onMiddleClicked: if (mounted) root.openInNewTab(mountPoint)
                    onEjectClicked: root.driveEject(driveId)
                    onMenuRequested: (x, y) => root.driveMenu(driveId, x, y)
                    onFilesDropped: (urls) => root.dropOn(urls, mountPoint)
                }
            }
            // Network shares appear above once connected.
            SidebarItem {
                visible: Drives.canConnect
                width: col.width
                name: "Connect to server…"
                kind: "connect"
                dimmed: true
                onClicked: root.connectRequested()
            }
        }
    }
}
