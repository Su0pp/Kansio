import QtQuick
import Kansio

// One line of an archive's contents: indented by depth, a small type glyph, the name,
// and the size (files) or how many files are inside (folders).
Item {
    id: row

    property var entry: ({})
    property int indent: 16
    // Quick Look: folders fold and unfold
    property bool collapsible: false
    property bool expanded: true
    signal toggled

    readonly property string suffix: {
        const n = entry.name || ""
        const d = n.lastIndexOf(".")
        return d > 0 ? n.substring(d + 1).toLowerCase() : ""
    }
    readonly property string kind: entry.dir ? "folder" : Icons.kindOf(false, "", suffix, false, entry.name || "")

    height: 28

    Text {
        id: chevron
        visible: row.collapsible && !!row.entry.dir
        x: (row.entry.depth || 0) * row.indent
        width: row.collapsible ? 18 : 0
        height: 18
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        anchors.verticalCenter: parent.verticalCenter
        text: Icons.chevron
        rotation: row.expanded ? 90 : 0
        Behavior on rotation { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        font.family: Theme.iconFont
        font.pixelSize: 14
        color: Theme.textVariant
    }
    Text {
        id: glyph
        x: (row.entry.depth || 0) * row.indent + chevron.width
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        text: Icons.glyph(row.kind)
        font.family: Theme.iconFont
        font.pixelSize: 15
        color: Icons.color(row.kind)
    }
    Text {
        anchors.left: glyph.right
        anchors.leftMargin: 6
        anchors.right: sizeText.left
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideMiddle
        text: row.entry.name || ""
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        color: Theme.textColor
    }
    Text {
        id: sizeText
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: row.entry.dir ? (row.entry.files === 1 ? "1 file" : (row.entry.files || 0) + " files")
                            : Fs.formatSize(row.entry.size || 0)
        font.family: Theme.font
        font.pixelSize: 11
        color: Theme.textVariant
    }

    MouseArea {
        anchors.fill: parent
        enabled: row.collapsible && !!row.entry.dir
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: row.toggled()
    }
}
