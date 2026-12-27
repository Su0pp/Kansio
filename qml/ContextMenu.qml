import QtQuick
import QtQuick.Controls
import Kansio

// M3 menu. `items` entries: { label, icon, shortcut, enabled, danger, action },
// { label, icon, submenu: [entries] } or { separator: true }.
Popup {
    id: root

    property var items: []
    property int current: -1

    function openAt(px, py, list) {
        const w = width, host = parent
        const h = fill(list)
        x = Math.max(8, Math.min(px, host.width - w - 8))
        // Below the pointer, above it, or where it fits when it's too tall for either.
        y = py + h <= host.height - 8 ? py : py - h >= 8 ? py - h : host.height - h - 8
        transformOrigin = y < py ? Popup.BottomLeft : Popup.TopLeft
        open()
    }

    // Takes these entries; returns how tall that makes the menu.
    function fill(list) {
        items = list
        current = -1
        let h = topPadding + bottomPadding
        for (const it of list) h += it.separator ? 9 : 40
        fullHeight = h
        flick.contentY = 0
        return Math.min(h, parent.height - 16)
    }

    // ---- submenus: another menu beside this one, opened by hovering, clicking or Right

    property ContextMenu parentMenu: null
    property var sub: null
    property int subIndex: -1 // the entry whose submenu is open
    readonly property bool hovered: hover.hovered

    function top(i) {
        let y = 0
        for (let n = 0; n < i; ++n) y += items[n].separator ? 9 : 40
        return y
    }
    function openSub(i, byKey) {
        const it = items[i]
        if (!it || !it.submenu || it.enabled === false) return
        if (subIndex === i) { if (byKey) sub.step(1); return }
        if (!sub) {
            const c = Qt.createComponent(Qt.resolvedUrl("ContextMenu.qml"))
            sub = c.createObject(root, { parent: root.parent, parentMenu: root, width: 290 })
            if (!sub) { console.warn(c.errorString()); return }
        }
        const h = sub.fill(it.submenu)
        const right = x + width - 4
        sub.x = right + sub.width <= parent.width - 8 ? right : Math.max(8, x - sub.width + 4)
        sub.y = Math.max(8, Math.min(y + top(i) - flick.contentY, parent.height - h - 8))
        sub.transformOrigin = sub.x < x ? Popup.TopRight : Popup.TopLeft
        subIndex = i
        sub.open()
        if (byKey) sub.step(1)
    }
    function closeSub() {
        if (subIndex < 0) return
        subIndex = -1
        sub.close()
        flick.forceActiveFocus()
    }
    // Hovering: a moment before opening or closing, so the pointer can cross other entries
    // on its way into the submenu.
    Timer {
        id: settle
        interval: root.subIndex >= 0 ? 220 : 110
        onTriggered: {
            if (root.subIndex >= 0 && root.sub.hovered) { root.current = root.subIndex; return }
            if (!root.hovered || root.current === root.subIndex) return
            root.closeSub()
            root.openSub(root.current, false)
        }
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
        if (it.submenu) { openSub(i, false); return }
        finish(it.action || null)
    }
    function finish(action) {
        if (parentMenu) { close(); parentMenu.finish(action); return }
        pending = action
        close()
    }

    onCurrentChanged: {
        if (current < 0) return
        const y = top(current)
        if (y < flick.contentY) flick.contentY = y
        else if (y + 40 > flick.contentY + flick.height) flick.contentY = y + 40 - flick.height
    }

    function enterPressed() {
        if (items[current] && items[current].submenu) openSub(current, true)
        else trigger(current)
    }

    property real fullHeight: 0
    property var pending: null
    onAboutToHide: {
        settle.stop()
        if (subIndex >= 0) { subIndex = -1; sub.close() }
        // Closed by a press somewhere else: all of it goes.
        if (parentMenu && parentMenu.subIndex >= 0) parentMenu.close()
    }
    onClosed: {
        const a = pending
        pending = null
        if (a) Qt.callLater(a)
    }

    parent: Overlay.overlay
    width: 268
    height: Math.min(fullHeight, parent ? parent.height - 16 : fullHeight)
    padding: 6
    modal: false
    focus: true
    // With a submenu open, that one notices presses outside; ones on this menu are for its entries.
    closePolicy: subIndex >= 0 || (parentMenu && parentMenu.hovered) ? Popup.NoAutoClose
               : parentMenu ? Popup.CloseOnPressOutside
               : Popup.CloseOnEscape | Popup.CloseOnPressOutside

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

        HoverHandler { id: hover; margin: root.padding }
        Keys.onLeftPressed: if (root.parentMenu) root.parentMenu.closeSub()
        Keys.onRightPressed: root.openSub(root.current, true)
        Keys.onEscapePressed: (e) => { if (root.parentMenu) root.parentMenu.closeSub(); else e.accepted = false }
        Keys.onUpPressed: root.step(-1)
        Keys.onDownPressed: root.step(1)
        Keys.onReturnPressed: root.enterPressed()
        Keys.onEnterPressed: root.enterPressed()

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
                    opacity: !entry.on ? 0 : m.pressed ? 0.14 : entry.hot || root.subIndex === entry.index ? 0.09 : 0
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
                    text: entry.modelData.submenu ? Icons.chevron : entry.modelData.shortcut || ""
                    font.family: entry.modelData.submenu ? Theme.iconFont : Theme.font
                    font.pixelSize: entry.modelData.submenu ? 16 : 11
                    color: Theme.outline
                    opacity: entry.on ? 1 : 0.38
                }

                MouseArea {
                    id: m
                    anchors.fill: parent
                    enabled: !entry.sep && entry.on
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onContainsMouseChanged: if (containsMouse) { root.current = entry.index; settle.restart() }
                    onClicked: root.trigger(entry.index)
                }
            }
        }
        }
    }
}
