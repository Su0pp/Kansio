import QtQuick
import Kansio
import QtQuick.Controls

ScrollBar {
    id: bar
    policy: ScrollBar.AsNeeded
    minimumSize: 0.06
    padding: 3

    contentItem: Rectangle {
        implicitWidth: bar.hovered || bar.pressed ? 8 : 5
        implicitHeight: 40
        radius: width / 2
        color: Theme.alpha(Theme.textColor, bar.pressed ? 0.45 : bar.hovered ? 0.32 : 0.2)
        opacity: bar.active || bar.hovered ? 1 : 0
        Behavior on implicitWidth {
            NumberAnimation {
                duration: Theme.durFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveFastSpatial
            }
        }
        Behavior on opacity { NumberAnimation { duration: 300 } }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    }
    background: Item {}
}
