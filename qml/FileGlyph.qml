import QtQuick
import Kansio

// File-type icon: a tinted M3 shape with a Material glyph. Folders get the
// rounder "cookie" shape, files a softer square, so the two read apart at a glance.
Item {
    id: root

    property string kind: "file"
    property bool isLink: false
    property bool selected: false
    property int size: 56

    readonly property bool folderLike: ["folder", "home", "desktop", "documents", "downloads",
                                        "music", "pictures", "videos"].indexOf(kind) >= 0
    readonly property color accent: Icons.color(kind)

    implicitWidth: size
    implicitHeight: size

    Rectangle {
        id: tile
        anchors.fill: parent
        radius: root.folderLike ? root.size * 0.38 : root.size * 0.26
        color: root.selected ? Theme.alpha(root.accent, 0.26) : Theme.alpha(root.accent, 0.13)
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
        anchors.centerIn: parent
        text: Icons.glyph(root.kind)
        font.family: Theme.iconFont
        font.pixelSize: Math.round(root.size * 0.54)
        color: root.accent
    }

    // Symlink badge
    Rectangle {
        visible: root.isLink
        width: Math.max(14, root.size * 0.34)
        height: width
        radius: width / 2
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: -2
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: Theme.surface
        Text {
            anchors.centerIn: parent
            text: Icons.link
            font.family: Theme.iconFont
            font.pixelSize: parent.width * 0.62
            color: Theme.textVariant
        }
    }
}
