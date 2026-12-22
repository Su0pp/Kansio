import QtQuick
import Kansio

// Breadcrumb pill. Click the empty part (or Ctrl+L) to type a path instead.
Item {
    id: root

    property string path
    property bool editing: false
    signal navigateTo(string path)
    signal dropOn(var urls, string path)
    signal editFinished
    // A server address typed in (smb://, sftp://, …)
    signal connectTo(string uri)

    implicitHeight: 44

    function edit() {
        editing = true
        input.text = path.startsWith("trash:") ? path : Fs.prettyPath(path) + (path === "/" ? "" : "/")
        input.forceActiveFocus()
        input.selectAll()
    }
    function stopEditing() {
        if (!editing) return
        editing = false
        editFinished()
    }

    onPathChanged: crumbs.model = Fs.crumbs(path)

    Rectangle {
        id: bg
        anchors.fill: parent
        radius: root.editing ? Theme.radiusLg : height / 2
        color: root.editing ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
        border.width: root.editing ? 2 : 0
        border.color: invalid.running ? Theme.red : Theme.primary
        Behavior on radius {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    // Click empty space to start typing.
    MouseArea {
        anchors.fill: parent
        cursorShape: root.editing ? Qt.IBeamCursor : Qt.ArrowCursor
        onClicked: if (!root.editing) root.edit()
    }

    ListView {
        id: crumbs
        visible: !root.editing
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        orientation: ListView.Horizontal
        clip: true
        interactive: false
        spacing: 0
        model: Fs.crumbs(root.path)
        onCountChanged: positionViewAtEnd()
        onWidthChanged: positionViewAtEnd()

        delegate: Row {
            id: crumb
            required property var modelData
            required property int index
            readonly property bool last: index === crumbs.count - 1
            height: crumbs.height

            Text {
                visible: crumb.index > 0
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.chevron
                font.family: Theme.iconFont
                font.pixelSize: 16
                color: Theme.outline
            }

            Item {
                width: chip.implicitWidth
                height: parent.height

                Rectangle {
                    id: chipBg
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    radius: chipMouse.pressed ? Theme.radiusMd : height / 2
                    color: crumbDrop.containsDrag ? Theme.alpha(Theme.primary, 0.3)
                         : crumb.last ? Theme.primaryContainer
                         : chipMouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
                         : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.durEffects } }
                    Behavior on radius {
                        NumberAnimation {
                            duration: Theme.durFastSpatial
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: Theme.curveFastSpatial
                        }
                    }
                }

                Row {
                    id: chip
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 12
                    rightPadding: 12
                    spacing: 7

                    Text {
                        visible: crumb.index === 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: crumb.modelData.kind === "home" ? Icons.home
                            : crumb.modelData.kind === "trash" ? Icons.trash
                            : crumb.modelData.kind === "recent" ? Icons.history
                            : crumb.modelData.kind === "drive" ? Icons.usb
                            : Icons.computer
                        font.family: Theme.iconFont
                        font.pixelSize: 16
                        color: crumb.last ? Theme.primaryContainerText : Theme.blue
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: crumb.modelData.name
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        font.weight: crumb.last ? Font.DemiBold : Font.Normal
                        color: crumb.last ? Theme.primaryContainerText : Theme.textVariant
                    }
                }

                DropArea {
                    id: crumbDrop
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onEntered: (drag) => drag.accept(Qt.CopyAction)
                    onDropped: (d) => { root.dropOn(d.urls, crumb.modelData.path); d.accept(Qt.CopyAction) }
                }

                MouseArea {
                    id: chipMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.navigateTo(crumb.modelData.path)
                }
            }
        }
    }

    TextInput {
        id: input
        visible: root.editing
        anchors.fill: parent
        anchors.leftMargin: 18
        anchors.rightMargin: 18
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        font.family: Theme.font
        font.pixelSize: Theme.textMd
        color: Theme.textColor
        selectionColor: Theme.primaryContainer
        selectedTextColor: Theme.primaryContainerText
        selectByMouse: true

        Keys.onEscapePressed: root.stopEditing()
        onAccepted: {
            const t = text.trim()
            if (/^[a-z][a-z0-9+.-]*:\/\//i.test(t) && !/^file:/i.test(t)) {
                root.connectTo(t)
                root.stopEditing()
            } else if (Fs.isDir(text)) {
                root.navigateTo(Fs.normalize(text))
                root.stopEditing()
            } else {
                invalid.restart()
            }
        }
        onActiveFocusChanged: if (!activeFocus) root.stopEditing()
    }

    // Shake when the typed path isn't a folder.
    SequentialAnimation {
        id: invalid
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 26; duration: 50 }
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 10; duration: 70 }
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 22; duration: 60 }
        NumberAnimation { target: input; property: "anchors.leftMargin"; to: 18; duration: 60 }
        PauseAnimation { duration: 400 }
    }
}
