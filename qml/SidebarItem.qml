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

    implicitHeight: usage >= 0 ? 52 : 42
    implicitWidth: 200

    Rectangle {
        id: pill
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: mouse.pressed ? Theme.radiusMd : height / 2
        color: root.active ? Theme.primaryContainer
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
            : root.kind === "system" ? Icons.harddisk
            : root.kind === "drive" ? Icons.usb
            : Icons.glyph(root.kind)
        font.family: Theme.iconFont
        font.pixelSize: 19
        color: root.active ? Theme.primaryContainerText
             : root.kind === "bookmark" ? Theme.magenta
             : root.kind === "drive" || root.kind === "system" ? Theme.cyan
             : Theme.blue
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    Column {
        anchors.left: glyph.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5

        Text {
            width: parent.width
            text: root.name
            elide: Text.ElideRight
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            font.weight: root.active ? Font.DemiBold : Font.Normal
            color: root.active ? Theme.primaryContainerText : Theme.textVariant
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

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
