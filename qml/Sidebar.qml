import QtQuick
import Kansio
import QtQuick.Controls

Item {
    id: root

    property string currentPath
    signal navigateTo(string path)

    property var places: Fs.places()
    property var bookmarks: Fs.bookmarks()
    property var drives: Fs.drives()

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
                    onClicked: root.navigateTo(modelData.path)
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
                }
            }

            SectionLabel { text: "DRIVES"; visible: root.drives.length > 0 }
            Repeater {
                model: root.drives
                delegate: SidebarItem {
                    required property var modelData
                    width: col.width
                    name: modelData.name
                    path: modelData.path
                    kind: modelData.kind
                    active: root.currentPath === modelData.path
                    usage: modelData.total > 0 ? 1 - modelData.free / modelData.total : -1
                    onClicked: root.navigateTo(modelData.path)
                }
            }
        }
    }
}
