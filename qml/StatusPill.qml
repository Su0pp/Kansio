import QtQuick
import Kansio

Rectangle {
    id: root

    property FileModel model
    property GitStatus git: null
    readonly property bool inRepo: git !== null && git.active && git.inRepo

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
    implicitWidth: label.implicitWidth + 28 + (spinner.visible ? 22 : 0) + (inRepo ? gitRow.width + 12 : 0)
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

    // The git branch, how far it is from its remote, and changes in this folder
    Row {
        id: gitRow
        visible: root.inRepo
        anchors.left: label.right
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Rectangle { width: 1; height: 14; color: Theme.outline; opacity: 0.5; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Icons.branch
            font.family: Theme.iconFont
            font.pixelSize: 14
            color: Theme.secondary
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, 180)
            elide: Text.ElideMiddle
            text: root.git ? root.git.branch : ""
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textColor
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: text.length > 0
            text: !root.git ? "" : (root.git.ahead ? "↑" + root.git.ahead : "") + (root.git.ahead && root.git.behind ? " " : "")
                                   + (root.git.behind ? "↓" + root.git.behind : "")
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textVariant
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.git !== null && root.git.changes > 0
            text: root.git ? "·  " + root.git.changes + (root.git.changes === 1 ? " change" : " changes") : ""
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.yellow
        }
    }
    MouseArea {
        id: gitMouse
        anchors.fill: gitRow
        enabled: root.inRepo
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
    }
    TipM3 {
        parent: gitRow
        above: true
        visible: gitMouse.containsMouse && root.inRepo
        text: !root.inRepo ? "" : [
            root.git.detached ? "Git: at commit " + root.git.branch + ", not on a branch" : "Git branch " + root.git.branch,
            root.git.ahead ? root.git.ahead + (root.git.ahead === 1 ? " commit" : " commits") + " to push" : "",
            root.git.behind ? root.git.behind + (root.git.behind === 1 ? " commit" : " commits") + " to pull" : "",
            root.git.changes ? root.git.changes + " changed in this folder and below" : "Nothing changed here"].filter(x => x).join("\n")
    }
}
