import QtQuick
import Kansio

Rectangle {
    id: root

    property FileModel model

    readonly property string summary: {
        if (!model) return ""
        if (model.loading) return "Loading…"
        const n = model.count
        let s = n + (n === 1 ? " item" : " items")
        if (model.isSearch) {
            s = model.searching ? "Searching… " + n + " found"
              : n + (n === 1 ? " result" : " results") + (model.searchLimitHit ? " (showing the first " + n + ")" : "")
        }
        else if (model.filter.length)
            s = n + " of " + model.totalCount + " match"
        const sel = model.selectionCount
        if (sel > 0) {
            s += "  ·  " + sel + " selected"
            const files = sel - model.selectedFolders
            if (files > 0)
                s += " (" + Fs.formatSize(model.selectedSize) + ")"
        }
        return s
    }

    implicitHeight: 32
    implicitWidth: label.implicitWidth + 28 + (spinner.visible ? 22 : 0)
    radius: height / 2
    color: Theme.surfaceContainerHigh

    Behavior on implicitWidth {
        NumberAnimation {
            duration: Theme.durFastSpatial
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.curveFastSpatial
        }
    }

    // Small M3-style loading indicator: a morphing square that spins.
    Rectangle {
        id: spinner
        visible: root.model && (root.model.loading || root.model.searching)
        width: 12; height: 12
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.primary
        radius: 3
        RotationAnimation on rotation { running: spinner.visible; loops: Animation.Infinite; from: 0; to: 360; duration: 900 }
        SequentialAnimation on radius {
            running: spinner.visible; loops: Animation.Infinite
            NumberAnimation { to: 6; duration: 450 }
            NumberAnimation { to: 3; duration: 450 }
        }
    }

    Text {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        x: spinner.visible ? 34 : 14
        text: root.summary
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        color: Theme.textVariant
    }
}
