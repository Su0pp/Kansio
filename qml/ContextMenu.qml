import QtQuick
import QtQuick.Controls
import Kansio

// M3 menu. `items` entries: { label, icon, shortcut, enabled, danger, action }
// or { separator: true }.
Popup {
    id: root

    property var items: []
    property int current: -1

    function openAt(px, py, list) {
        items = list
        current = -1
        // Measure first so the menu can flip to stay on screen.
        const w = width
        let h = topPadding + bottomPadding
        for (const it of list) h += it.separator ? 9 : 40
        const host = parent
        fullHeight = h
        h = Math.min(h, host.height - 16)
        flick.contentY = 0
        x = Math.max(8, Math.min(px, host.width - w - 8))
        // Below the pointer, above it, or where it fits when it's too tall for either.
        y = py + h <= host.height - 8 ? py : py - h >= 8 ? py - h : host.height - h - 8
        transformOrigin = y < py ? Popup.BottomLeft : Popup.TopLeft
        open()
    }

    function step(dir) {
        if (!items.length) return
        let i = current
        for (let n = 0; n < items.length; ++n) {
            i = (i + dir + items.length) % items.length
            const it = items[i]
            if (!it.separator && it.enabled !== false) { current = i; return }
        }
    }

    function trigger(i) {
        const it = items[i]
        if (!it || it.separator || it.enabled === false) return
        pending = it.action || null
        close()
    }

    onCurrentChanged: {
        if (current < 0) return
        let top = 0
        for (let i = 0; i < current; ++i) top += items[i].separator ? 9 : 40
        if (top < flick.contentY) flick.contentY = top
        else if (top + 40 > flick.contentY + flick.height) flick.contentY = top + 40 - flick.height
    }

    property real fullHeight: 0
    property var pending: null
    onClosed: {
        const a = pending
        pending = null
        if (a) Qt.callLater(a)
    }

    parent: Overlay.overlay
    width: 248
    height: Math.min(fullHeight, parent ? parent.height - 16 : fullHeight)
    padding: 6
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.surfaceContainerHighest
        radius: Theme.radiusLg
        border.width: 1
        border.color: Theme.alpha(Theme.fg, 0.05)
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140 }
            NumberAnimation {
                property: "scale"; from: 0.88; to: 1
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 }
    }

    // Scrolls when the window is too low for all of it.
    contentItem: Flickable {
        id: flick
        focus: true
        clip: contentHeight > height
        contentHeight: col.height
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        ScrollBar.vertical: ScrollBarM3 { visible: flick.interactive }

        Keys.onUpPressed: root.step(-1)
        Keys.onDownPressed: root.step(1)
        Keys.onReturnPressed: root.trigger(root.current)
        Keys.onEnterPressed: root.trigger(root.current)

        Column {
        id: col
        width: flick.width
        Repeater {
            model: root.items
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                readonly property bool sep: !!modelData.separator
                readonly property bool on: modelData.enabled !== false
                readonly property bool hot: root.current === index
                width: col.width
                height: sep ? 9 : 40

                Rectangle {
                    visible: entry.sep
                    anchors.centerIn: parent
                    width: parent.width - 16
                    height: 1
                    color: Theme.outlineVariant
                }

                Rectangle {
                    visible: !entry.sep
                    anchors.fill: parent
                    radius: m.pressed ? Theme.radiusSm : Theme.radiusMd
                    color: entry.modelData.danger ? Theme.red : Theme.fg
                    opacity: !entry.on ? 0 : m.pressed ? 0.14 : entry.hot ? 0.09 : 0
                    Behavior on opacity { NumberAnimation { duration: 90 } }
                }

                Text {
                    id: ic
                    visible: !entry.sep
                    x: 12
                    width: 22
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: entry.modelData.icon || ""
                    font.family: Theme.iconFont
                    font.pixelSize: 17
                    color: entry.modelData.danger ? Theme.red : Theme.textVariant
                    opacity: entry.on ? 1 : 0.38
                }
                Text {
                    visible: !entry.sep
                    anchors.left: ic.right
                    anchors.leftMargin: 12
                    anchors.right: sc.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData.label || ""
                    elide: Text.ElideRight
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: entry.modelData.danger ? Theme.red : Theme.textColor
                    opacity: entry.on ? 1 : 0.38
                }
                Text {
                    id: sc
                    visible: !entry.sep
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData.shortcut || ""
                    font.family: Theme.font
                    font.pixelSize: 11
                    color: Theme.outline
                    opacity: entry.on ? 1 : 0.38
                }

                MouseArea {
                    id: m
                    anchors.fill: parent
                    enabled: !entry.sep && entry.on
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onContainsMouseChanged: if (containsMouse) root.current = entry.index
                    onClicked: root.trigger(entry.index)
                }
            }
        }
        }
    }
}
