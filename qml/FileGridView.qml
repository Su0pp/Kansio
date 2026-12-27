import QtQuick
import Kansio
import QtQuick.Controls

GridView {
    id: view

    required property FileModel fm
    property bool keyboardNav: false
    signal keyFallback(var event)
    signal backgroundClicked
    signal zoomRequested(int steps)
    signal dropRequested(var urls, string dest)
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
        const cw = cellWidth, ch = cellHeight, cols = columns
        const r0 = Math.max(0, Math.floor((y0 - originY) / ch))
        const r1 = Math.floor((y1 - originY) / ch)
        const c0 = Math.max(0, Math.floor(x0 / cw))
        const c1 = Math.min(cols - 1, Math.floor(x1 / cw))
        for (let r = r0; r <= r1; ++r)
            for (let c = c0; c <= c1; ++c) {
                const i = r * cols + c
                if (i >= count) break
                // only the visible card, not the blank space around it
                const w = Math.min(cw - 6, iconSize + 52)
                const ix = c * cw + (cw - w) / 2, iy = originY + r * ch + 3
                if (ix < x1 && ix + w > x0 && iy < y1 && iy + ch - 6 > y0) out.push(i)
            }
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
    property int iconSize: 64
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

    readonly property int columns: Math.max(1, Math.floor((width - leftMargin - rightMargin) / (iconSize + 52)))

    clip: true
    focus: true
    leftMargin: 10
    rightMargin: 10
    topMargin: 6
    bottomMargin: 56 // room for the floating status pill
    cellWidth: Math.floor((width - leftMargin - rightMargin) / columns)
    cellHeight: iconSize + 76
    model: fm
    currentIndex: -1
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: false
    highlightFollowsCurrentItem: false
    reuseItems: true
    cacheBuffer: 400
    ScrollBar.vertical: ScrollBarM3 {}
    WheelScroller { flick: view; onZoom: (s) => view.zoomRequested(s) }

    // Like positionViewAtIndex(Contain), but also keeps the item clear of the
    // floating status pill at the bottom.
    function ensureVisible(i) {
        positionViewAtIndex(i, GridView.Contain)
        const it = itemAtIndex(i)
        if (!it) return
        const overlap = it.y + it.height + 8 - (contentY + height - bottomMargin)
        if (overlap > 0) contentY += overlap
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
        const cur = currentIndex < 0 ? -1 : currentIndex
        const page = columns * Math.max(1, Math.floor(height / cellHeight))
        switch (event.key) {
        case Qt.Key_Left:     moveTo(cur < 0 ? 0 : cur - 1, event); break
        case Qt.Key_Right:    moveTo(cur + 1, event); break
        case Qt.Key_Up:       moveTo(cur < 0 ? 0 : cur - columns, event); break
        case Qt.Key_Down:     moveTo(cur < 0 ? 0 : cur + columns, event); break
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

    // Empty-space clicks clear the selection.
    MouseArea {
        // Inside the scrolling content, under the items: blank space + selection box.
        parent: view.contentItem
        z: -1
        width: view.width
        height: Math.max(view.height, view.contentHeight + view.topMargin + view.bottomMargin)
        y: -view.topMargin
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
        onClicked: (m) => {
            if (suppressClick) { suppressClick = false; return }
            if (m.button === Qt.RightButton) {
                const p = mapToItem(null, m.x, m.y)
                view.contextMenuRequested(-1, p.x, p.y)
            } else if (!(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                view.backgroundClicked()
            }
        }
    }

    delegate: Item {
        id: cell

        required property int index
        required property string name
        required property string filePath
        required property string suffix
        required property string special
        required property bool isDir
        required property bool isLink
        required property bool isHidden
        required property bool isExec
        required property bool selected
        required property bool isCut
        required property double modified
        readonly property bool renaming: view.renamingPath === filePath && filePath.length > 0

        // ---- drag source + drop target
        property bool pressHandled: false
        function applySelection(m) {
            const ctrl = m.modifiers & Qt.ControlModifier
            const shift = m.modifiers & Qt.ShiftModifier
            view.fm.select(index, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                                  : ctrl ? FileModel.Toggle : FileModel.Replace)
        }
        readonly property bool beingDragged: view.dragging && selected
        readonly property bool dropTarget: folderDrop.containsDrag

        DropArea {
            id: folderDrop
            anchors.fill: parent
            z: 4
            // Folders accept drops, except the ones being dragged.
            enabled: cell.isDir && !cell.beingDragged
            keys: ["text/uri-list"]
            onEntered: (drag) => { drag.accept(Qt.CopyAction); springLoad.restart() }
            onExited: springLoad.stop()
            onDropped: (drop) => {
                springLoad.stop()
                view.dropRequested(drop.urls, cell.filePath)
                drop.accept(Qt.CopyAction)
            }
            // Hold a drag over a folder to open it ("spring-loaded" folders).
            Timer {
                id: springLoad
                interval: 900
                onTriggered: {
                    if (!folderDrop.containsDrag) return
                    const target = cell.filePath
                    Qt.callLater(() => view.fm.navigate(target)) // this delegate goes away
                }
            }
        }

        readonly property string gitState: view.compare && view.compare.active ? (view.compare.revision ? view.compare.mark(filePath) : "")
                                          : view.git && view.git.inRepo && view.git.revision ? view.git.stateOf(filePath) : ""
        readonly property string kind: Icons.kindOf(isDir, special, suffix, isExec, name)
        readonly property bool isCurrent: view.keyboardNav && view.activeFocus && view.currentIndex === index

        function enter() {
            if (!view.entering) { entry.stop(); opacity = 1; scale = 1; return }
            entry.restart()
        }
        Component.onCompleted: enter()
        GridView.onReused: enter()
        GridView.onPooled: { entry.stop(); opacity = 1; scale = 1 }
        SequentialAnimation {
            id: entry
            PropertyAction { target: cell; property: "opacity"; value: 0 }
            PropertyAction { target: cell; property: "scale"; value: 0.88 }
            PauseAnimation { duration: Math.max(0, Math.min(cell.index, 24)) * 9 }
            ParallelAnimation {
                NumberAnimation { target: cell; property: "opacity"; to: 1; duration: 220; easing.type: Easing.OutCubic }
                NumberAnimation {
                    target: cell; property: "scale"; to: 1
                    duration: Theme.durSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveSpatial
                }
            }
        }

        width: view.cellWidth
        height: view.cellHeight
        // Items being dragged fade back; their shape stays where they were.
        property real dragFade: beingDragged ? 0.4 : 1
        Behavior on dragFade { NumberAnimation { duration: Theme.durEffects } }

        Rectangle {
            id: card
            // The item is the icon + name; blank space beside it belongs to the
            // background, so a selection box can start there.
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.margins: 3
            width: Math.min(cell.width - 6, view.iconSize + 52)
            radius: cell.dropTarget ? Theme.radiusXlx
                  : cell.selected ? Theme.radiusXl
                  : mouse.pressed ? Theme.radiusMd
                  : Theme.radiusLgx
            color: cell.dropTarget ? Theme.alpha(Theme.primary, 0.28)
                 : cell.selected ? Theme.primaryContainer
                 : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
                 : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
                 : "transparent"
            border.width: cell.dropTarget || cell.isCurrent ? 2 : 0
            border.color: Theme.primary
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Behavior on radius {
                NumberAnimation {
                    duration: Theme.durFastSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveFastSpatial
                }
            }
        }

        FileGlyph {
            id: glyph
            anchors.horizontalCenter: parent.horizontalCenter
            y: 14
            size: view.iconSize
            kind: cell.kind
            filePath: cell.filePath
            modified: cell.modified
            thumbnail: view.thumbnails
            isLink: cell.isLink
            gitState: cell.gitState
            selected: cell.selected
            opacity: (cell.isCut ? 0.4 : cell.isHidden ? 0.55 : 1) * cell.dragFade
            scale: cell.dropTarget ? 1.14 : mouse.pressed ? 0.9 : mouse.containsMouse ? 1.06 : 1
            Behavior on scale {
                NumberAnimation {
                    duration: Theme.durFastSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveFastSpatial
                }
            }
        }

        Text {
            anchors.top: glyph.bottom
            anchors.topMargin: 10
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            text: cell.name
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            maximumLineCount: 2
            elide: Text.ElideMiddle
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            font.weight: cell.selected ? Font.Medium : Font.Normal
            lineHeight: 1.05
            color: cell.selected ? Theme.primaryContainerText : Theme.textColor
            opacity: (cell.renaming ? 0 : cell.isCut ? 0.45 : cell.isHidden ? 0.6 : 1) * cell.dragFade
        }

        Loader {
            z: 5
            active: cell.renaming
            anchors.top: glyph.bottom
            anchors.topMargin: 6
            anchors.horizontalCenter: parent.horizontalCenter
            width: cell.width - 14
            height: 26
            sourceComponent: RenameField {
                original: cell.name
                dirPath: Fs.parent(cell.filePath)
                isDir: cell.isDir
                centered: true
                onFinished: (commit, newName) => view.finishRename(cell.filePath, commit, newName)
            }
        }

        MouseArea {
            id: mouse
            anchors.fill: card
            enabled: !cell.renaming
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            drag.target: cell.renaming ? null : view.dragProxyItem
            // Start the system drag once the pointer moves past the drag threshold.
            drag.onActiveChanged: if (drag.active) Qt.callLater(view.startDrag)
            onPressed: (m) => {
                view.forceActiveFocus()
                if (m.button !== Qt.LeftButton) return
                view.keyboardNav = false
                view.currentIndex = cell.index
                // Select on press so a drag carries this item; already-selected items wait
                // for the click, so dragging a multi-selection (or Ctrl+drag) keeps it intact.
                cell.pressHandled = !cell.selected
                if (!cell.selected) cell.applySelection(m)
                view.prepareDrag(view.dragProxyItem, cell.kind)
            }
            onClicked: (m) => {
                if (m.button === Qt.MiddleButton) {
                    if (cell.isDir) view.openInNewTab(cell.filePath)
                    return
                }
                view.keyboardNav = false
                view.currentIndex = cell.index
                if (m.button === Qt.RightButton) {
                    if (!cell.selected) view.fm.select(cell.index, FileModel.Replace)
                    const p = mapToItem(null, m.x, m.y)
                    view.contextMenuRequested(cell.index, p.x, p.y)
                    return
                }
                if (!cell.pressHandled) cell.applySelection(m)
            }
            onDoubleClicked: (m) => {
                if (m.button === Qt.LeftButton && !(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                    view.fm.activate(cell.index)
            }
        }
    }

    add: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 200 }
            NumberAnimation {
                property: "scale"; from: 0.6; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    remove: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: 150 }
            NumberAnimation { property: "scale"; to: 0.7; duration: 150 }
        }
    }
    displaced: Transition {
        NumberAnimation {
            // Effects curve on purpose: an overshooting spring makes rows overlap.
            properties: "x,y"
            duration: 300
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.curveEffects
        }
        // Make sure items interrupted mid-add end up fully visible.
        NumberAnimation { properties: "opacity,scale"; to: 1; duration: 150 }
    }
}
