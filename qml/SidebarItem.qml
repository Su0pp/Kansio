import QtQuick
import Kansio

Item {
    id: root

    property string name
    property string path
    property string kind
    property bool active: false
    property real usage: -1 // 0..1 for drives, -1 hides the bar
    property string detail

    signal clicked
    signal filesDropped(var urls)
    signal menuRequested(real x, real y)
    signal middleClicked
    signal ejectClicked
    property bool ejectable: false // shows an eject button
    property bool busy: false       // mounting / unmounting
    property bool dimmed: false     // e.g. a drive that isn't mounted
    // Set to an item to make this row draggable (bookmark reordering).
    property Item dragTarget: null
    readonly property bool dragging: mouse.drag.active
    property bool acceptsDrops: true
    readonly property bool dropTarget: drop.containsDrag

    implicitHeight: usage >= 0 ? 52 : 42
    implicitWidth: 200

    Rectangle {
        id: pill
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: mouse.pressed || root.dropTarget ? Theme.radiusMd : height / 2
        border.width: root.dropTarget ? 2 : 0
        border.color: Theme.primary
        scale: root.dropTarget ? 1.03 : 1
        Behavior on scale {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        color: root.dropTarget ? Theme.alpha(Theme.primary, 0.28)
             : root.active ? Theme.primaryContainer
             : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
             : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
             : "transparent"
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
        id: glyph
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        horizontalAlignment: Text.AlignHCenter
        text: root.kind === "bookmark" ? Icons.bookmark
            : root.kind === "system" || root.kind === "drive" ? Icons.harddisk
            : root.kind === "usb" ? Icons.usb
            : root.kind === "optical" ? Icons.fileDisc
            : root.kind === "encrypted" ? Icons.locked
            : root.kind === "phone" ? Icons.android
            : root.kind === "iphone" ? Icons.appleIos
            : root.kind === "camera" ? Icons.camera
            : root.kind === "network" ? Icons.folderNetwork
            : root.kind === "connect" ? Icons.lanConnect
            : Icons.glyph(root.kind)
        font.family: Theme.iconFont
        font.pixelSize: 19
        opacity: root.dimmed ? 0.6 : 1
        color: root.active ? Theme.primaryContainerText
             : root.kind === "bookmark" ? Theme.magenta
             : ["drive", "system", "usb", "optical", "encrypted"].indexOf(root.kind) >= 0 ? Theme.cyan
             : ["phone", "iphone", "camera"].indexOf(root.kind) >= 0 ? Theme.green
             : root.kind === "network" || root.kind === "connect" ? Theme.cyan
             : Theme.blue
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    Column {
        anchors.left: glyph.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: root.ejectable || root.busy ? 44 : 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5

        Text {
            width: parent.width
            text: root.name
            elide: Text.ElideRight
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            font.weight: root.active ? Font.DemiBold : Font.Normal
            color: root.dropTarget ? Theme.alpha(Theme.primary, 0.28)
             : root.active ? Theme.primaryContainerText : Theme.textVariant
        }

        Rectangle {
            visible: root.usage >= 0
            width: parent.width
            height: 4
            radius: 2
            color: root.active ? Theme.alpha(Theme.primaryContainerText, 0.2) : Theme.surfaceContainerHighest
            Rectangle {
                width: Math.max(height, parent.width * Math.min(1, root.usage))
                height: parent.height
                radius: 2
                color: root.usage > 0.9 ? Theme.red : root.active ? Theme.primaryContainerText : Theme.cyan
            }
        }
    }

    Text {
        visible: root.detail.length > 0 && !root.ejectable && !root.busy && root.usage < 0
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        text: root.detail
        font.family: Theme.font
        font.pixelSize: 11
        color: root.dropTarget ? Theme.alpha(Theme.primary, 0.28)
             : root.active ? Theme.primaryContainerText : Theme.outline
    }

    // Busy indicator (mounting, unmounting, ejecting)
    Rectangle {
        id: spinner
        visible: root.busy
        width: 12; height: 12
        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        color: root.active ? Theme.primaryContainerText : Theme.primary
        radius: 3
        RotationAnimation on rotation { running: spinner.visible; loops: Animation.Infinite; from: 0; to: 360; duration: 900 }
        SequentialAnimation on radius {
            running: spinner.visible; loops: Animation.Infinite
            NumberAnimation { to: 6; duration: 450 }
            NumberAnimation { to: 3; duration: 450 }
        }
    }

    DropArea {
        id: drop
        anchors.fill: parent
        enabled: root.acceptsDrops
        keys: ["text/uri-list"]
        onEntered: (drag) => drag.accept(Qt.CopyAction)
        onDropped: (d) => { root.filesDropped(d.urls); d.accept(Qt.CopyAction) }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        drag.target: root.dragTarget
        drag.axis: Drag.YAxis
        drag.threshold: 8
        onClicked: (m) => {
            if (m.button === Qt.MiddleButton) {
                root.middleClicked()
            } else if (m.button === Qt.RightButton) {
                const p = mapToItem(null, m.x, m.y)
                root.menuRequested(p.x, p.y)
            } else {
                root.clicked()
            }
        }
    }

    IconButton {
        id: ejectBtn
        visible: root.ejectable && !root.busy
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        size: 32
        iconSize: 17
        icon: Icons.eject
        tip: "Safely remove"
        iconColor: root.active ? Theme.primaryContainerText : Theme.textVariant
        onClicked: root.ejectClicked()
    }
}
