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
    property string viewMode: "grid"
    property int iconSize: 64
    property bool thumbnails: true
    property bool showHidden: false
    property int sortKey: 0
    property bool sortAscending: true
    property string filter: ""
    property bool holdFocus: false
    property bool pickMode: false
    property var pickPatterns: []
    property bool dirsOnly: false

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
    signal zoomRequested(int steps)
    signal openInNewTab(string path)
    signal emptyTrashRequested
    signal sortEdited(int key, bool ascending)
    // A pane's folder, the split or the active side changed: time to save the session.
    signal layoutChanged
    signal filesPicked(var paths)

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
        panesModel.move(0, 1, 1)
        activeSide = activeSide === 0 ? 1 : 0
        layoutChanged()
    }
    // What the session stores for this tab.
    function sessionEntry() {
        if (!split) return model ? model.path : initialPath
        return { paths: paneItems.map(p => p.model.path), side: activeSide }
    }
    onActiveSideChanged: layoutChanged()

    Row {
        id: row
        anchors.fill: parent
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
                viewMode: root.viewMode
                iconSize: root.iconSize
                thumbnails: root.thumbnails
                showHidden: root.showHidden
                sortKey: root.sortKey
                sortAscending: root.sortAscending
                filter: active ? root.filter : ""
                holdFocus: root.holdFocus
                pickMode: root.pickMode
                pickPatterns: root.pickPatterns
                dirsOnly: root.dirsOnly
                onFilesPicked: (paths) => root.filesPicked(paths)
                onActivated: if (root.split && root.activeSide !== index) root.activeSide = index
                onKeyFallback: (e) => root.keyFallback(e)
                onContextMenu: (i, x, y) => root.contextMenu(i, x, y)
                onRenameError: (msg) => root.renameError(msg)
                onDropRequested: (urls, dest) => root.dropRequested(urls, dest)
                onZoomRequested: (st) => root.zoomRequested(st)
                onOpenInNewTab: (p) => root.openInNewTab(p)
                onEmptyTrashRequested: root.emptyTrashRequested()
                onSortEdited: (k, a) => root.sortEdited(k, a)
                Connections {
                    target: pane.model
                    function onPathChanged() { root.layoutChanged() }
                }
            }
        }
    }
}
