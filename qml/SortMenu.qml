import QtQuick
import Kansio
import QtQuick.Controls

Popup {
    id: root

    property int sortKey: 0
    property bool ascending: true
    property int groupBy: 0
    signal sortKeyPicked(int key)
    signal ascendingPicked(bool asc)
    signal groupPicked(int by)

    padding: 8
    width: 220
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

    background: Rectangle {
        color: Theme.surfaceContainerHighest
        radius: Theme.radiusLg
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.85; to: 1
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 }
    }
    transformOrigin: Popup.TopRight

    component Option: Item {
        id: opt
        property string label
        property string glyph
        property bool active
        signal picked
        width: parent.width
        height: 40

        Rectangle {
            anchors.fill: parent
            radius: opt.active ? Theme.radiusMd : height / 2
            color: opt.active ? Theme.secondaryContainer
                 : m.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
                 : "transparent"
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        }
        Text {
            id: g
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            text: opt.active ? Icons.check : opt.glyph
            font.family: Theme.iconFont
            font.pixelSize: 17
            color: opt.active ? Theme.secondaryContainerText : Theme.textVariant
        }
        Text {
            anchors.left: g.right
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: opt.label
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: opt.active ? Theme.secondaryContainerText : Theme.textColor
        }
        MouseArea {
            id: m
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: opt.picked()
        }
    }

    component Title: Text {
        leftPadding: 12
        topPadding: 4
        bottomPadding: 6
        font.family: Theme.font
        font.pixelSize: 11
        font.weight: Font.DemiBold
        color: Theme.outline
    }

    contentItem: Column {
        spacing: 2

        Title { text: "Sort by" }
        Option { label: "Name"; glyph: Icons.sort; active: root.sortKey === 0; onPicked: root.sortKeyPicked(0) }
        Option { label: "Size"; glyph: Icons.sort; active: root.sortKey === 1; onPicked: root.sortKeyPicked(1) }
        Option { label: "Modified"; glyph: Icons.sort; active: root.sortKey === 2; onPicked: root.sortKeyPicked(2) }
        Option { label: "Type"; glyph: Icons.sort; active: root.sortKey === 3; onPicked: root.sortKeyPicked(3) }

        Rectangle { width: parent.width; height: 1; color: Theme.outlineVariant }
        Item { width: 1; height: 4 }

        Option { label: "Ascending"; glyph: Icons.sortAsc; active: root.ascending; onPicked: root.ascendingPicked(true) }
        Option { label: "Descending"; glyph: Icons.sortDesc; active: !root.ascending; onPicked: root.ascendingPicked(false) }

        Rectangle { width: parent.width; height: 1; color: Theme.outlineVariant }

        Title { text: "Group by" }
        Option { label: "Nothing"; glyph: Icons.sort; active: root.groupBy === 0; onPicked: root.groupPicked(0) }
        Option { label: "Date"; glyph: Icons.clock; active: root.groupBy === 1; onPicked: root.groupPicked(1) }
        Option { label: "Type"; glyph: Icons.file; active: root.groupBy === 2; onPicked: root.groupPicked(2) }
    }
}
