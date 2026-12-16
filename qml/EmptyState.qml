import QtQuick
import Kansio

Column {
    id: root

    property string glyph: Icons.emptyFolder
    property color accent: Theme.blue
    property string title
    property string subtitle

    spacing: 10

    Rectangle {
        id: tile
        anchors.horizontalCenter: parent.horizontalCenter
        width: 96
        height: 96
        radius: 36
        color: Theme.alpha(root.accent, 0.12)
        rotation: 0
        Text {
            anchors.centerIn: parent
            text: root.glyph
            font.family: Theme.iconFont
            font.pixelSize: 46
            color: root.accent
        }
        // Gentle expressive "breathing" of the shape.
        SequentialAnimation on radius {
            running: root.visible
            loops: Animation.Infinite
            NumberAnimation { to: 28; duration: 1800; easing.type: Easing.InOutSine }
            NumberAnimation { to: 44; duration: 1800; easing.type: Easing.InOutSine }
        }
    }
    Item { width: 1; height: 4 }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: root.title
        font.family: Theme.font
        font.pixelSize: 17
        font.weight: Font.DemiBold
        color: Theme.textColor
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: text.length > 0
        text: root.subtitle
        font.family: Theme.font
        font.pixelSize: Theme.textMd
        color: Theme.textVariant
    }
}
