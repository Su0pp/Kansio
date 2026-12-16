import QtQuick
import Kansio
import QtQuick.Controls

ListView {
    id: view

    required property FileModel fm
    property bool keyboardNav: false
    signal keyFallback(var event)
    signal backgroundClicked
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
            if (err) view.renameError(err)
            else fm.selectWhenReady([Fs.parent(path) + (Fs.parent(path) === "/" ? "" : "/") + newName], false)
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
    readonly property int colType: width > 820 ? 130 : 0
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
    WheelScroller { flick: view }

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

    component HeaderCell: Item {
        id: hc
        property string label
        property int key
        property int align: Text.AlignLeft
        readonly property bool active: view.fm.sortKey === key
        height: parent.height

        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: height / 2
            color: hm.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: hc.align === Text.AlignLeft ? parent.left : undefined
            anchors.right: hc.align === Text.AlignRight ? parent.right : undefined
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 4
            layoutDirection: hc.align === Text.AlignRight ? Qt.RightToLeft : Qt.LeftToRight
            Text {
                text: hc.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                font.weight: hc.active ? Font.DemiBold : Font.Normal
                color: hc.active ? Theme.primary : Theme.outline
            }
            Text {
                visible: hc.active
                anchors.verticalCenter: parent.verticalCenter
                text: view.fm.sortAscending ? Icons.sortAsc : Icons.sortDesc
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: Theme.primary
            }
        }
        MouseArea {
            id: hm
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (hc.active) view.fm.sortAscending = !view.fm.sortAscending
                else { view.fm.sortKey = hc.key; view.fm.sortAscending = true }
            }
        }
    }

    // Column header: parented to the view itself (not its content), so it
    // never scrolls or drifts. Rows start below it via topMargin.
    Rectangle {
        parent: view
        z: 3
        x: view.leftMargin
        width: view.width - view.leftMargin - view.rightMargin
        height: 38
        color: Theme.surface
        Row {
            anchors.fill: parent
            HeaderCell { label: "Name"; key: 0; width: parent.width - view.colSize - view.colDate - view.colType }
            HeaderCell { label: "Size"; key: 1; width: view.colSize; align: Text.AlignRight }
            HeaderCell { label: "Modified"; key: 2; width: view.colDate; visible: width > 0 }
            HeaderCell { label: "Type"; key: 3; width: view.colType; visible: width > 0 }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.outlineVariant
        }
    }

    MouseArea {
        z: -1
        width: view.width
        height: Math.max(view.height, view.contentHeight + view.topMargin + view.bottomMargin)
        y: view.originY - view.topMargin
        x: -view.leftMargin
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        onPressed: view.forceActiveFocus()
        onClicked: (m) => {
            if (m.button === Qt.RightButton) {
                const p = mapToItem(null, m.x, m.y)
                view.contextMenuRequested(-1, p.x, p.y)
            } else {
                view.backgroundClicked()
            }
        }
    }

    delegate: Item {
        id: row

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
        readonly property bool renaming: view.renamingPath === filePath && filePath.length > 0
        required property double size
        required property double modified
        required property int childCount

        readonly property string kind: Icons.kindOf(isDir, special, suffix, isExec, name)
        readonly property bool isCurrent: view.keyboardNav && view.activeFocus && view.currentIndex === index
        // Entry animation. Uses a transform, so the view keeps full control of x/y.
        property real slide: 0
        transform: Translate { x: row.slide }
        function enter() {
            if (!view.entering) { entry.stop(); opacity = 1; slide = 0; return }
            entry.restart()
        }
        Component.onCompleted: enter()
        ListView.onReused: enter()
        ListView.onPooled: { entry.stop(); opacity = 1; slide = 0 }
        SequentialAnimation {
            id: entry
            PropertyAction { target: row; property: "opacity"; value: 0 }
            PropertyAction { target: row; property: "slide"; value: 24 }
            PauseAnimation { duration: Math.max(0, Math.min(row.index, 20)) * 10 }
            ParallelAnimation {
                NumberAnimation { target: row; property: "opacity"; to: 1; duration: 200; easing.type: Easing.OutCubic }
                NumberAnimation {
                    target: row; property: "slide"; to: 0
                    duration: Theme.durSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveSpatial
                }
            }
        }

        width: view.width - view.leftMargin - view.rightMargin
        height: view.rowHeight

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 1
            anchors.bottomMargin: 1
            radius: row.selected ? Theme.radiusLg
                  : mouse.pressed ? Theme.radiusSm
                  : height / 2
            color: row.selected ? Theme.primaryContainer
                 : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
                 : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
                 : "transparent"
            border.width: row.isCurrent ? 2 : 0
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

        Row {
            anchors.fill: parent

            Item {
                width: parent.width - view.colSize - view.colDate - view.colType
                height: parent.height
                FileGlyph {
                    id: g
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 30
                    kind: row.kind
                    isLink: row.isLink
                    selected: row.selected
                    opacity: row.isCut ? 0.4 : row.isHidden ? 0.55 : 1
                }
                Text {
                    anchors.left: g.right
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.name
                    elide: Text.ElideMiddle
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    font.weight: row.selected ? Font.Medium : Font.Normal
                    color: row.selected ? Theme.primaryContainerText : Theme.textColor
                    opacity: row.renaming ? 0 : row.isCut ? 0.45 : row.isHidden ? 0.6 : 1
                }
                Loader {
                    z: 5
                    active: row.renaming
                    anchors.left: g.right
                    anchors.leftMargin: 6
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    height: 30
                    sourceComponent: RenameField {
                        original: row.name
                        dirPath: Fs.parent(row.filePath)
                        isDir: row.isDir
                        fontSize: Theme.textMd
                        onFinished: (commit, newName) => view.finishRename(row.filePath, commit, newName)
                    }
                }
            }
            Text {
                width: view.colSize
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 12
                horizontalAlignment: Text.AlignRight
                text: row.isDir ? (row.childCount < 0 ? "—" : row.childCount + (row.childCount === 1 ? " item" : " items"))
                                : Fs.formatSize(row.size)
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: row.selected ? Theme.primaryContainerText : Theme.textVariant
            }
            Text {
                width: view.colDate
                visible: width > 0
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 12
                text: Fs.formatDate(row.modified)
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: row.selected ? Theme.primaryContainerText : Theme.textVariant
            }
            Text {
                width: view.colType
                visible: width > 0
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 12
                text: Icons.kindLabel(row.kind, row.suffix)
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: row.selected ? Theme.primaryContainerText : Theme.outline
            }
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            enabled: !row.renaming
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: view.forceActiveFocus()
            onClicked: (m) => {
                view.keyboardNav = false
                view.currentIndex = row.index
                if (m.button === Qt.RightButton) {
                    if (!row.selected) view.fm.select(row.index, FileModel.Replace)
                    const p = mapToItem(null, m.x, m.y)
                    view.contextMenuRequested(row.index, p.x, p.y)
                    return
                }
                const ctrl = m.modifiers & Qt.ControlModifier
                const shift = m.modifiers & Qt.ShiftModifier
                view.fm.select(row.index, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                                        : ctrl ? FileModel.Toggle : FileModel.Replace)
            }
            onDoubleClicked: (m) => {
                if (m.button === Qt.LeftButton && !(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                    view.fm.activate(row.index)
            }
        }
    }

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
