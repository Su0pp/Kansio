import QtQuick
import Kansio
import QtQuick.Controls

// M3 Expressive icon button: round at rest, morphs to a squircle while pressed,
// and settles on a rounded square when toggled on.
Item {
    id: root

    property string icon
    property string tip
    property bool checked: false
    property int size: 40
    property int iconSize: 20
    property color iconColor: Theme.textVariant
    property color checkedColor: Theme.primaryContainer
    property color checkedIconColor: Theme.primaryContainerText
    readonly property alias hovered: mouse.containsMouse
    readonly property alias pressed: mouse.pressed

    signal clicked

    implicitWidth: size
    implicitHeight: size
    opacity: enabled ? 1 : 0.38
    Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }

    Rectangle {
        id: shape
        anchors.centerIn: parent
        width: parent.width
        height: parent.height
        radius: mouse.pressed ? Theme.radiusMd
              : root.checked ? Theme.radiusLg
              : height / 2
        color: root.checked ? root.checkedColor
             : mouse.pressed ? Theme.alpha(Theme.textColor, Theme.pressOpacity)
             : mouse.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity)
             : "transparent"
        scale: mouse.pressed ? 0.92 : 1

        Behavior on radius {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        Behavior on scale {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    Text {
        anchors.centerIn: parent
        text: root.icon
        font.family: Theme.iconFont
        font.pixelSize: root.iconSize
        color: root.checked ? root.checkedIconColor : root.iconColor
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: root.enabled
        onClicked: root.clicked()
    }

    ToolTip {
        id: tipPopup
        visible: root.tip.length > 0 && mouse.containsMouse && !mouse.pressed
        delay: 600
        y: root.height + 6
        x: (root.width - implicitWidth) / 2
        padding: 0
        contentItem: Text {
            text: root.tip
            color: Theme.textColor
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            leftPadding: 10; rightPadding: 10; topPadding: 6; bottomPadding: 6
        }
        background: Rectangle {
            color: Theme.surfaceContainerHighest
            radius: Theme.radiusSm
        }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 }
        }
    }
}
