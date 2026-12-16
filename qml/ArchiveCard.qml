import QtQuick
import Kansio

// Details pane: what's inside an archive, at the top level, with totals.
// Quick Look (Space) shows the whole tree.
Rectangle {
    id: root

    property var contents: ({})
    // Off in Quick Look, which lists everything below the card itself.
    property bool listRows: true
    readonly property var topRows: (contents.rows || []).filter(r => r.depth === 0)
    readonly property int shown: Math.min(topRows.length, 8)

    width: parent ? parent.width : 0
    height: col.implicitHeight + 24
    radius: Theme.radiusLg
    color: Theme.surfaceContainer

    function summary() {
        const c = contents
        if (c.encrypted && !(c.rows || []).length)
            return "Locked with a password: the names are hidden too"
        if (c.error)
            return c.error
        const parts = []
        const f = c.files || 0, d = c.folders || 0
        if (f || !d) parts.push(f + (f === 1 ? " file" : " files"))
        if (d) parts.push(d + (d === 1 ? " folder" : " folders"))
        let s = parts.join(", ") + (c.truncated ? " or more" : "")
        if (c.total) s += " · " + Fs.formatSize(c.total) + " unpacked"
        return s
    }

    Column {
        id: col
        x: 14
        y: 12
        width: parent.width - 28
        spacing: 6

        Row {
            spacing: 6
            Text {
                text: "CONTENTS"
                font.family: Theme.font
                font.pixelSize: 10
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
                color: Theme.primary
            }
            Text {
                visible: !!root.contents.encrypted
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.locked
                font.family: Theme.iconFont
                font.pixelSize: 11
                color: Theme.primary
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: root.summary()
            font.family: Theme.font
            font.pixelSize: 11
            color: root.contents.error ? Theme.red : Theme.textVariant
        }
        Column {
            width: parent.width
            visible: root.listRows && root.shown > 0
            Repeater {
                model: root.topRows.slice(0, root.shown)
                delegate: ArchiveRow {
                    required property var modelData
                    width: parent.width
                    entry: modelData
                }
            }
        }
        Text {
            visible: root.listRows && (root.topRows.length > root.shown || (root.contents.rows || []).some(r => r.depth > 0))
            text: (root.topRows.length > root.shown ? (root.topRows.length - root.shown) + " more here · " : "")
                  + "Space shows everything"
            font.family: Theme.font
            font.pixelSize: 11
            color: Theme.outline
        }
    }
}
