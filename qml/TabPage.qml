import QtQuick
import Kansio

// One tab: one folder pane, or two side by side (split view, F3).
// `model` and `view` are the active pane's, so everything in Main acts on that one.
Item {
    id: root

    property string initialPath
    // Session restore: the second pane's folder and which side was active.
    property string initialPath2: ""
    property int initialSide: 0
    property bool current: false
    // (path) => { mode, iconSize, sortKey, sortAscending }
    property var viewFor
    property bool thumbnails: true
    property bool showHidden: false
    property bool gitStatus: false
    property string filter: ""
    property bool holdFocus: false
    property bool pickMode: false
    property var pickPatterns: []
    property bool dirsOnly: false
    property int trashDays: 0

    property var paneItems: []
    property int activeSide: 0
    readonly property bool split: paneItems.length > 1
    readonly property FilePane activePane: paneItems[Math.min(activeSide, paneItems.length - 1)] || null
    readonly property FilePane otherPane: split ? paneItems[activeSide === 0 ? 1 : 0] : null
    readonly property FileModel model: activePane ? activePane.model : null
    readonly property FileModel otherModel: otherPane ? otherPane.model : null
    readonly property Item view: activePane ? activePane.view : null

    signal keyFallback(var event)
    signal contextMenu(int index, real x, real y)
    signal renameError(string message)
    signal dropRequested(var urls, string dest)
    signal zoomRequested(int steps, string path)
    signal openInNewTab(string path)
    signal emptyTrashRequested
    signal sortEdited(int key, bool ascending, string path)
    // A pane's folder, the split or the active side changed: time to save the session.
    signal layoutChanged
    signal filesPicked(var paths)
    signal compareReviewRequested
    signal message(string text)

    visible: current

    ListModel { id: panesModel }
    Component.onCompleted: {
        panesModel.append({ path: initialPath })
        if (initialPath2.length) panesModel.append({ path: initialPath2 })
        activeSide = Math.min(initialSide, panesModel.count - 1)
    }

    function syncPanes() {
        const a = []
        for (let i = 0; i < paneRep.count; ++i) if (paneRep.itemAt(i)) a.push(paneRep.itemAt(i))
        paneItems = a
    }
    function focusActive() {
        Qt.callLater(() => { if (root.view && root.current) root.view.forceActiveFocus() })
    }
    // F3: open a second pane on the same folder, or close the other one.
    function toggleSplit() {
        cmp.stop()
        if (split) {
            panesModel.remove(activeSide === 0 ? 1 : 0)
            activeSide = 0
        } else {
            panesModel.append({ path: model ? model.path : initialPath })
            activeSide = 1
        }
        focusActive()
        layoutChanged()
    }
    function switchSide() {
        if (!split) return
        activeSide = activeSide === 0 ? 1 : 0
        focusActive()
    }
    function swapSides() {
        if (!split) return
        const comparing = cmp.active, contents = cmp.contents, a = cmp.left, b = cmp.right
        panesModel.move(0, 1, 1)
        activeSide = activeSide === 0 ? 1 : 0
        syncPanes()
        if (comparing) cmp.start(b, a, contents, showHidden)
        layoutChanged()
    }
    // ---- comparing the sides
    readonly property alias compare: cmp
    // Compares what the sides show now, or stops comparing.
    function toggleCompare() {
        if (cmp.active) { cmp.stop(); return }
        startCompare(false)
    }
    function startCompare(contents) {
        if (!split) return
        const l = paneItems[0].model, r = paneItems[1].model
        const error = l.isGathered || r.isGathered || l.isTrash || r.isTrash ? "Both sides have to show a folder"
                                                                            : cmp.start(l.path, r.path, contents, showHidden)
        if (error.length) message(error)
    }
    // Something was copied, trashed or undone.
    function filesChanged() { if (cmp.active) recompare.restart() }
    Timer { id: recompare; interval: 300; onTriggered: cmp.refresh() }
    FolderCompare { id: cmp }
    onShowHiddenChanged: if (cmp.active) cmp.start(cmp.left, cmp.right, cmp.contents, showHidden)
    // Going into a folder on one side takes the other side along, if it has that folder.
    function follow(pane) {
        if (!cmp.active || !split) return
        const other = paneItems[0] === pane ? paneItems[1] : paneItems[0]
        const to = cmp.counterpart(pane.model.path)
        if (to.length && other.model.path !== to && Fs.isDir(to)) other.model.navigate(to)
    }
    // Shows a difference on both sides, by its path inside the compared folders.
    function reveal(rel) {
        if (!cmp.active || !split) return
        const roots = [cmp.left, cmp.right]
        for (let i = 0; i < 2; ++i) {
            const path = (roots[i] === "/" ? "" : roots[i]) + "/" + rel
            let dir = Fs.parent(path)
            while (!Fs.isDir(dir)) dir = Fs.parent(dir)
            paneItems[i].model.navigate(dir)
            if (Fs.exists(path)) paneItems[i].model.selectWhenReady([path], false)
        }
    }

    // What the session stores for this tab.
    function sessionEntry() {
        if (!split) return model ? model.path : initialPath
        return { paths: paneItems.map(p => p.model.path), side: activeSide }
    }
    onActiveSideChanged: layoutChanged()

    CompareBar {
        id: compareBar
        visible: cmp.active
        compare: cmp
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        onReviewRequested: root.compareReviewRequested()
        onContentsRequested: (on) => cmp.start(cmp.left, cmp.right, on, root.showHidden)
        onRefreshRequested: cmp.refresh()
        onStopRequested: { cmp.stop(); root.focusActive() }
    }
    Row {
        id: row
        anchors.fill: parent
        anchors.topMargin: cmp.active ? compareBar.height + 8 : 0
        spacing: 6
        Repeater {
            id: paneRep
            model: panesModel
            onItemAdded: root.syncPanes()
            onItemRemoved: Qt.callLater(root.syncPanes)
            delegate: FilePane {
                id: pane
                required property string path
                required property int index
                initialPath: path
                width: (row.width - row.spacing * (paneRep.count - 1)) / paneRep.count
                height: row.height
                shown: root.current
                active: !root.split || index === root.activeSide
                split: root.split
                viewFor: root.viewFor
                thumbnails: root.thumbnails
                showHidden: root.showHidden
                gitStatus: root.gitStatus
                compare: cmp
                filter: active ? root.filter : ""
                holdFocus: root.holdFocus
                pickMode: root.pickMode
                pickPatterns: root.pickPatterns
                dirsOnly: root.dirsOnly
                trashDays: root.trashDays
                onFilesPicked: (paths) => root.filesPicked(paths)
                onActivated: if (root.split && root.activeSide !== index) root.activeSide = index
                onKeyFallback: (e) => root.keyFallback(e)
                onContextMenu: (i, x, y) => root.contextMenu(i, x, y)
                onRenameError: (msg) => root.renameError(msg)
                onDropRequested: (urls, dest) => root.dropRequested(urls, dest)
                onZoomRequested: (st) => root.zoomRequested(st, pane.model.path)
                onOpenInNewTab: (p) => root.openInNewTab(p)
                onEmptyTrashRequested: root.emptyTrashRequested()
                onSortEdited: (k, a) => root.sortEdited(k, a, pane.model.path)
                Connections {
                    target: pane.model
                    function onPathChanged() { root.layoutChanged(); root.follow(pane) }
                }
            }
        }
    }
}
