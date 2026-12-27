import QtQuick
import Kansio

// Pill tabs. Shown once there are two or more tabs.
Item {
    id: root

    property var tabs: []          // TabPage items
    property int currentIndex: 0
    signal activate(int index)
    signal closeTab(int index)
    signal newTab
    signal dropOn(var urls, string path)

    readonly property real tabWidth: Math.max(120, Math.min(240, (width - addBtn.width - 8) / Math.max(1, tabs.length)))

    // Bring the current tab into view (keyboard switching, new tabs).
    onCurrentIndexChanged: Qt.callLater(revealCurrent)
    onTabsChanged: Qt.callLater(revealCurrent)
    function revealCurrent() {
        const left = currentIndex * (tabWidth + 4)
        const right = left + tabWidth
        if (left < strip.contentX) strip.scrollTo(left - 8)
        else if (right > strip.contentX + strip.width) strip.scrollTo(right - strip.width + 8)
    }

    function iconFor(path) {
        if (path.startsWith("trash:")) return Icons.trash
        if (path === Fs.homePath) return Icons.home
        if (path === "/") return Icons.computer
        return Icons.folder
    }

    Flickable {
        id: strip
        anchors.left: parent.left
        anchors.right: addBtn.left
        anchors.rightMargin: 4
        height: parent.height
        contentWidth: row.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        interactive: contentWidth > width

        // Mouse wheel / touchpad scroll the tab strip sideways.
        MouseArea {
            parent: strip
            x: 0; y: 0
            width: strip.width
            height: strip.height
            z: 100
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                if (strip.contentWidth <= strip.width) { w.accepted = false; return }
                const notches = w.angleDelta.y !== 0 && w.angleDelta.y % 120 === 0
                const d = notches || w.pixelDelta.x === 0 && w.pixelDelta.y === 0
                    ? -(w.angleDelta.y || w.angleDelta.x) / 120 * root.tabWidth * 0.75
                    : -(w.pixelDelta.y || w.pixelDelta.x)
                strip.scrollTo(strip.contentX + d)
                w.accepted = true
            }
        }
        function scrollTo(x) {
            slide.to = Math.max(0, Math.min(contentWidth - width, x))
            slide.restart()
        }
        NumberAnimation {
            id: slide
            target: strip
            property: "contentX"
            duration: 180
            easing.type: Easing.OutCubic
        }

        Row {
            id: row
            spacing: 4
            height: strip.height

            Repeater {
                model: root.tabs
                delegate: Item {
                    id: tab
                    required property var modelData
                    required property int index
                    readonly property bool active: index === root.currentIndex
                    readonly property string path: modelData.model.path
                    width: root.tabWidth
                    height: row.height

                    Rectangle {
                        id: bg
                        anchors.fill: parent
                        anchors.topMargin: 2
                        anchors.bottomMargin: 2
                        radius: tab.active ? Theme.radiusLg : height / 2
                        color: tabDrop.containsDrag ? Theme.alpha(Theme.primary, 0.28)
                             : tab.active ? Theme.primaryContainer
                             : m.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity)
                             : Theme.surfaceContainerLow
                        border.width: tabDrop.containsDrag ? 2 : 0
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
                    Text {
                        id: ic
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.iconFor(tab.path)
                        font.family: Theme.iconFont
                        font.pixelSize: 15
                        color: tab.active ? Theme.primaryContainerText : Theme.blue
                    }
                    Text {
                        anchors.left: ic.right
                        anchors.leftMargin: 8
                        anchors.right: closeBtn.left
                        anchors.rightMargin: 2
                        anchors.verticalCenter: parent.verticalCenter
                        text: Fs.displayName(tab.path) || "…"
                        elide: Text.ElideRight
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        font.weight: tab.active ? Font.DemiBold : Font.Normal
                        color: tab.active ? Theme.primaryContainerText : Theme.textVariant
                    }

                    MouseArea {
                        id: m
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (e) => e.button === Qt.MiddleButton ? root.closeTab(tab.index)
                                                                       : root.activate(tab.index)
                    }
                    IconButton {
                        id: closeBtn
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        size: 26
                        iconSize: 14
                        icon: Icons.close
                        opacity: tab.active || m.containsMouse || hovered ? 1 : 0
                        iconColor: tab.active ? Theme.primaryContainerText : Theme.textVariant
                        onClicked: root.closeTab(tab.index)
                    }

                    // Drop files on a tab to move/copy them into its folder;
                    // hold over it to switch to that tab.
                    DropArea {
                        id: tabDrop
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onEntered: (d) => { d.accept(Qt.CopyAction); switchTimer.restart() }
                        onExited: switchTimer.stop()
                        onDropped: (d) => { switchTimer.stop(); root.dropOn(d.urls, tab.path); d.accept(Qt.CopyAction) }
                        Timer {
                            id: switchTimer
                            interval: 700
                            onTriggered: if (tabDrop.containsDrag) root.activate(tab.index)
                        }
                    }
                }
            }
        }
    }

    IconButton {
        id: addBtn
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        size: 34
        iconSize: 18
        icon: Icons.plus
        tip: "New tab"
        command: "newTab"
        onClicked: root.newTab()
    }
}
