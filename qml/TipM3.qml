import QtQuick
import QtQuick.Controls
import Kansio

// Tooltip in the app's colours. Sits under its parent, or over it with `above`.
ToolTip {
    id: root
    property bool above: false
    delay: 600
    y: above ? -implicitHeight - 6 : parent.height + 6
    x: (parent.width - implicitWidth) / 2
    padding: 0
    contentItem: Text {
        text: root.text
        color: Theme.textColor
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        lineHeight: 1.15
        leftPadding: 10; rightPadding: 10; topPadding: 6; bottomPadding: 6
    }
    background: Rectangle {
        color: Theme.surfaceContainerHighest
        radius: Theme.radiusSm
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
    }
    // No fade-out: a lingering tooltip would swallow clicks on whatever is under it.
    exit: Transition {}
}
