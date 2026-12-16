import QtQuick
import Kansio

// Collapsed: a round search button. Open: a pill that filters the current folder.
Item {
    id: root

    property bool open: false
    property alias text: input.text
    property string placeholder: "Filter this folder"
    signal done

    implicitHeight: 44
    implicitWidth: open ? 300 : 44

    Behavior on implicitWidth {
        NumberAnimation {
            duration: Theme.durSpatial
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.curveSpatial
        }
    }

    function activate() {
        open = true
        input.forceActiveFocus()
        input.selectAll()
    }
    function dismiss() {
        input.text = ""
        open = false
        done()
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.open ? Theme.surfaceContainerHigh
             : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
             : "transparent"
        border.width: root.open && input.activeFocus ? 2 : 0
        border.color: Theme.primary
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    Text {
        id: glyph
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        text: Icons.search
        font.family: Theme.iconFont
        font.pixelSize: 20
        color: root.open ? Theme.primary : Theme.textVariant
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: root.open ? Qt.IBeamCursor : Qt.PointingHandCursor
        onClicked: root.activate()
    }

    TextInput {
        id: input
        anchors.left: glyph.right
        anchors.leftMargin: 10
        anchors.right: clear.left
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        visible: root.open
        clip: true
        font.family: Theme.font
        font.pixelSize: Theme.textMd
        color: Theme.textColor
        selectionColor: Theme.primaryContainer
        selectedTextColor: Theme.primaryContainerText
        selectByMouse: true

        Text {
            visible: !input.text.length
            text: root.placeholder
            font: input.font
            color: Theme.outline
        }

        Keys.onEscapePressed: root.dismiss()
        Keys.onDownPressed: root.done() // hand focus back to the file view
        onAccepted: root.done()
    }

    IconButton {
        id: clear
        visible: root.open
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        size: 34
        iconSize: 16
        icon: Icons.close
        onClicked: root.dismiss()
    }
}
