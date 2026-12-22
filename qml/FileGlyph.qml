import QtQuick
import QtQuick.Window
import Kansio

// File-type icon: a tinted M3 shape with a Material glyph. Folders get the
// rounder "cookie" shape, files a softer square, so the two read apart at a glance.
Item {
    id: root

    property string kind: "file"
    property bool isLink: false
    property bool selected: false
    property int size: 56
    // Thumbnails: set filePath + modified and turn `thumbnail` on.
    property string filePath: ""
    property double modified: 0
    property bool thumbnail: false

    readonly property bool wantsThumb: thumbnail && filePath.length > 0
        && !folderLike && Icons.mayHaveThumb(kind)
    readonly property bool hasThumb: thumb.status === Image.Ready && thumb.implicitWidth > 1

    readonly property bool folderLike: ["folder", "home", "desktop", "documents", "downloads",
                                        "music", "pictures", "videos"].indexOf(kind) >= 0
    readonly property color accent: Icons.color(kind)

    implicitWidth: size
    implicitHeight: size

    Image {
        id: thumb
        anchors.centerIn: parent
        width: root.size
        height: root.size
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        // Rounded corners are baked into the image by the provider.
        sourceSize: Qt.size(Math.round(root.size * Screen.devicePixelRatio),
                            Math.round(root.size * Screen.devicePixelRatio))
        source: root.wantsThumb ? Fs.thumbUrl(root.filePath, root.modified, root.size >= 90 ? 9 : 14) : ""
        opacity: root.hasThumb ? 1 : 0
        scale: root.hasThumb ? 1 : 0.92
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Behavior on scale {
            NumberAnimation {
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }

    Rectangle {
        id: tile
        visible: !root.hasThumb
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
        visible: !root.hasThumb
        anchors.centerIn: parent
        text: Icons.glyph(root.kind)
        font.family: Theme.iconFont
        font.pixelSize: Math.round(root.size * 0.54)
        color: root.accent
    }

    // Git badge: a letter for files, a dot for folders with changes inside
    property string gitState: ""
    Rectangle {
        visible: root.gitState.length > 0
        readonly property bool dot: root.folderLike && root.gitState !== "untracked" && root.gitState !== "conflict"
        width: dot ? 14 : Math.max(18, Math.min(26, root.size * 0.26))
        height: width
        radius: width / 2
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: dot ? -2 : -5
        color: Icons.gitColor(root.gitState)
        border.width: 2
        border.color: root.selected ? Theme.primaryContainer : Theme.surface
        Text {
            visible: !parent.dot
            anchors.centerIn: parent
            text: Icons.gitLetter(root.gitState)
            font.family: Theme.font
            font.pixelSize: Math.round(parent.width * 0.56)
            font.weight: Font.Bold
            color: Theme.bgDark
        }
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
