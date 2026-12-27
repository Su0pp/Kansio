import QtQuick
import Kansio
import QtQuick.Controls

ListView {
    id: view

    required property FileModel fm
    property bool keyboardNav: false
    signal keyFallback(var event)
    signal backgroundClicked
    signal zoomRequested(int steps)
    signal dropRequested(var urls, string dest)
    // A column header was clicked
    signal sortPicked(int key, bool ascending)
    signal openInNewTab(string path)

    // ---- selection box (drag on empty space)
    property bool banding: false
    property bool bandAdditive: false
    property point bandStart: Qt.point(0, 0)  // content coordinates
    property point bandEnd: Qt.point(0, 0)
    property point bandViewPt: Qt.point(0, 0) // pointer, view coordinates
    function updateBand() {
        const p = view.mapToItem(view.contentItem, bandViewPt.x, bandViewPt.y)
        bandEnd = p
        fm.bandSelect(0, 0, rowsInBand(Math.min(bandStart.x, p.x), Math.min(bandStart.y, p.y),
                                       Math.max(bandStart.x, p.x), Math.max(bandStart.y, p.y)))
    }
    Rectangle {
        parent: view.contentItem
        z: 20
        visible: view.banding
        x: Math.min(view.bandStart.x, view.bandEnd.x)
        y: Math.min(view.bandStart.y, view.bandEnd.y)
        width: Math.abs(view.bandEnd.x - view.bandStart.x)
        height: Math.abs(view.bandEnd.y - view.bandStart.y)
        radius: Math.min(12, width / 2, height / 2)
        color: Theme.alpha(Theme.primary, 0.14)
        border.width: 1.5
        border.color: Theme.alpha(Theme.primary, 0.8)
    }
    // Keep extending the box while the pointer sits near the top or bottom edge.
    Timer {
        interval: 16
        repeat: true
        running: view.banding
        onTriggered: {
            const edge = 48, vy = view.bandViewPt.y
            let d = 0
            if (vy < edge) d = -(edge - vy) * 0.6
            else if (vy > view.height - edge) d = (vy - (view.height - edge)) * 0.6
            if (d === 0) return
            const minY = view.originY - view.topMargin
            const maxY = Math.max(minY, view.originY + view.contentHeight + view.bottomMargin - view.height)
            view.contentY = Math.max(minY, Math.min(maxY, view.contentY + d))
            view.updateBand()
        }
    }
    function rowsInBand(x0, y0, x1, y1) {
        const out = []
        const r0 = Math.max(0, Math.floor((y0 - originY) / rowHeight))
        const r1 = Math.min(count - 1, Math.floor((y1 - originY) / rowHeight))
        for (let r = r0; r <= r1; ++r) out.push(r)
        return out
    }

    // ---- drag and drop
    property bool dragging: false   // a drag that started in this view is in progress
    property string dragSourceDir: ""
    // One drag proxy for the whole view: delegates come and go during a drag
    // (spring-loaded folders), the view doesn't.
    Item {
        id: dragProxy
        parent: view
        width: 1; height: 1
        Drag.dragType: Drag.Automatic
        Drag.keys: ["text/uri-list"]
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction
        Drag.proposedAction: Qt.MoveAction
        Drag.hotSpot.x: 62
        Drag.hotSpot.y: 62
        Drag.onDragStarted: { view.dragging = true; view.dragSourceDir = view.fm.path }
        Drag.onDragFinished: {
            view.dragging = false
            dragProxy.x = 0
            dragProxy.y = 0
        }
    }
    readonly property Item dragProxyItem: dragProxy
    // Runs outside any delegate's signal handler, because the system drag
    // spins a nested event loop until the drop.
    function startDrag() {
        if (!dragProxy.Drag.active) dragProxy.Drag.active = true
    }

    function prepareDrag(proxy, kind) {
        const paths = fm.selectedPaths()
        proxy.Drag.mimeData = {
            "text/uri-list": FileOps.uriList(paths),
            "text/plain": paths.join("\n")
        }
        proxy.Drag.imageSource = Fs.dragIconUrl(paths, Icons.glyph(kind), "" + Icons.color(kind))
    }

    // Dropping on empty space (or on a file) drops into the current folder.
    DropArea {
        id: bgDrop
        parent: view
        x: 0; y: 0
        width: view.width
        height: view.height
        z: -1
        keys: ["text/uri-list"]
        onEntered: (drag) => drag.accept(Qt.CopyAction)
        onPositionChanged: (drag) => {
            autoScroll.dir = drag.y < 56 ? -1 : drag.y > height - 56 ? 1 : 0
        }
        onExited: autoScroll.dir = 0
        onDropped: (drop) => {
            autoScroll.dir = 0
            view.dropRequested(drop.urls, view.fm.path)
            drop.accept(Qt.CopyAction)
        }
    }
    // Scroll while dragging near the top or bottom edge.
    Timer {
        id: autoScroll
        property int dir: 0
        interval: 16
        repeat: true
        running: dir !== 0
        onTriggered: {
            const minY = view.originY - view.topMargin
            const maxY = Math.max(minY, view.originY + view.contentHeight + view.bottomMargin - view.height)
            view.contentY = Math.max(minY, Math.min(maxY, view.contentY + dir * 14))
        }
    }
    // Drop highlight around the whole view
    Rectangle {
        parent: view
        z: 50
        x: 4; y: 2
        width: view.width - 8
        height: view.height - 6
        radius: Theme.radiusXl
        color: Theme.alpha(Theme.primary, 0.05)
        border.width: 2
        border.color: Theme.primary
        visible: opacity > 0
        // Highlight unless the drag would land back where it started.
        opacity: bgDrop.containsDrag && (!view.dragging || view.fm.path !== view.dragSourceDir) ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }
    }
    property bool thumbnails: true
    property GitStatus git: null
    // While the sides of split view are compared, its marks take the place of git's.
    property FolderCompare compare: null
    // Window coordinates; index -1 = empty space.
    signal contextMenuRequested(int index, real x, real y)
    signal renameError(string message)

    // Inline rename: tracked by path so it survives list refreshes.
    property string renamingPath: ""
    function startRename(i) {
        const it = fm.get(i)
        if (!it.filePath) return
        currentIndex = i
        ensureVisible(i)
        renamingPath = it.filePath
    }
    function finishRename(path, commit, newName) {
        if (renamingPath !== path) return
        renamingPath = ""
        if (commit) {
            const err = FileOps.rename(path, newName)
            const np = Fs.parent(path) + (Fs.parent(path) === "/" ? "" : "/") + newName
            if (err) view.renameError(err)
            else if (fm.isSearch) fm.renamedInPlace(path, np)
            else if (fm.isRecent) { Fs.renameRecent(path, np); fm.selectWhenReady([np], false) }
            else fm.selectWhenReady([np], false)
        }
        forceActiveFocus()
    }
    Connections {
        target: view.fm
        function onRenameRequested(i) { view.startRename(i) }
        function onPathChanged() { view.renamingPath = "" }
    }

    // Delegates animate themselves in while this is true (after the view is
    // created or a new folder is loaded). Populate transitions are not used:
    // they can leave rows stacked when a view is recreated mid-transition.
    property bool entering: true
    function playEntry() { entering = true; entryTimer.restart() }
    Timer { id: entryTimer; interval: 450; running: true; onTriggered: view.entering = false }
    Connections {
        target: view.fm
        function onFolderLoaded() { view.playEntry() }
        function onViewReset(animate) {
            view.toTop()
            if (animate) view.playEntry()
        }
        // In-place resets (sorting, big live refreshes) keep the scroll position.
        function onModelAboutToBeReset() { view.savedY = view.contentY - view.originY + view.topMargin }
        function onModelReset() {
            view.forceLayout()
            view.contentY = view.originY - view.topMargin + Math.max(0, Math.min(view.savedY,
                                view.contentHeight + view.topMargin + view.bottomMargin - view.height))
        }
    }
    property real savedY: 0

    readonly property int colSize: 96
    readonly property int colDate: width > 620 ? 160 : 0
    readonly property int colType: width > 820 ? (fm.isTrash || fm.isGathered ? 220 : 130) : 0
    readonly property int rowHeight: 44

    clip: true
    focus: true
    leftMargin: 10
    rightMargin: 14
    bottomMargin: 56
    model: fm
    currentIndex: -1
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: false
    highlightFollowsCurrentItem: false
    reuseItems: true
    cacheBuffer: 600
    topMargin: 38 // room for the fixed column header
    ScrollBar.vertical: ScrollBarM3 {}
    WheelScroller { flick: view; onZoom: (s) => view.zoomRequested(s) }

    // Like positionViewAtIndex(Contain), but also keeps the item clear of the
    // floating status pill at the bottom.
    function ensureVisible(i) {
        positionViewAtIndex(i, ListView.Contain)
        const it = itemAtIndex(i)
        if (!it) return
        const overlap = it.y + it.height + 8 - (contentY + height - bottomMargin)
        if (overlap > 0) contentY += overlap
        if (it.y < contentY + topMargin) contentY = it.y - topMargin
    }

    // positionViewAtBeginning() ignores topMargin, which would tuck the first
    // row under the column header.
    function toTop() {
        forceLayout()
        contentY = originY - topMargin
    }

    function moveTo(i, event) {
        if (count === 0) return
        i = Math.max(0, Math.min(count - 1, i))
        if (event && (event.modifiers & Qt.ShiftModifier))
            fm.select(i, (event.modifiers & Qt.ControlModifier) ? FileModel.RangeAdd : FileModel.Range)
        else if (!(event && (event.modifiers & Qt.ControlModifier)))
            fm.select(i, FileModel.Replace)
        currentIndex = i
        ensureVisible(i)
        keyboardNav = true
    }

    Keys.onPressed: (event) => {
        const cur = currentIndex
        const page = Math.max(1, Math.floor(height / rowHeight) - 1)
        switch (event.key) {
        case Qt.Key_Up:       moveTo(cur < 0 ? 0 : cur - 1, event); break
        case Qt.Key_Down:     moveTo(cur + 1, event); break
        case Qt.Key_Home:     moveTo(0, event); break
        case Qt.Key_End:      moveTo(count - 1, event); break
        case Qt.Key_PageUp:   moveTo(cur - page, event); break
        case Qt.Key_PageDown: moveTo(cur + page, event); break
        case Qt.Key_Space:
            if (event.modifiers & Qt.ControlModifier && cur >= 0) fm.select(cur, FileModel.Toggle)
            else { view.keyFallback(event); return }
            break
        default:
            view.keyFallback(event)
            return
        }
        event.accepted = true
    }

    // Column header: parented to the view itself (not its content), so it
    // never scrolls or drifts. Rows start below it via topMargin.
    ListHeader { parent: view; host: view }

    MouseArea {
        // Inside the scrolling content, under the items: blank space + selection box.
        parent: view.contentItem
        z: -1
        width: view.width
        height: Math.max(view.height, view.contentHeight + view.topMargin + view.bottomMargin)
        y: view.originY - view.topMargin
        x: -view.leftMargin
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        property point pressPt: Qt.point(0, 0)
        property bool suppressClick: false
        onPressed: (m) => {
            view.forceActiveFocus()
            pressPt = Qt.point(m.x, m.y)
            if (m.button === Qt.LeftButton) {
                view.bandStart = mapToItem(view.contentItem, m.x, m.y)
                view.bandEnd = view.bandStart
                view.bandAdditive = (m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) !== 0
            }
        }
        onPositionChanged: (m) => {
            if (!(pressedButtons & Qt.LeftButton)) return
            if (!view.banding && Math.hypot(m.x - pressPt.x, m.y - pressPt.y) > 6) {
                view.banding = true
                view.keyboardNav = false
                view.fm.beginBandSelect(view.bandAdditive)
            }
            if (view.banding) {
                view.bandViewPt = mapToItem(view, m.x, m.y)
                view.updateBand()
            }
        }
        onReleased: {
            if (view.banding) {
                view.banding = false
                suppressClick = true
            }
        }
        function rowAt(m) {
            const p = mapToItem(view.contentItem, m.x, m.y)
            const r = Math.floor((p.y - view.originY) / view.rowHeight)
            return r >= 0 && r < view.count ? r : -1
        }
        onClicked: (m) => {
            if (suppressClick) { suppressClick = false; return }
            const r = rowAt(m)
            if (r >= 0) {
                // A click in the size/date/type columns still picks that row.
                view.currentIndex = r
                view.keyboardNav = false
                if (m.button === Qt.RightButton) {
                    if (!view.fm.isSelected(r)) view.fm.select(r, FileModel.Replace)
                    const p = mapToItem(null, m.x, m.y)
                    view.contextMenuRequested(r, p.x, p.y)
                    return
                }
                const ctrl = m.modifiers & Qt.ControlModifier, shift = m.modifiers & Qt.ShiftModifier
                view.fm.select(r, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                                        : ctrl ? FileModel.Toggle : FileModel.Replace)
                return
            }
            if (m.button === Qt.RightButton) {
                const p = mapToItem(null, m.x, m.y)
                view.contextMenuRequested(-1, p.x, p.y)
            } else if (!(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                view.backgroundClicked()
            }
        }
        onDoubleClicked: (m) => {
            const r = rowAt(m)
            if (r >= 0 && m.button === Qt.LeftButton) view.fm.activate(r)
        }
    }

    delegate: ListRow { host: view }

    add: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 200 }
    }
    remove: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: 150 }
    }
    displaced: Transition {
        NumberAnimation {
            // Effects curve on purpose: an overshooting spring makes rows overlap.
            property: "y"
            duration: 300
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.curveEffects
        }
        NumberAnimation { property: "opacity"; to: 1; duration: 150 }
    }
}
