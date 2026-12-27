import QtQuick
import Kansio

// One item in the grid: icon and name. `host` is the view it's in (FileGridView or GroupedView).
Item {
    id: cell

    required property var host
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
    readonly property bool renaming: cell.host.renamingPath === filePath && filePath.length > 0

    // ---- drag source + drop target
    property bool pressHandled: false
    function applySelection(m) {
        const ctrl = m.modifiers & Qt.ControlModifier
        const shift = m.modifiers & Qt.ShiftModifier
        cell.host.fm.select(index, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                              : ctrl ? FileModel.Toggle : FileModel.Replace)
    }
    readonly property bool beingDragged: cell.host.dragging && selected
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
            cell.host.dropRequested(drop.urls, cell.filePath)
            drop.accept(Qt.CopyAction)
        }
        // Hold a drag over a folder to open it ("spring-loaded" folders).
        Timer {
            id: springLoad
            interval: 900
            onTriggered: {
                if (!folderDrop.containsDrag) return
                const target = cell.filePath
                Qt.callLater(() => cell.host.fm.navigate(target)) // this delegate goes away
            }
        }
    }

    readonly property string gitState: cell.host.compare && cell.host.compare.active ? (cell.host.compare.revision ? cell.host.compare.mark(filePath) : "")
                                      : cell.host.git && cell.host.git.inRepo && cell.host.git.revision ? cell.host.git.stateOf(filePath) : ""
    readonly property string kind: Icons.kindOf(isDir, special, suffix, isExec, name)
    readonly property bool isCurrent: cell.host.keyboardNav && cell.host.activeFocus && cell.host.currentIndex === index

    function enter() {
        if (!cell.host.entering) { entry.stop(); opacity = 1; scale = 1; return }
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

    width: cell.host.cellWidth
    height: cell.host.cellHeight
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
        width: Math.min(cell.width - 6, cell.host.iconSize + 52)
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
        size: cell.host.iconSize
        kind: cell.kind
        filePath: cell.filePath
        modified: cell.modified
        thumbnail: cell.host.thumbnails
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
            onFinished: (commit, newName) => cell.host.finishRename(cell.filePath, commit, newName)
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: card
        enabled: !cell.renaming
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        drag.target: cell.renaming ? null : cell.host.dragProxyItem
        // Start the system drag once the pointer moves past the drag threshold.
        drag.onActiveChanged: if (drag.active) Qt.callLater(cell.host.startDrag)
        onPressed: (m) => {
            cell.host.forceActiveFocus()
            if (m.button !== Qt.LeftButton) return
            cell.host.keyboardNav = false
            cell.host.currentIndex = cell.index
            // Select on press so a drag carries this item; already-selected items wait
            // for the click, so dragging a multi-selection (or Ctrl+drag) keeps it intact.
            cell.pressHandled = !cell.selected
            if (!cell.selected) cell.applySelection(m)
            cell.host.prepareDrag(cell.host.dragProxyItem, cell.kind)
        }
        onClicked: (m) => {
            if (m.button === Qt.MiddleButton) {
                if (cell.isDir) cell.host.openInNewTab(cell.filePath)
                return
            }
            cell.host.keyboardNav = false
            cell.host.currentIndex = cell.index
            if (m.button === Qt.RightButton) {
                if (!cell.selected) cell.host.fm.select(cell.index, FileModel.Replace)
                const p = mapToItem(null, m.x, m.y)
                cell.host.contextMenuRequested(cell.index, p.x, p.y)
                return
            }
            if (!cell.pressHandled) cell.applySelection(m)
        }
        onDoubleClicked: (m) => {
            if (m.button === Qt.LeftButton && !(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                cell.host.fm.activate(cell.index)
        }
    }
}
