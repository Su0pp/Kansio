import QtQuick
import QtQuick.Controls
import Kansio

// A folder in groups with headings ("Today", "Images"), as a grid or as a list. ListView and
// GridView can't do headings with an exact scroll length, so this one places items itself:
// a fixed set of cells covers what's on screen and moves along while scrolling.
Flickable {
    id: view

    required property FileModel fm
    property bool list: false
    property int iconSize: 64
    property bool thumbnails: true
    property GitStatus git: null
    // While the sides of split view are compared, its marks take the place of git's.
    property FolderCompare compare: null
    property bool keyboardNav: false
    property int currentIndex: -1
    readonly property int count: fm.count

    signal keyFallback(var event)
    signal backgroundClicked
    signal zoomRequested(int steps)
    signal dropRequested(var urls, string dest)
    signal openInNewTab(string path)
    // A column header was clicked
    signal sortPicked(int key, bool ascending)
    // Window coordinates; index -1 = empty space.
    signal contextMenuRequested(int index, real x, real y)
    signal renameError(string message)

    clip: true
    focus: true
    leftMargin: 10
    rightMargin: list ? 14 : 10
    topMargin: list ? 38 : 6 // room for the fixed column header
    bottomMargin: 56         // and for the floating status pill
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.VerticalFlick
    contentWidth: width - leftMargin - rightMargin
    contentHeight: layout.height
    ScrollBar.vertical: ScrollBarM3 {}
    WheelScroller { flick: view; onZoom: (s) => view.zoomRequested(s) }

    // ---- where everything goes

    readonly property int colSize: 96
    readonly property int colDate: width > 620 ? 160 : 0
    readonly property int colType: width > 820 ? (fm.isTrash || fm.isGathered ? 220 : 130) : 0
    readonly property int columns: list ? 1 : Math.max(1, Math.floor(contentWidth / (iconSize + 52)))
    readonly property int cellWidth: Math.floor(contentWidth / columns)
    readonly property int rowHeight: 44
    readonly property int cellHeight: list ? rowHeight : iconSize + 76
    readonly property int headingHeight: 44

    // Every group with the place of its heading (y) and of its first item (top)
    readonly property var layout: {
        const groups = []
        let y = 0
        for (const g of fm.groups) {
            const rows = Math.ceil(g.count / columns)
            groups.push({ label: g.label, first: g.first, count: g.count, rows: rows, y: y, top: y + headingHeight })
            y += headingHeight + rows * cellHeight + (list ? 8 : 12)
        }
        return { groups: groups, height: y }
    }
    function groupOf(i) {
        const all = layout.groups
        for (let g = all.length - 1; g >= 0; --g)
            if (i >= all[g].first) return g
        return -1
    }
    function cellX(i) {
        const g = layout.groups[groupOf(i)]
        return g ? ((i - g.first) % columns) * cellWidth : 0
    }
    function cellY(i) {
        const g = layout.groups[groupOf(i)]
        return g ? g.top + Math.floor((i - g.first) / columns) * cellHeight : 0
    }
    // The first item of the line at this height, or of the next line below it
    function lineAt(y) {
        for (const g of layout.groups) {
            if (y < g.top) return g.first
            const r = Math.floor((y - g.top) / cellHeight)
            if (r < g.rows) return g.first + r * columns
        }
        return count
    }

    // What's near the screen gets a cell. Cells keep their item until it scrolls out, then
    // take the next one that comes in.
    readonly property int firstShown: lineAt(contentY - 300)
    readonly property int endShown: Math.min(count, lineAt(contentY + height + 300) + columns)
    property int cells: 0
    // As many as fit, and in small folders not many more than there are files (in steps, as
    // a new number makes all of them again). Worked out once sizes have settled.
    function makeCells() {
        if (width <= 0 || height <= 0 || cellHeight <= 0) return
        const fit = (Math.ceil((height + 600) / cellHeight) + 2) * columns
        const want = Math.min(fit, Math.ceil(count / 24) * 24)
        if (want > cells) cells = want
    }
    readonly property var sizes: [width, height, columns, cellHeight, count]
    onSizesChanged: Qt.callLater(makeCells)

    component Slot: Item {
        id: slot
        required property int index
        readonly property int item: view.cells === 0 ? -1
            : view.firstShown + (((index - view.firstShown) % view.cells) + view.cells) % view.cells
        readonly property bool used: item >= 0 && item < view.endShown
        readonly property FileRef ref: FileRef { model: view.fm; row: slot.used ? slot.item : -1 }
        visible: used
        x: used ? view.cellX(item) : 0
        y: used ? view.cellY(item) : 0
    }
    Repeater {
        id: slots
        model: view.cells
        delegate: view.list ? rowSlot : cellSlot
    }
    Component {
        id: cellSlot
        Slot {
            id: gs
            property alias shown: gridCell
            GridCell {
                id: gridCell
                host: view
                index: gs.item
                name: gs.ref.name
                filePath: gs.ref.filePath
                suffix: gs.ref.suffix
                special: gs.ref.special
                isDir: gs.ref.isDir
                isLink: gs.ref.isLink
                isHidden: gs.ref.isHidden
                isExec: gs.ref.isExec
                selected: gs.ref.selected
                isCut: gs.ref.isCut
                modified: gs.ref.modified
            }
        }
    }
    Component {
        id: rowSlot
        Slot {
            id: rs
            property alias shown: listRow
            ListRow {
                id: listRow
                host: view
                index: rs.item
                name: rs.ref.name
                filePath: rs.ref.filePath
                suffix: rs.ref.suffix
                special: rs.ref.special
                isDir: rs.ref.isDir
                isLink: rs.ref.isLink
                isHidden: rs.ref.isHidden
                isExec: rs.ref.isExec
                selected: rs.ref.selected
                isCut: rs.ref.isCut
                modified: rs.ref.modified
                size: rs.ref.size
                childCount: rs.ref.childCount
                originalPath: rs.ref.originalPath
                location: rs.ref.location
            }
        }
    }

    // A click on a heading selects its group.
    Repeater {
        id: headings
        model: view.layout.groups
        delegate: Item {
            id: heading
            required property var modelData
            y: modelData.y
            width: headingText.implicitWidth + headingCount.implicitWidth + 34
            height: view.headingHeight
            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                radius: height / 2
                color: headingHover.hovered ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            }
            Text {
                id: headingText
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: heading.modelData.label
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                font.weight: Font.DemiBold
                color: Theme.primary
            }
            Text {
                id: headingCount
                anchors.left: headingText.right
                anchors.leftMargin: 10
                anchors.baseline: headingText.baseline
                text: heading.modelData.count
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.outline
            }
            HoverHandler { id: headingHover; cursorShape: Qt.PointingHandCursor }
        }
    }
    ListHeader {
        parent: view
        host: view
        visible: view.list
    }

    // ---- scrolling

    readonly property real minY: -topMargin
    readonly property real maxY: Math.max(minY, contentHeight + bottomMargin - height)
    function toTop() { contentY = minY }
    // Same name as in ListView and GridView; always centres.
    function positionViewAtIndex(i, mode) {
        contentY = Math.max(minY, Math.min(maxY, cellY(i) + cellHeight / 2 - height / 2))
    }
    function ensureVisible(i) {
        const g = layout.groups[groupOf(i)]
        if (!g) return
        const y = cellY(i)
        // The first line of a group brings its heading along.
        const top = y === g.top ? g.y : y
        if (top - topMargin < contentY) contentY = Math.max(minY, top - topMargin)
        else if (y + cellHeight + 8 > contentY + height - bottomMargin)
            contentY = Math.min(maxY, y + cellHeight + 8 + bottomMargin - height)
    }
    Component.onCompleted: { contentX = -leftMargin; toTop() }
    onLeftMarginChanged: contentX = -leftMargin
    onTopMarginChanged: toTop() // grid or list now
    // Items went away, or the window changed size
    onMaxYChanged: if (contentY > maxY) contentY = maxY

    // Cells animate themselves in while this is true.
    property bool entering: true
    function playEntry() {
        entering = true
        entryTimer.restart()
        for (let k = 0; k < slots.count; ++k) {
            const s = slots.itemAt(k)
            if (s && s.used) s.shown.enter()
        }
    }
    Timer { id: entryTimer; interval: 450; running: true; onTriggered: view.entering = false }
    Connections {
        target: view.fm
        function onFolderLoaded() { view.playEntry() }
        function onViewReset(animate) {
            view.toTop()
            if (animate) view.playEntry()
        }
    }

    // ---- keyboard

    // The item `dx` along and `dy` lines down from i. Lines go on into the next group.
    function neighbour(i, dx, dy) {
        i = Math.max(0, Math.min(count - 1, i + dx))
        for (; dy !== 0; dy -= Math.sign(dy)) {
            const n = groupOf(i), g = layout.groups[n]
            if (!g) return i
            const col = (i - g.first) % columns, row = Math.floor((i - g.first) / columns) + Math.sign(dy)
            const last = (x) => x.first + x.count - 1
            if (row >= 0 && row < g.rows) {
                i = Math.min(last(g), g.first + row * columns + col)
            } else {
                const o = layout.groups[n + Math.sign(dy)]
                if (!o) return i
                i = Math.min(last(o), o.first + (dy > 0 ? 0 : (o.rows - 1) * columns) + col)
            }
        }
        return i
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
        const page = Math.max(1, Math.floor(height / cellHeight) - 1)
        const by = (dx, dy) => moveTo(cur < 0 ? 0 : neighbour(cur, dx, dy), event)
        switch (event.key) {
        case Qt.Key_Left:     if (list) { view.keyFallback(event); return } by(-1, 0); break
        case Qt.Key_Right:    if (list) { view.keyFallback(event); return } by(1, 0); break
        case Qt.Key_Up:       by(0, -1); break
        case Qt.Key_Down:     by(0, 1); break
        case Qt.Key_Home:     moveTo(0, event); break
        case Qt.Key_End:      moveTo(count - 1, event); break
        case Qt.Key_PageUp:   by(0, -page); break
        case Qt.Key_PageDown: by(0, page); break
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
        const w = list ? contentWidth : Math.min(cellWidth - 6, iconSize + 52)
        const side = list ? 0 : (cellWidth - w) / 2, gap = list ? 0 : 3
        for (const g of layout.groups) {
            const r0 = Math.max(0, Math.floor((y0 - g.top) / cellHeight))
            const r1 = Math.min(g.rows - 1, Math.floor((y1 - g.top) / cellHeight))
            for (let r = r0; r <= r1; ++r)
                for (let c = 0; c < columns; ++c) {
                    const i = r * columns + c
                    if (i >= g.count) break
                    // only the visible card, not the blank space around it
                    const ix = c * cellWidth + side, iy = g.top + r * cellHeight + gap
                    if (list || (ix < x1 && ix + w > x0 && iy < y1 && iy + cellHeight - 2 * gap > y0)) out.push(g.first + i)
                }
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

    MouseArea {
        // Inside the scrolling content, under the items: blank space, headings + selection box.
        z: -1
        x: -view.leftMargin
        y: -view.topMargin
        width: view.width
        height: Math.max(view.height, view.contentHeight + view.topMargin + view.bottomMargin)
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
        // In a list, the size, date and type columns are background but still pick their row.
        function rowAt(m) {
            const p = mapToItem(view.contentItem, m.x, m.y)
            if (view.list)
                for (const g of view.layout.groups)
                    if (p.y >= g.top && p.y < g.top + g.rows * view.cellHeight)
                        return g.first + Math.floor((p.y - g.top) / view.cellHeight)
            return -1
        }
        function headingAt(m) {
            const p = mapToItem(view.contentItem, m.x, m.y)
            return view.layout.groups.find((g, n) => p.y >= g.y && p.y < g.top && p.x >= 0
                                                     && p.x < headings.itemAt(n).width)
        }
        onClicked: (m) => {
            if (suppressClick) { suppressClick = false; return }
            const r = rowAt(m)
            const ctrl = m.modifiers & Qt.ControlModifier, shift = m.modifiers & Qt.ShiftModifier
            const right = m.button === Qt.RightButton
            const p = mapToItem(null, m.x, m.y)
            if (r >= 0) {
                view.currentIndex = r
                view.keyboardNav = false
                if (right) {
                    if (!view.fm.isSelected(r)) view.fm.select(r, FileModel.Replace)
                    view.contextMenuRequested(r, p.x, p.y)
                } else {
                    view.fm.select(r, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                                            : ctrl ? FileModel.Toggle : FileModel.Replace)
                }
                return
            }
            if (right) { view.contextMenuRequested(-1, p.x, p.y); return }
            const g = headingAt(m)
            if (g) {
                view.fm.beginBandSelect(!!(ctrl || shift))
                view.fm.bandSelect(0, 0, Array.from({ length: g.count }, (_, i) => g.first + i))
            } else if (!ctrl && !shift) {
                view.backgroundClicked()
            }
        }
        onDoubleClicked: (m) => {
            const r = rowAt(m)
            if (r >= 0 && m.button === Qt.LeftButton) view.fm.activate(r)
        }
    }
}
