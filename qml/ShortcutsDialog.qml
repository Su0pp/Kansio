import QtQuick
import QtQuick.Controls
import Kansio

// Every command with its keys, to look them up or to change them.
BigDialog {
    id: root

    signal resetAllRequested

    title: "Keyboard shortcuts"
    icon: Icons.keyboard
    width: Math.min(760, parent.width - 48)

    property var rows: []
    property Item recorder: null // the KeyChips waiting for a key
    // Esc then belongs to the recorder.
    closePolicy: recorder ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function show() {
        Shortcuts.reload()
        Actions.reload()
        filter.text = ""
        fill()
        open()
        list.positionViewAtBeginning()
        filter.forceActiveFocus()
    }
    function fill() {
        const all = Array.from(Shortcuts.commands)
        for (const a of Actions.list)
            all.push({ id: "action:" + a.id, label: a.name, section: "Custom actions" })
        const words = filter.text.toLowerCase().split(/\s+/).filter(w => w.length)
        rows = all.filter(c => {
            const text = (c.label + " " + c.section + " " + keysOf(c.id).map(k => Shortcuts.pretty(k)).join(" ")).toLowerCase()
            return words.every(w => text.includes(w))
        })
    }
    function action(id) { return Array.from(Actions.list).find(a => "action:" + a.id === id) }
    function keysOf(id) {
        if (!id.startsWith("action:")) return Shortcuts.keyMap[id] || []
        const a = action(id)
        return a && a.shortcut ? [a.shortcut] : []
    }
    // A command that got its default key back wins over an action that has it.
    function dropClashes() {
        for (const a of Array.from(Actions.list))
            if (a.shortcut && Shortcuts.owner(a.shortcut, []).id)
                Actions.save(Object.assign({}, a, { shortcut: "" }))
    }

    headerExtra: [
        Rectangle {
            anchors.right: resetAll.left
            anchors.rightMargin: 4
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            height: 40
            radius: 20
            color: Theme.surfaceContainerHighest
            Text {
                id: glass
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.search
                font.family: Theme.iconFont
                font.pixelSize: 17
                color: Theme.textVariant
            }
            Text {
                visible: !filter.text.length
                anchors.fill: filter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: "A command or a key"
                font: filter.font
                color: Theme.outline
            }
            TextInput {
                id: filter
                anchors.fill: parent
                anchors.leftMargin: 40
                anchors.rightMargin: 14
                verticalAlignment: TextInput.AlignVCenter
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
                selectionColor: Theme.primaryContainer
                selectByMouse: true
                clip: true
                onTextEdited: root.fill()
            }
        },
        M3Button {
            id: resetAll
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            style: "text"
            text: "Reset all"
            enabled: Shortcuts.changedCommands.length > 0
            onClicked: root.resetAllRequested()
        }
    ]

    ListView {
        id: list
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 8
        anchors.bottomMargin: foot.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 6000 // it's a short list, and one that's recording must stay
        ScrollBar.vertical: ScrollBarM3 {}
        model: root.rows

        delegate: Column {
            id: entry
            required property var modelData
            required property int index
            readonly property string cid: modelData.id
            readonly property bool isAction: cid.startsWith("action:")
            readonly property bool custom: Shortcuts.changedCommands.includes(cid)
            width: list.width - 16

            Text {
                visible: entry.index === 0 || root.rows[entry.index - 1].section !== entry.modelData.section
                topPadding: entry.index === 0 ? 4 : 18
                bottomPadding: 6
                leftPadding: 12
                text: entry.modelData.section
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                font.weight: Font.DemiBold
                color: Theme.primary
            }
            Rectangle {
                width: parent.width
                height: Math.max(48, chips.implicitHeight + 16)
                radius: Theme.radiusMd
                color: chips.busy || rowHover.hovered ? Theme.surfaceContainerHigh : "transparent"
                HoverHandler { id: rowHover }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.right: resetOne.left
                    anchors.rightMargin: 8
                    y: 8
                    height: 32
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: entry.modelData.label
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd + 1
                    color: Theme.textColor
                }
                IconButton {
                    id: resetOne
                    visible: entry.custom
                    anchors.right: chips.left
                    anchors.rightMargin: 6
                    y: 8
                    size: 32; iconSize: 16
                    icon: Icons.undo
                    tip: "Back to the default"
                    onClicked: { Shortcuts.reset(entry.cid); root.dropClashes() }
                }
                KeyChips {
                    id: chips
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    y: 8
                    owner: entry.cid
                    single: entry.isAction
                    keys: root.keysOf(entry.cid)
                    onBusyChanged: {
                        if (busy) root.recorder = chips
                        else if (root.recorder === chips) root.recorder = null
                    }
                    onEdited: (keys, key, holder) => {
                        release(key, holder)
                        if (entry.isAction) Actions.save(Object.assign({}, root.action(entry.cid), { shortcut: keys[0] || "" }))
                        else Shortcuts.set(entry.cid, keys)
                    }
                }
            }
        }

        Text {
            visible: root.rows.length === 0
            anchors.centerIn: parent
            text: "Nothing like that"
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        }
    }
    Text {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: 44
        leftPadding: 32
        rightPadding: 32
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: root.recorder ? "Press the keys you want, or Esc to leave it. If nothing happens, your desktop uses those keys itself"
                            : "Click a key to change it, + to add another. Arrow keys, Tab and Esc are fixed"
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        color: Theme.textVariant
    }
}
