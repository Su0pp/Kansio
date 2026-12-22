import QtQuick
import Kansio

// Git mark on an icon's corner: a letter, or a dot for folders with changes inside.
Rectangle {
    id: root
    property string gitState
    property bool dot: false
    property int size: 20

    width: dot ? 14 : size
    height: width
    radius: width / 2
    color: Icons.gitColor(gitState)
    border.width: 2

    // Centred by the letter itself: a line of text has more room above its capitals than
    // below, how much depends on the font, and that shows in a circle this small.
    TextMetrics {
        id: ink
        font: letter.font
        text: letter.text
    }
    Text {
        id: letter
        visible: !root.dot
        x: root.width / 2 - ink.tightBoundingRect.x - ink.tightBoundingRect.width / 2
        y: root.height / 2 - ink.tightBoundingRect.y - ink.tightBoundingRect.height / 2 - baselineOffset
        text: Icons.gitLetter(root.gitState)
        font.family: Theme.font
        font.pixelSize: Math.round(root.width * 0.56)
        font.weight: Font.Bold
        color: Theme.bgDark
    }
}
