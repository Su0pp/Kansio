import QtQuick
import Kansio

// Over split view while its sides are being compared: what's different, and what to do next.
Rectangle {
    id: root

    required property FolderCompare compare

    signal reviewRequested
    signal contentsRequested(bool on)
    signal refreshRequested
    signal stopRequested

    height: 48
    radius: height / 2
    color: Theme.surfaceContainerHigh

    readonly property var totals: compare.totals
    readonly property bool narrow: width < 900

    component Part: Item {
        id: part
        property string mark
        property int n: 0
        property string label
        property string brief
        visible: n > 0
        width: partRow.width
        height: 28
        Row {
            id: partRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            GitBadge { anchors.verticalCenter: parent.verticalCenter; gitState: part.mark; border.width: 0 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: part.n + (root.narrow ? part.brief.length ? " " + part.brief : "" : " " + part.label)
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
            }
        }
        MouseArea { id: partMouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
        TipM3 { visible: root.narrow && partMouse.containsMouse; text: part.n + " " + part.label }
    }

    Text {
        id: icon
        x: 18
        anchors.verticalCenter: parent.verticalCenter
        text: Icons.compare
        font.family: Theme.iconFont
        font.pixelSize: 18
        color: Theme.primary
    }
    // The first look has nothing to show yet; later ones keep the old result on screen.
    Text {
        id: note
        visible: !parts.visible
        anchors.left: icon.right
        anchors.leftMargin: 12
        anchors.right: buttons.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideMiddle
        text: root.compare.running ? root.compare.phase
            : root.compare.unreadable ? "The same, apart from " + (root.compare.unreadable === 1 ? "one thing" : root.compare.unreadable + " things") + " that couldn't be read"
            : root.compare.same === 0 ? "Nothing in either of them"
            : "Both sides are the same" + (root.compare.contents ? ", contents included" : "")
        font.family: Theme.font
        font.pixelSize: Theme.textMd
        color: Theme.textColor
    }
    Item {
        anchors.left: icon.right
        anchors.leftMargin: 14
        anchors.right: buttons.left
        anchors.rightMargin: 12
        height: parent.height
        clip: true
        Row {
            id: parts
            anchors.verticalCenter: parent.verticalCenter
            visible: root.compare.count > 0
            opacity: root.compare.running ? 0.5 : 1
            spacing: 18
            Part { mark: "only"; n: root.totals.onlyLeft; label: "only on the left"; brief: "left" }
            Part { mark: "only"; n: root.totals.onlyRight; label: "only on the right"; brief: "right" }
            Part { mark: "newer"; n: root.totals.newerLeft; label: "newer on the left"; brief: "left" }
            Part { mark: "newer"; n: root.totals.newerRight; label: "newer on the right"; brief: "right" }
            Part { mark: "differs"; n: root.totals.different; label: "different"; brief: "" }
        }
    }
    Row {
        id: buttons
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        M3Button {
            visible: root.compare.count > 0
            enabled: !root.compare.running
            anchors.verticalCenter: parent.verticalCenter
            height: 36
            style: "tonal"
            icon: Icons.swapSides
            text: "Copy differences…"
            onClicked: root.reviewRequested()
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            size: 36; iconSize: 18
            checked: root.compare.contents
            icon: Icons.fileSearch
            tip: root.compare.contents ? "Comparing contents. Click to go by size and date" : "Compare contents too, not just size and date (slower)"
            onClicked: root.contentsRequested(!root.compare.contents)
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            size: 36; iconSize: 18
            icon: Icons.refresh
            tip: "Compare again"
            enabled: !root.compare.running
            onClicked: root.refreshRequested()
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            size: 36; iconSize: 18
            icon: Icons.close
            tip: "Stop comparing"
            command: "compare"
            onClicked: root.stopRequested()
        }
    }
}
