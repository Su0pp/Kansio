import QtQuick
import Kansio

// One tab: its own folder model (path, history, selection, filter) and view.
// View options (mode, icon size, hidden files, sort) are shared by all tabs.
Item {
    id: root

    property string initialPath
    property bool current: false
    property string viewMode: "grid"
    property int iconSize: 64
    property bool thumbnails: true
    property bool showHidden: false
    property int sortKey: 0
    property bool sortAscending: true
    property string filter: ""
    // True while focus belongs elsewhere (path bar editing, search) on load.
    property bool holdFocus: false

    readonly property alias model: folderModel
    readonly property Item view: viewLoader.item

    signal keyFallback(var event)
    signal contextMenu(int index, real x, real y)
    signal renameError(string message)
    signal dropRequested(var urls, string dest)
    signal zoomRequested(int steps)
    signal openInNewTab(string path)
    signal emptyTrashRequested
    // The list header changed the sort; Main makes it the shared setting.
    signal sortEdited(int key, bool ascending)

    visible: current

    FileModel {
        id: folderModel
        onFolderLoaded: {
            const v = viewLoader.item
            if (!v) return
            v.currentIndex = -1
            v.keyboardNav = false
            v.toTop()
            if (root.current && !root.holdFocus) v.forceActiveFocus()
        }
        onRevealIndex: (i) => {
            const v = viewLoader.item
            if (!v) return
            v.currentIndex = i
            Qt.callLater(() => v.positionViewAtIndex(i, GridView.Center))
        }
        onSortKeyChanged: if (sortKey !== root.sortKey) root.sortEdited(sortKey, sortAscending)
        onSortAscendingChanged: if (sortAscending !== root.sortAscending) root.sortEdited(sortKey, sortAscending)
        Component.onCompleted: {
            setCutPaths(FileOps.cutPaths)
            navigate(root.initialPath)
        }
    }
    Connections {
        target: FileOps
        function onClipboardChanged() { folderModel.setCutPaths(FileOps.cutPaths) }
    }
    // Binding elements (not plain bindings) so a local change, e.g. clicking a
    // list header, doesn't permanently detach this tab from the shared setting.
    Binding { target: folderModel; property: "showHidden"; value: root.showHidden }
    Binding { target: folderModel; property: "sortKey"; value: root.sortKey }
    Binding { target: folderModel; property: "sortAscending"; value: root.sortAscending }
    Binding { target: folderModel; property: "filter"; value: root.filter }

    // Trash header: what this place is + Empty Trash
    Item {
        id: trashBanner
        visible: folderModel.isTrash
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 12
        anchors.rightMargin: 14
        height: visible ? 52 : 0
        Rectangle {
            anchors.fill: parent
            anchors.bottomMargin: 8
            radius: Theme.radiusLg
            color: Theme.surfaceContainerLow
            Text {
                id: tIcon
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.trash
                font.family: Theme.iconFont
                font.pixelSize: 18
                color: Theme.red
            }
            Text {
                anchors.left: tIcon.right
                anchors.leftMargin: 10
                anchors.right: emptyBtn.left
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: "Restore items with right-click, or Ctrl+Z right after deleting"
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.textVariant
            }
            M3Button {
                id: emptyBtn
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                height: 36
                style: "text"
                textStyleColor: Theme.red
                icon: Icons.deleteForever
                text: "Empty Trash"
                enabled: folderModel.count > 0
                onClicked: root.emptyTrashRequested()
            }
        }
    }

    Loader {
        id: viewLoader
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.top: trashBanner.bottom
        sourceComponent: root.viewMode === "list" ? listComp : gridComp
        onLoaded: if (root.current) item.forceActiveFocus()
    }

    Component {
        id: gridComp
        FileGridView {
            fm: folderModel
            iconSize: root.iconSize
            thumbnails: root.thumbnails
            onZoomRequested: (st) => root.zoomRequested(st)
            onKeyFallback: (e) => root.keyFallback(e)
            onBackgroundClicked: folderModel.clearSelection()
            onContextMenuRequested: (i, x, y) => root.contextMenu(i, x, y)
            onRenameError: (msg) => root.renameError(msg)
            onDropRequested: (urls, dest) => root.dropRequested(urls, dest)
            onOpenInNewTab: (p) => root.openInNewTab(p)
        }
    }
    Component {
        id: listComp
        FileListView {
            fm: folderModel
            thumbnails: root.thumbnails
            onZoomRequested: (st) => root.zoomRequested(st)
            onKeyFallback: (e) => root.keyFallback(e)
            onBackgroundClicked: folderModel.clearSelection()
            onContextMenuRequested: (i, x, y) => root.contextMenu(i, x, y)
            onRenameError: (msg) => root.renameError(msg)
            onDropRequested: (urls, dest) => root.dropRequested(urls, dest)
            onOpenInNewTab: (p) => root.openInNewTab(p)
        }
    }

    EmptyState {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -30
        visible: !folderModel.loading && folderModel.count === 0
        glyph: folderModel.isSearch ? (folderModel.searching ? Icons.search : Icons.noResults)
             : folderModel.error.length ? Icons.locked
             : folderModel.isTrash && !folderModel.filter.length ? Icons.trash
             : folderModel.filter.length ? Icons.noResults
             : Icons.emptyFolder
        accent: folderModel.error.length ? Theme.red : Theme.blue
        title: folderModel.isSearch ? (folderModel.searching ? "Searching…" : "No results")
             : folderModel.error.length ? "Can't open this folder"
             : folderModel.filter.length ? "No matches"
             : folderModel.isTrash ? "The Trash is empty"
             : folderModel.totalCount > 0 ? "Only hidden files here"
             : "This folder is empty"
        subtitle: folderModel.isSearch ? (folderModel.searching ? folderModel.searchedFolders + " folders checked"
                                                                 : "Try other words, or turn on File contents")
                : folderModel.error.length ? folderModel.error
                : folderModel.filter.length ? "Nothing here matches “" + folderModel.filter + "”"
                : folderModel.totalCount > 0 ? "Press Ctrl+H to show them"
                : ""
    }
}
