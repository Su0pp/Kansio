import QtQuick
import Kansio
import QtQuick.Controls

GridView {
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

    readonly property int columns: Math.max(1, Math.floor((width - leftMargin - rightMargin) / 116))

    clip: true
    focus: true
    leftMargin: 10
    rightMargin: 10
    topMargin: 6
    bottomMargin: 56 // room for the floating status pill
    cellWidth: Math.floor((width - leftMargin - rightMargin) / columns)
    cellHeight: 136
    model: fm
    currentIndex: -1
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: false
    highlightFollowsCurrentItem: false
    reuseItems: true
    cacheBuffer: 400
    ScrollBar.vertical: ScrollBarM3 {}
    WheelScroller { flick: view }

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
        z: -1
        width: view.width
        height: Math.max(view.height, view.contentHeight + view.topMargin + view.bottomMargin)
        y: -view.topMargin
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
        readonly property bool renaming: view.renamingPath === filePath && filePath.length > 0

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

        Rectangle {
            id: card
            anchors.fill: parent
            anchors.margins: 3
            radius: cell.selected ? Theme.radiusXl
                  : mouse.pressed ? Theme.radiusMd
                  : Theme.radiusLgx
            color: cell.selected ? Theme.primaryContainer
                 : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
                 : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
                 : "transparent"
            border.width: cell.isCurrent ? 2 : 0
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
            size: 60
            kind: cell.kind
            isLink: cell.isLink
            selected: cell.selected
            opacity: cell.isCut ? 0.4 : cell.isHidden ? 0.55 : 1
            scale: mouse.pressed ? 0.9 : mouse.containsMouse ? 1.06 : 1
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
            opacity: cell.renaming ? 0 : cell.isCut ? 0.45 : cell.isHidden ? 0.6 : 1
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
            anchors.fill: parent
            enabled: !cell.renaming
            anchors.margins: 3
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: view.forceActiveFocus()
            onClicked: (m) => {
                view.keyboardNav = false
                view.currentIndex = cell.index
                if (m.button === Qt.RightButton) {
                    if (!cell.selected) view.fm.select(cell.index, FileModel.Replace)
                    const p = mapToItem(null, m.x, m.y)
                    view.contextMenuRequested(cell.index, p.x, p.y)
                    return
                }
                const ctrl = m.modifiers & Qt.ControlModifier
                const shift = m.modifiers & Qt.ShiftModifier
                view.fm.select(cell.index, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                                         : ctrl ? FileModel.Toggle : FileModel.Replace)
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
