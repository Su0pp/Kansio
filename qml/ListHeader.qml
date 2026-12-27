import QtQuick
import Kansio

// The list's column titles; a click sorts by that column.
Rectangle {
    id: root

    required property var host

    z: 3
    x: root.host.leftMargin
    width: root.host.width - root.host.leftMargin - root.host.rightMargin
    height: 38
    color: Theme.surface
    Row {
        anchors.fill: parent
        HeaderCell { label: "Name"; key: 0; width: parent.width - root.host.colSize - root.host.colDate - root.host.colType }
        HeaderCell { label: "Size"; key: 1; width: root.host.colSize; align: Text.AlignRight }
        HeaderCell { label: root.host.fm.isTrash ? "Deleted" : root.host.fm.isRecent ? "Opened" : "Modified"; key: 2; width: root.host.colDate; visible: width > 0 }
        HeaderCell { label: root.host.fm.isTrash ? "Original location" : root.host.fm.isGathered ? "Folder" : "Type"; key: 3; width: root.host.colType; visible: width > 0 }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.outlineVariant
    }

    component HeaderCell: Item {
        id: hc
        property string label
        property int key
        property int align: Text.AlignLeft
        readonly property bool active: root.host.fm.sortKey === key
        height: parent.height

        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: height / 2
            color: hm.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: hc.align === Text.AlignLeft ? parent.left : undefined
            anchors.right: hc.align === Text.AlignRight ? parent.right : undefined
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 4
            layoutDirection: hc.align === Text.AlignRight ? Qt.RightToLeft : Qt.LeftToRight
            Text {
                text: hc.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                font.weight: hc.active ? Font.DemiBold : Font.Normal
                color: hc.active ? Theme.primary : Theme.outline
            }
            Text {
                visible: hc.active
                anchors.verticalCenter: parent.verticalCenter
                text: root.host.fm.sortAscending ? Icons.sortAsc : Icons.sortDesc
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: Theme.primary
            }
        }
        MouseArea {
            id: hm
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                root.host.sortPicked(hc.key, hc.active ? !root.host.fm.sortAscending : true)
            }
        }
    }
}
