import QtQuick
import Kansio

// The keys of one command: click one to press another in its place, × to remove it, + to add.
// Changes only come out through `edited`; whoever uses this saves them.
Column {
    id: root

    property var keys: []
    // The command these belong to ("newTab", "action:<id>"), so its own keys aren't in its way
    property string owner
    property bool single: false
    // Waiting for a key, or for an answer about one that's taken
    readonly property bool busy: at >= 0
    // `holder`: what had the new key until now, { id, label }, or {}
    signal edited(var keys, string key, var holder)

    property int at: -1        // the key being replaced; keys.length for a new one
    property string taken      // pressed, but something else has it
    property var holder: ({})
    property string note

    function record(i) {
        at = i
        taken = ""
        note = ""
        catcher.forceActiveFocus()
    }
    function stop() {
        at = -1
        taken = ""
        note = ""
    }
    function commit(key, from) {
        const list = Array.from(keys)
        list[at] = key
        stop()
        edited(list, key, from)
    }
    function pressed(e) {
        if (e.key === Qt.Key_Escape && !(e.modifiers & ~Qt.KeypadModifier)) { stop(); return }
        if (taken && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter)) { commit(taken, holder); return }
        const key = Shortcuts.fromPress(e.key, e.modifiers)
        if (!key) return
        taken = ""
        note = Shortcuts.problem(key)
        if (note) return
        if (Array.from(keys).includes(key)) { stop(); return }
        const h = Shortcuts.owner(key, Actions.list)
        if (h.id && h.id !== owner) { taken = key; holder = h; return }
        commit(key, {})
    }
    // Takes a key away from whatever has it.
    function release(key, from) {
        if (!from.id) return
        if (from.id.startsWith("action:")) {
            const a = Array.from(Actions.list).find(x => "action:" + x.id === from.id)
            if (a) Actions.save(Object.assign({}, a, { shortcut: "" }))
        } else {
            Shortcuts.set(from.id, Shortcuts.keys(from.id).filter(k => k !== key))
        }
    }

    spacing: 4

    Item {
        id: catcher
        width: 0; height: 0
        Keys.onShortcutOverride: (e) => e.accepted = root.busy
        Keys.onPressed: (e) => { if (root.busy) { root.pressed(e); e.accepted = true } }
        onActiveFocusChanged: if (!activeFocus) root.stop()
    }

    Row {
        anchors.right: parent.right
        spacing: 6

        Repeater {
            model: root.keys
            delegate: Rectangle {
                id: chip
                required property string modelData
                required property int index
                readonly property bool recording: root.at === index
                width: chipText.implicitWidth + (recording ? 24 : 42)
                height: 32
                radius: recording ? 16 : 8
                color: recording ? Theme.primary : chipMouse.containsMouse ? Theme.secondaryContainer : Theme.surfaceContainerHighest
                Behavior on color { ColorAnimation { duration: Theme.durEffects } }
                Text {
                    id: chipText
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: chip.recording ? (root.taken ? Shortcuts.pretty(root.taken) : "Press keys…") : Shortcuts.pretty(chip.modelData)
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    font.weight: Font.Medium
                    color: chip.recording ? Theme.primaryText : Theme.textColor
                }
                MouseArea {
                    id: chipMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.record(chip.index)
                }
                Text {
                    visible: !chip.recording
                    anchors.right: parent.right
                    anchors.rightMargin: 9
                    anchors.verticalCenter: parent.verticalCenter
                    text: Icons.close
                    font.family: Theme.iconFont
                    font.pixelSize: 13
                    color: removeMouse.containsMouse ? Theme.red : Theme.outline
                    MouseArea {
                        id: removeMouse
                        anchors.fill: parent
                        anchors.margins: -8
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.edited(Array.from(root.keys).filter((k, i) => i !== chip.index), "", {})
                    }
                }
            }
        }
        // A new key: + until it's clicked
        Rectangle {
            readonly property bool recording: root.busy && root.at === root.keys.length
            visible: recording || !root.single || root.keys.length === 0
            width: recording ? newText.implicitWidth + 24 : 32
            height: 32
            radius: 16
            color: recording ? Theme.primary : newMouse.containsMouse ? Theme.secondaryContainer : "transparent"
            Text {
                id: newText
                anchors.centerIn: parent
                text: !parent.recording ? Icons.plus : root.taken ? Shortcuts.pretty(root.taken) : "Press keys…"
                font.family: parent.recording ? Theme.font : Theme.iconFont
                font.pixelSize: parent.recording ? Theme.textSm : 16
                font.weight: Font.Medium
                color: parent.recording ? Theme.primaryText : Theme.textVariant
            }
            MouseArea {
                id: newMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.record(root.keys.length)
            }
        }
    }

    // What's in the way
    Row {
        visible: root.busy && (root.note.length > 0 || root.taken.length > 0)
        anchors.right: parent.right
        spacing: 4
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.note || "Used by “" + (root.holder.label || "") + "”"
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.yellow
        }
        M3Button {
            visible: root.taken.length > 0
            implicitHeight: 32
            style: "text"
            text: "Use it here"
            onClicked: root.commit(root.taken, root.holder)
        }
    }
}
