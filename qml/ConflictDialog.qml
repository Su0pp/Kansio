import QtQuick
import QtQuick.Controls
import Kansio

// "x already exists" dialog. Conflicts from several jobs queue up.
Popup {
    id: root

    property var queue: []
    property var info: ({})
    property int jobId: -1
    property bool applyAll: false

    readonly property bool bothDirs: !!info.srcIsDir && !!info.dstIsDir
    readonly property bool mismatch: !!info.mismatch

    function ask(id, conflictInfo) {
        queue.push({ id: id, info: conflictInfo })
        if (!opened) next()
    }
    function next() {
        if (!queue.length) { close(); return }
        const c = queue.shift()
        jobId = c.id
        info = c.info
        applyAll = false
        open()
        contentItem.forceActiveFocus()
    }
    function answer(action) {
        FileOps.resolveConflict(jobId, action, applyAll)
        if (queue.length) next(); else close()
    }

    // Matches FileJob::Action
    readonly property int actSkip: 0
    readonly property int actKeepBoth: 1
    readonly property int actReplace: 2
    readonly property int actCancel: 3

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent.width - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.NoAutoClose

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }

    background: Rectangle {
        color: Theme.surfaceContainerHigh
        radius: Theme.radiusXl
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.9; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    component Side: Rectangle {
        id: side
        property string title
        property bool isDir
        property double size
        property double modified
        property string hint
        width: parent.width
        height: 64
        radius: Theme.radiusLg
        color: Theme.surfaceContainerHighest

        FileGlyph {
            id: g
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            size: 40
            kind: side.isDir ? "folder" : Icons.kindOf(false, "", (root.info.name || "").split(".").pop().toLowerCase(), false, root.info.name)
        }
        Column {
            anchors.left: g.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Row {
                spacing: 8
                Text {
                    text: side.title
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    font.weight: Font.Medium
                    color: Theme.textColor
                }
                Rectangle {
                    visible: side.hint.length > 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: hintText.implicitWidth + 14
                    height: 20
                    radius: 10
                    color: Theme.tertiaryContainer
                    Text {
                        id: hintText
                        anchors.centerIn: parent
                        text: side.hint
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.cyan
                    }
                }
            }
            Text {
                text: (side.isDir ? "Folder" : Fs.formatSize(side.size)) + "  ·  " + Fs.formatDate(side.modified)
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.textVariant
            }
        }
    }

    contentItem: Column {
        spacing: 16
        focus: true

        Keys.onEscapePressed: root.answer(root.actCancel)
        Keys.onReturnPressed: root.answer(root.mismatch ? root.actKeepBoth : root.actReplace)

        Text {
            width: parent.width
            text: "“" + (root.info.name || "") + "” already exists"
            wrapMode: Text.Wrap
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: root.mismatch
                  ? "A " + (root.info.dstIsDir ? "folder" : "file") + " with this name is already in “" + root.info.folder + "”. You can keep both or skip this one."
                  : root.bothDirs
                  ? "A folder with this name is already in “" + root.info.folder + "”. Merging adds the new files into it and asks again for any file that exists in both."
                  : "A file with this name is already in “" + root.info.folder + "”. Replacing it overwrites the existing file."
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
            lineHeight: 1.15
        }

        Column {
            width: parent.width
            spacing: 6
            Side {
                title: "Already there"
                isDir: !!root.info.dstIsDir
                size: root.info.dstSize || 0
                modified: root.info.dstModified || 0
                hint: !root.bothDirs && (root.info.dstModified || 0) > (root.info.srcModified || 0) ? "Newer" : ""
            }
            Side {
                title: "Incoming"
                isDir: !!root.info.srcIsDir
                size: root.info.srcSize || 0
                modified: root.info.srcModified || 0
                hint: !root.bothDirs && (root.info.srcModified || 0) > (root.info.dstModified || 0) ? "Newer" : ""
            }
        }

        // "Apply to all" checkbox
        Item {
            width: parent.width
            height: 32
            Row {
                spacing: 10
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    text: root.applyAll ? Icons.checkOn : Icons.checkOff
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: root.applyAll ? Theme.primary : Theme.outline
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Do this for every conflict in this operation"
                    font.family: Theme.font
                    font.pixelSize: Theme.textMd
                    color: Theme.textColor
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.applyAll = !root.applyAll
            }
        }

        Item {
            width: parent.width
            height: 40
            M3Button {
                anchors.left: parent.left
                style: "text"
                text: "Cancel"
                onClicked: root.answer(root.actCancel)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: "Skip"; onClicked: root.answer(root.actSkip) }
                M3Button {
                    style: root.mismatch ? "filled" : "tonal"
                    text: "Keep both"
                    onClicked: root.answer(root.actKeepBoth)
                }
                M3Button {
                    visible: !root.mismatch
                    style: "filled"
                    text: root.bothDirs ? "Merge" : "Replace"
                    onClicked: root.answer(root.actReplace)
                }
            }
        }
    }
}
