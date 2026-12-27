import QtQuick
import Kansio

// Stack of progress cards for running file operations (bottom-right of the panel).
Column {
    id: root
    spacing: 8
    width: 360

    component ProgressM3: Item {
        // M3 Expressive linear indicator: rounded active segment, a gap,
        // the remaining track, and a stop dot at the end.
        id: bar
        property real value: 0 // -1 = indeterminate
        implicitHeight: 6

        readonly property real gap: 4
        readonly property real activeW: bar.value < 0 ? 0 : Math.max(height, (width - gap) * bar.value)

        Rectangle { // track
            x: bar.value < 0 ? 0 : bar.activeW + bar.gap
            width: Math.max(0, bar.width - x)
            height: bar.height
            radius: height / 2
            color: Theme.secondaryContainer
            visible: width > bar.height
        }
        Rectangle { // stop indicator
            visible: bar.value >= 0 && bar.value < 0.98
            width: 4; height: 4; radius: 2
            anchors.right: parent.right
            anchors.rightMargin: 1
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.primary
        }
        Rectangle { // active
            visible: bar.value >= 0
            width: bar.activeW
            height: bar.height
            radius: height / 2
            color: Theme.primary
            Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }
        Rectangle { // indeterminate sweep
            id: sweep
            visible: bar.value < 0
            width: bar.width * 0.3
            height: bar.height
            radius: height / 2
            color: Theme.primary
            SequentialAnimation on x {
                running: sweep.visible
                loops: Animation.Infinite
                NumberAnimation { from: -sweep.width; to: bar.width; duration: 1100; easing.type: Easing.InOutCubic }
            }
        }
        clip: true
    }

    Repeater {
        model: FileOps.jobs
        delegate: Item {
            id: card
            required property int jobId
            required property string kind
            required property string label
            required property string detail
            required property double progress
            required property bool shown
            required property string jobState
            required property string pace   // speed and time left
            readonly property bool waiting: jobState === "waiting"
            readonly property bool paused: jobState === "paused"

            width: root.width
            height: shown ? (pace.length ? 102 : 84) : 0
            opacity: shown ? 1 : 0
            visible: height > 0
            Behavior on height {
                NumberAnimation {
                    duration: Theme.durSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveSpatial
                }
            }
            Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusLgx
                color: Theme.surfaceContainerHighest
                clip: true

                Rectangle {
                    id: tile
                    x: 14; y: 14
                    width: 36; height: 36
                    radius: 12
                    color: card.kind === "trash" || card.kind === "delete" ? Theme.alpha(Theme.red, 0.15)
                                                                          : Theme.primaryContainer
                    Text {
                        anchors.centerIn: parent
                        text: card.waiting ? Icons.clock : card.paused ? Icons.pause
                            : card.kind === "trash" || card.kind === "delete" ? Icons.trash
                            : card.kind === "move" ? Icons.move
                            : card.kind === "action" ? Icons.flash
                            : Icons.copy
                        font.family: Theme.iconFont
                        font.pixelSize: 18
                        color: card.kind === "trash" || card.kind === "delete" ? Theme.red
                                                                              : Theme.primaryContainerText
                    }
                    // Expressive: the tile slowly morphs while working.
                    SequentialAnimation on radius {
                        running: card.visible && card.jobState === "running"
                        loops: Animation.Infinite
                        NumberAnimation { to: 18; duration: 900; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 10; duration: 900; easing.type: Easing.InOutSine }
                    }
                }

                Column {
                    anchors.left: tile.right
                    anchors.leftMargin: 12
                    anchors.right: pause.left
                    anchors.rightMargin: 6
                    y: 14
                    spacing: 3
                    Text {
                        width: parent.width
                        text: card.label
                        elide: Text.ElideMiddle
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        font.weight: Font.Medium
                        color: Theme.textColor
                    }
                    Text {
                        width: parent.width
                        text: card.paused ? "Paused" + (card.detail && !card.detail.startsWith("Waiting for") ? "  ·  " + card.detail : "")
                                          : card.detail || "Preparing…"
                        elide: Text.ElideMiddle
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.textVariant
                    }
                    Text {
                        visible: card.pace.length > 0
                        width: parent.width
                        text: card.pace
                        elide: Text.ElideRight
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.textVariant
                    }
                }

                IconButton {
                    id: pause
                    anchors.right: cancel.left
                    y: 12
                    size: 36
                    iconSize: 18
                    icon: card.waiting || card.paused ? Icons.play : Icons.pause
                    tip: card.waiting ? "Start now, without waiting" : card.paused ? "Continue" : "Pause"
                    onClicked: card.waiting ? FileOps.startNow(card.jobId) : FileOps.setPaused(card.jobId, !card.paused)
                }
                IconButton {
                    id: cancel
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    y: 12
                    size: 36
                    iconSize: 18
                    icon: Icons.close
                    tip: "Cancel"
                    onClicked: FileOps.cancel(card.jobId)
                }

                ProgressM3 {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 14
                    value: card.waiting ? 0 : card.paused ? Math.max(0, card.progress) : card.progress
                    opacity: card.jobState === "running" ? 1 : 0.5
                }
            }
        }
    }
}
