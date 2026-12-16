import QtQuick
import Kansio

// Inline rename editor. Validates as you type; Enter saves, Esc cancels,
// clicking elsewhere saves if the new name is valid.
Item {
    id: root

    property string original
    property string dirPath
    property bool isDir: false
    property bool centered: false
    property int fontSize: Theme.textSm
    signal finished(bool commit, string newName)

    property bool done: false
    readonly property string error: input.text === original ? ""
                                   : FileOps.validateName(dirPath, input.text, original)

    implicitHeight: 28

    function finish(commit) {
        if (done) return
        done = true
        finished(commit && !error && input.text.trim() !== original, input.text.trim())
    }

    // Select the name without its extension, like every other file manager.
    function selectBase() {
        const t = input.text
        let end = t.length
        if (!isDir) {
            const lower = t.toLowerCase()
            const compound = [".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2"]
            let found = false
            for (const c of compound)
                if (lower.endsWith(c) && t.length > c.length) { end = t.length - c.length; found = true; break }
            if (!found) {
                const dot = t.lastIndexOf(".")
                if (dot > 0) end = dot
            }
        }
        input.select(0, end)
    }

    Rectangle {
        anchors.fill: parent
        radius: 10
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: root.error ? Theme.red : Theme.primary
        Behavior on border.color { ColorAnimation { duration: Theme.durEffects } }
    }

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        verticalAlignment: TextInput.AlignVCenter
        horizontalAlignment: root.centered && contentWidth < width ? TextInput.AlignHCenter : TextInput.AlignLeft
        clip: true
        text: root.original
        font.family: Theme.font
        font.pixelSize: root.fontSize
        color: Theme.textColor
        selectionColor: Theme.primary
        selectedTextColor: Theme.primaryText
        selectByMouse: true

        Component.onCompleted: {
            forceActiveFocus()
            root.selectBase()
        }
        Keys.onReturnPressed: (e) => { if (root.error) shake.restart(); else root.finish(true) }
        Keys.onEnterPressed: (e) => { if (root.error) shake.restart(); else root.finish(true) }
        Keys.onEscapePressed: root.finish(false)
        // Keep navigation keys inside the field.
        Keys.onUpPressed: {}
        Keys.onDownPressed: {}
        onActiveFocusChanged: if (!activeFocus) root.finish(true)
    }

    SequentialAnimation {
        id: shake
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 14; duration: 45 }
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 3; duration: 60 }
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 8; duration: 50 }
    }

    // Error bubble under the field
    Rectangle {
        visible: root.error.length > 0
        z: 10
        anchors.top: parent.bottom
        anchors.topMargin: 4
        anchors.horizontalCenter: root.centered ? parent.horizontalCenter : undefined
        anchors.left: root.centered ? undefined : parent.left
        width: Math.min(errText.implicitWidth + 20, 280)
        height: errText.implicitHeight + 12
        radius: Theme.radiusSm
        color: Theme.errorContainerColor
        Text {
            id: errText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 260)
            wrapMode: Text.Wrap
            text: root.error
            font.family: Theme.font
            font.pixelSize: 11
            color: Theme.fg
        }
    }
}
