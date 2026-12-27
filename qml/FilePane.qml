import QtQuick
import Kansio

// One folder view: its own model (path, history, selection, filter) and view.
// A tab holds one, or two side by side in split view.
// Layout, icon size and sort can differ per folder (viewFor); the rest is shared by everything.
Item {
    id: root

    property string initialPath
    // The tab is showing, and this is the pane keyboard and toolbar act on.
    property bool shown: false
    property bool active: true
    readonly property bool current: shown && active
    // Split view: show a header with this pane's folder and mark the active one.
    property bool split: false
    // (path) => { mode, iconSize, sortKey, sortAscending, groupBy }
    property var viewFor
    // Follows the folder on screen, not the one still loading, so the old one doesn't
    // flip to the new one's layout for a moment.
    property string shownPath: initialPath
    readonly property var folderView: viewFor ? viewFor(shownPath) : ({ mode: "grid", iconSize: 64, sortKey: 0, sortAscending: true, groupBy: 0 })
    readonly property string viewMode: folderView.mode
    readonly property int iconSize: folderView.iconSize
    readonly property int sortKey: folderView.sortKey
    readonly property bool sortAscending: folderView.sortAscending
    readonly property int groupBy: folderView.groupBy
    property bool thumbnails: true
    property bool showHidden: false
    property bool gitStatus: false
    property FolderCompare compare: null
    property string filter: ""
    // Trash clean-up (0: off), for the note on the Trash page
    property int trashDays: 0
    // File picker (see FileModel)
    property bool pickMode: false
    property var pickPatterns: []
    property bool dirsOnly: false
    // True while focus belongs elsewhere (path bar editing, search) on load.
    property bool holdFocus: false

    readonly property alias model: folderModel
    readonly property alias git: gitInfo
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
    // Focus or a click landed in this pane.
    signal activated
    signal filesPicked(var paths)

    Connections {
        target: viewLoader.item
        function onActiveFocusChanged() { if (viewLoader.item.activeFocus) root.activated() }
    }

    FileModel {
        id: folderModel
        onFolderLoaded: {
            root.shownPath = path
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
        Component.onCompleted: {
            setCutPaths(FileOps.cutPaths)
            navigate(root.initialPath)
        }
    }
    GitStatus {
        id: gitInfo
        model: folderModel
        path: folderModel.path
        active: root.gitStatus && root.shown && !folderModel.isGathered && !folderModel.isTrash && !root.pickMode
    }
    // Files may have been edited in another window meanwhile.
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) gitInfo.refresh() }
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
    Binding { target: folderModel; property: "groupBy"; value: root.groupBy }
    Binding { target: folderModel; property: "filter"; value: root.filter }
    Binding { target: folderModel; property: "pickMode"; value: root.pickMode }
    Binding { target: folderModel; property: "pickPatterns"; value: root.pickPatterns }
    Binding { target: folderModel; property: "dirsOnly"; value: root.dirsOnly }
    Connections {
        target: folderModel
        function onFileActivated(paths) { root.filesPicked(paths) }
    }

    // Trash header: what this place is + Empty Trash
    // Split view header: which folder this side shows. Click to make it the active side.
    Rectangle {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        height: root.split ? 32 : 0
        visible: root.split
        radius: height / 2
        color: root.active ? Theme.secondaryContainer : Theme.surfaceContainerLow
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        Text {
            id: hIcon
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            text: folderModel.isTrash ? Icons.trash : folderModel.isSearch ? Icons.search : folderModel.isRecent ? Icons.history : Icons.folder
            font.family: Theme.iconFont
            font.pixelSize: 16
            color: root.active ? Theme.primary : Theme.textVariant
        }
        Text {
            anchors.left: hIcon.right
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideMiddle
            text: folderModel.isSearch ? "Search results" : Fs.displayName(folderModel.path)
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            font.weight: root.active ? Font.DemiBold : Font.Normal
            color: root.active ? Theme.secondaryContainerText : Theme.textVariant
        }
        MouseArea {
            anchors.fill: parent
            onClicked: if (viewLoader.item) viewLoader.item.forceActiveFocus()
        }
    }

    Item {
        id: trashBanner
        visible: folderModel.isTrash
        anchors.top: header.bottom
        anchors.topMargin: root.split ? 6 : 0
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
                text: "Restore items with right-click, or undo right after deleting"
                      + (root.trashDays > 0 ? ". After " + root.trashDays + " days they're deleted for good" : "")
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
        anchors.top: trashBanner.visible ? trashBanner.bottom : header.bottom
        anchors.topMargin: root.split && !trashBanner.visible ? 6 : 0
        sourceComponent: root.groupBy ? groupedComp : root.viewMode === "list" ? listComp : gridComp
        onLoaded: if (root.current) item.forceActiveFocus()
    }

    Component {
        id: gridComp
        FileGridView {
            fm: folderModel
            iconSize: root.iconSize
            thumbnails: root.thumbnails
            git: gitInfo
            compare: root.compare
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
            onSortPicked: (k, a) => root.sortEdited(k, a)
            thumbnails: root.thumbnails
            git: gitInfo
            compare: root.compare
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
        id: groupedComp
        GroupedView {
            fm: folderModel
            list: root.viewMode === "list"
            iconSize: root.iconSize
            onSortPicked: (k, a) => root.sortEdited(k, a)
            thumbnails: root.thumbnails
            git: gitInfo
            compare: root.compare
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
             : folderModel.isRecent ? Icons.history
             : Icons.emptyFolder
        accent: folderModel.error.length ? Theme.red : Theme.blue
        title: folderModel.isSearch ? (folderModel.searching ? "Searching…" : "No results")
             : folderModel.error.length ? "Can't open this folder"
             : folderModel.filter.length ? "No matches"
             : folderModel.isTrash ? "The Trash is empty"
             : folderModel.isRecent && folderModel.totalCount === 0 ? "No recent files"
             : !folderModel.showHidden && folderModel.hiddenMatching > 0
               ? (folderModel.dirsOnly ? "Only hidden folders here" : "Only hidden files here")
             : folderModel.dirsOnly && folderModel.totalCount > 0 ? "No folders here"
             : folderModel.totalCount > 0 && folderModel.pickMode ? "No matching files here"
             : "This folder is empty"
        subtitle: folderModel.isSearch ? (folderModel.searching ? folderModel.searchedFolders + " folders checked"
                                                                 : "Try other words, or turn on File contents")
                : folderModel.error.length ? folderModel.error
                : folderModel.isRecent && folderModel.totalCount === 0 ? "Files you open here or in other apps show up on this page"
                : folderModel.filter.length ? "Nothing here matches “" + folderModel.filter + "”"
                : !folderModel.showHidden && folderModel.hiddenMatching > 0 ? (Shortcuts.labels.hidden ? "Press " + Shortcuts.labels.hidden + " to show them" : "The eye button shows them")
                : folderModel.dirsOnly && folderModel.totalCount > 0 ? "Only folders can be picked here. Choose this one with Select, or open another"
                : folderModel.totalCount > 0 && folderModel.pickMode ? "The files here aren't the type asked for. Try another type in the filter at the bottom"
                : ""
    }
}
