import QtQuick
import Kansio
import QtQuick.Controls

Item {
    id: root

    property string currentPath
    signal navigateTo(string path)
    signal dropOn(var urls, string path)
    signal driveClicked(string id)
    signal driveEject(string id)
    signal driveMenu(string id, real x, real y)

    property var places: Fs.places()
    property var bookmarks: Fs.bookmarks()
    property var drives: Fs.drives()
    property int trashCount: Fs.trashCount()

    function refreshTrash() { trashCount = Fs.trashCount() }
    function reload() {
        places = Fs.places()
        bookmarks = Fs.bookmarks()
        drives = Fs.drives()
    }

    // Drives come and go (USB sticks), bookmarks can be edited by other apps.
    Timer {
        interval: 4000
        running: true
        repeat: true
        onTriggered: {
            root.bookmarks = Fs.bookmarks()
            root.drives = Fs.drives()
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
                    onFilesDropped: (urls) => root.dropOn(urls, modelData.path)
                }
            }

            SectionLabel { text: "BOOKMARKS"; visible: root.bookmarks.length > 0 }
            Repeater {
                model: root.bookmarks
                delegate: SidebarItem {
                    required property var modelData
                    width: col.width
                    name: modelData.name
                    path: modelData.path
                    kind: modelData.kind
                    active: root.currentPath === modelData.path
                    onClicked: root.navigateTo(modelData.path)
                    onFilesDropped: (urls) => root.dropOn(urls, modelData.path)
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
                    onEjectClicked: root.driveEject(driveId)
                    onMenuRequested: (x, y) => root.driveMenu(driveId, x, y)
                    onFilesDropped: (urls) => root.dropOn(urls, mountPoint)
                }
            }
        }
    }
}
