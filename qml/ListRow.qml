import QtQuick
import Kansio

// One row of the list. `host` is the view it's in (FileListView or GroupedView).
Item {
    id: row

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
    readonly property bool renaming: row.host.renamingPath === filePath && filePath.length > 0

    // ---- drag source + drop target
    property bool pressHandled: false
    function applySelection(m) {
        const ctrl = m.modifiers & Qt.ControlModifier
        const shift = m.modifiers & Qt.ShiftModifier
        row.host.fm.select(index, shift ? (ctrl ? FileModel.RangeAdd : FileModel.Range)
                              : ctrl ? FileModel.Toggle : FileModel.Replace)
    }
    readonly property bool beingDragged: row.host.dragging && selected
    readonly property bool dropTarget: folderDrop.containsDrag

    DropArea {
        id: folderDrop
        anchors.fill: parent
        z: 4
        // Folders accept drops, except the ones being dragged.
        enabled: row.isDir && !row.beingDragged
        keys: ["text/uri-list"]
        onEntered: (drag) => { drag.accept(Qt.CopyAction); springLoad.restart() }
        onExited: springLoad.stop()
        onDropped: (drop) => {
            springLoad.stop()
            row.host.dropRequested(drop.urls, row.filePath)
            drop.accept(Qt.CopyAction)
        }
        // Hold a drag over a folder to open it ("spring-loaded" folders).
        Timer {
            id: springLoad
            interval: 900
            onTriggered: {
                if (!folderDrop.containsDrag) return
                const target = row.filePath
                Qt.callLater(() => row.host.fm.navigate(target)) // this delegate goes away
            }
        }
    }
    required property double size
    required property double modified
    required property int childCount
    required property string originalPath
    required property string location

    readonly property string gitState: row.host.compare && row.host.compare.active ? (row.host.compare.revision ? row.host.compare.mark(filePath) : "")
                                      : row.host.git && row.host.git.inRepo && row.host.git.revision ? row.host.git.stateOf(filePath) : ""
    readonly property string kind: Icons.kindOf(isDir, special, suffix, isExec, name)
    readonly property bool isCurrent: row.host.keyboardNav && row.host.activeFocus && row.host.currentIndex === index
    // Entry animation. Uses a transform, so the view keeps full control of x/y.
    property real slide: 0
    transform: Translate { x: row.slide }
    function enter() {
        if (!row.host.entering) { entry.stop(); opacity = 1; slide = 0; return }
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

    width: row.host.width - row.host.leftMargin - row.host.rightMargin
    height: row.host.rowHeight
    property real dragFade: beingDragged ? 0.4 : 1
    Behavior on dragFade { NumberAnimation { duration: Theme.durEffects } }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: row.dropTarget ? Theme.radiusMd
              : row.selected ? Theme.radiusLg
              : mouse.pressed ? Theme.radiusSm
              : height / 2
        color: row.dropTarget ? Theme.alpha(Theme.primary, 0.28)
             : row.selected ? Theme.primaryContainer
             : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
             : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
             : "transparent"
        border.width: row.dropTarget || row.isCurrent ? 2 : 0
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
            width: parent.width - row.host.colSize - row.host.colDate - row.host.colType
            height: parent.height
            FileGlyph {
                id: g
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                size: 30
                kind: row.kind
                filePath: row.filePath
                modified: row.modified
                thumbnail: row.host.thumbnails
                isLink: row.isLink
                selected: row.selected
                opacity: (row.isCut ? 0.4 : row.isHidden ? 0.55 : 1) * row.dragFade
            }
            Text {
                anchors.left: g.right
                anchors.leftMargin: 12
                anchors.right: gitMark.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: row.name
                elide: Text.ElideMiddle
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                font.weight: row.selected ? Font.Medium : Font.Normal
                color: row.selected ? Theme.primaryContainerText : Theme.textColor
                opacity: (row.renaming ? 0 : row.isCut ? 0.45 : row.isHidden ? 0.6 : 1) * row.dragFade
            }
            Text {
                id: gitMark
                anchors.right: parent.right
                anchors.rightMargin: visible ? 8 : 0
                anchors.verticalCenter: parent.verticalCenter
                visible: row.gitState.length > 0 && !row.renaming
                width: visible ? 14 : 0
                horizontalAlignment: Text.AlignHCenter
                // Folders: something inside changed
                text: Icons.gitDot(row.gitState, row.isDir) ? "●" : Icons.gitLetter(row.gitState)
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                font.weight: Font.Bold
                color: Icons.gitColor(row.gitState)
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
                    onFinished: (commit, newName) => row.host.finishRename(row.filePath, commit, newName)
                }
            }
        }
        Text {
            width: row.host.colSize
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
            width: row.host.colDate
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
            width: row.host.colType
            visible: width > 0
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 12
            text: row.host.fm.isTrash ? Fs.prettyPath(Fs.parent(row.originalPath))
                : row.host.fm.isGathered ? (row.location === row.host.fm.path ? "Here"
                                      : row.location.startsWith(row.host.fm.path + "/") ? row.location.substring(row.host.fm.path.length + 1)
                                      : Fs.prettyPath(row.location))
                : Icons.kindLabel(row.kind, row.suffix)
            elide: Text.ElideRight
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: row.selected ? Theme.primaryContainerText : Theme.outline
        }
    }

    MouseArea {
        id: mouse
        // The name column is the item; the other columns act as background
        // (click still selects the row, drag draws a selection box).
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: parent.width - row.host.colSize - row.host.colDate - row.host.colType
        enabled: !row.renaming
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        drag.target: row.renaming ? null : row.host.dragProxyItem
        // Start the system drag once the pointer moves past the drag threshold.
        drag.onActiveChanged: if (drag.active) Qt.callLater(row.host.startDrag)
        onPressed: (m) => {
            row.host.forceActiveFocus()
            if (m.button !== Qt.LeftButton) return
            row.host.keyboardNav = false
            row.host.currentIndex = row.index
            // Select on press so a drag carries this item; already-selected items wait
            // for the click, so dragging a multi-selection (or Ctrl+drag) keeps it intact.
            row.pressHandled = !row.selected
            if (!row.selected) row.applySelection(m)
            row.host.prepareDrag(row.host.dragProxyItem, row.kind)
        }
        onClicked: (m) => {
            if (m.button === Qt.MiddleButton) {
                if (row.isDir) row.host.openInNewTab(row.filePath)
                return
            }
            row.host.keyboardNav = false
            row.host.currentIndex = row.index
            if (m.button === Qt.RightButton) {
                if (!row.selected) row.host.fm.select(row.index, FileModel.Replace)
                const p = mapToItem(null, m.x, m.y)
                row.host.contextMenuRequested(row.index, p.x, p.y)
                return
            }
            if (!row.pressHandled) row.applySelection(m)
        }
        onDoubleClicked: (m) => {
            if (m.button === Qt.LeftButton && !(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                row.host.fm.activate(row.index)
        }
    }
}
