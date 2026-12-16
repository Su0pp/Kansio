import QtQuick
import Kansio

// M3 Expressive common button. Styles: filled, tonal, text, danger.
Item {
    id: root

    property string text
    property string icon
    property string style: "filled"
    property bool highlighted: false // keyboard default
    property color textStyleColor: Theme.primary
    signal clicked

    readonly property color bg: style === "filled" ? Theme.primary
                              : style === "danger" ? Theme.red
                              : style === "tonal" ? Theme.secondaryContainer
                              : "transparent"
    readonly property color fg: style === "filled" ? Theme.primaryText
                              : style === "danger" ? Theme.bgDark
                              : style === "tonal" ? Theme.secondaryContainerText
                              : textStyleColor

    implicitHeight: 40
    implicitWidth: row.implicitWidth + (style === "text" ? 24 : 40)
    opacity: enabled ? 1 : 0.38

    Rectangle {
        anchors.fill: parent
        radius: mouse.pressed ? Theme.radiusMd : height / 2
        color: root.bg
        border.width: root.highlighted && root.style === "text" ? 1 : 0
        border.color: Theme.outline
        Behavior on radius {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        // state layer
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.fg
            opacity: mouse.pressed ? Theme.pressOpacity : mouse.containsMouse ? Theme.hoverOpacity : 0
            Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }
        }
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Text {
            visible: root.icon.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: root.icon
            font.family: Theme.iconFont
            font.pixelSize: 18
            color: root.fg
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            font.family: Theme.font
            font.pixelSize: 14
            font.weight: Font.Medium
            color: root.fg
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: root.enabled
        onClicked: root.clicked()
    }
}
