import QtQuick
import QtMultimedia
import Kansio

// Quick Look's player. Loaded by address, only when there's something to play, so Qt
// Multimedia is optional: without it this fails to load and Quick Look shows the thumbnail.
Item {
    id: root

    property string path: ""
    property bool autoplay: true
    property bool audioOnly: false
    // Where the poster (thumbnail or cover) sits; the video covers it once it has a picture.
    readonly property bool hasVideo: player.hasVideo && !audioOnly
    // "Draw without the GPU": Qt can't be relied on to draw video then, so it's sound only.
    readonly property bool soundOnly: GraphicsInfo.api === GraphicsInfo.Software
    readonly property bool showsVideo: hasVideo && !soundOnly && started && player.error === MediaPlayer.NoError
    readonly property bool failed: player.error !== MediaPlayer.NoError
    readonly property bool playing: !failed && player.playbackState === MediaPlayer.PlayingState
    readonly property int barHeight: 64
    property bool started: false
    // From ffprobe, for files whose length Qt doesn't report (some WebM)
    property real knownDuration: 0
    // A colour matrix for videos Qt would draw washed out (see mislabelledColour() in fileinfo.cpp)
    property var colorFix: undefined
    readonly property real duration: player.duration > 0 ? player.duration : knownDuration

    property real volume: Math.max(0, Math.min(1, Number(Fs.setting("media/volume", 0.7)) || 0))
    property bool muted: String(Fs.setting("media/muted", "false")) === "true"

    function url(p) { return "file://" + encodeURI(p).replace(/#/g, "%23").replace(/\?/g, "%3F") }

    onPathChanged: {
        stop()
        if (path) startDelay.restart()
    }
    Component.onCompleted: if (path) startDelay.restart()

    // Holding an arrow key runs past files without starting each one.
    Timer {
        id: startDelay
        interval: 180
        onTriggered: {
            player.source = root.url(root.path)
            if (root.autoplay) player.play()
            // Shows the first frame and the length without making a sound.
            else player.pause()
        }
    }

    function stop() {
        startDelay.stop()
        player.stop()
        player.source = ""
        started = false
    }
    function toggle() {
        if (failed) return
        if (playing) { player.pause(); return }
        if (player.duration > 0 && player.position >= player.duration - 50) player.position = 0
        player.play()
    }
    function seekBy(ms) { seekTo(player.position + ms) }
    function seekTo(ms) {
        if (!player.seekable) return
        // Just short of the end: landing on it would count as finished.
        player.position = Math.max(0, Math.min(player.duration - 1, Math.round(ms)))
    }
    function setVolume(v) {
        volume = Math.max(0, Math.min(1, v))
        muted = false
        save.restart()
    }
    function toggleMute() { muted = !muted; save.restart() }
    Timer {
        id: save
        interval: 400
        onTriggered: { Fs.setSetting("media/volume", root.volume); Fs.setSetting("media/muted", root.muted) }
    }
    Component.onDestruction: if (save.running) { Fs.setSetting("media/volume", volume); Fs.setSetting("media/muted", muted) }

    function timeText(ms) {
        const s = Math.max(0, Math.floor(ms / 1000)), h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60
        const p = n => (n < 10 ? "0" : "") + n
        return h ? h + ":" + p(m) + ":" + p(s % 60) : m + ":" + p(s % 60)
    }

    MediaPlayer {
        id: player
        audioOutput: AudioOutput {
            // Ears hear loudness on a curve; a plain slider would do nearly nothing up top.
            volume: root.volume * root.volume * root.volume
            muted: root.muted
        }
        // Never for songs: cover art counts as a video track without a frame rate, and some
        // Qt versions (6.4) divide by it and crash.
        videoOutput: root.audioOnly ? null : video
        onPositionChanged: if (player.position > 0) root.started = true
        onMediaStatusChanged: if (player.mediaStatus === MediaPlayer.LoadedMedia || player.mediaStatus === MediaPlayer.BufferedMedia) reveal.restart()
    }
    // Paused at the start, the position never moves: show the first frame anyway.
    Timer { id: reveal; interval: 250; onTriggered: root.started = true }

    VideoOutput {
        id: video
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: bar.top
        anchors.bottomMargin: 12
        fillMode: VideoOutput.PreserveAspectFit
        opacity: root.showsVideo ? 1 : 0
        layer.enabled: root.colorFix !== undefined && !root.soundOnly
        layer.effect: ShaderEffect {
            property matrix4x4 fix: root.colorFix !== undefined ? root.colorFix : Qt.matrix4x4()
            fragmentShader: "qrc:/qt/qml/Kansio/shaders/colorfix.frag.qsb"
        }
    }
    // Apart from the video, so its colour fix doesn't touch the button.
    Item {
        anchors.fill: video
        MouseArea {
            anchors.fill: parent
            enabled: root.showsVideo
            onClicked: root.toggle()
        }
        // A big button while paused
        Rectangle {
            anchors.centerIn: parent
            width: 76; height: 76
            radius: 28
            color: Theme.alpha(Theme.bgDark, 0.62)
            visible: opacity > 0
            opacity: root.showsVideo && !root.playing ? 1 : 0
            scale: opacity > 0.5 ? 1 : 0.8
            Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }
            Behavior on scale { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Text {
                anchors.centerIn: parent
                text: Icons.play
                font.family: Theme.iconFont
                font.pixelSize: 38
                color: Theme.textColor
            }
        }
    }

    Rectangle {
        visible: root.soundOnly && root.hasVideo && !root.failed
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: bar.top
        anchors.bottomMargin: 20
        width: noteText.implicitWidth + 28
        height: 34
        radius: 17
        color: Theme.surfaceContainerHighest
        Text {
            id: noteText
            anchors.centerIn: parent
            text: "Sound only: the picture needs “Draw without the GPU” off (Settings)"
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textColor
        }
    }

    // ---------------- controls

    component Track: Item {
        id: track
        property real value: 0          // 0..1
        property bool showHandle: true
        signal moved(real v)
        readonly property bool dragging: area.pressed
        property real dragValue: 0
        readonly property real shown: dragging ? dragValue : value
        height: 28
        opacity: enabled ? 1 : 0.4
        readonly property real cut: Math.round(shown * (width - 4))
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, track.cut - 5)
            height: 10
            radius: 5
            color: Theme.primary
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: Math.min(parent.width, track.cut + 9)
            width: Math.max(0, parent.width - x)
            height: 10
            radius: 5
            color: Theme.surfaceContainerHighest
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: track.cut
            width: 4
            height: area.pressed ? 28 : area.containsMouse ? 25 : 22
            radius: 2
            color: Theme.primary
            Behavior on height { NumberAnimation { duration: 150 } }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            anchors.margins: -4
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            function at(x) { return Math.max(0, Math.min(1, (x - 4) / track.width)) }
            onPressed: (m) => { track.dragValue = at(m.x); track.moved(track.dragValue) }
            onPositionChanged: (m) => { if (pressed) { track.dragValue = at(m.x); track.moved(track.dragValue) } }
        }
        readonly property alias hoverX: area.mouseX
        readonly property alias hovered: area.containsMouse
    }

    Rectangle {
        id: bar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: root.barHeight
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerHigh

        // Play / pause: round while playing, squarer when paused
        Rectangle {
            id: playButton
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 52; height: 44
            radius: playMouse.pressed ? 10 : root.playing ? 16 : 22
            color: root.failed ? Theme.surfaceContainerHighest : playMouse.containsMouse ? Qt.lighter(Theme.primary, 1.08) : Theme.primary
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Text {
                anchors.centerIn: parent
                text: root.playing ? Icons.pause : Icons.play
                font.family: Theme.iconFont
                font.pixelSize: 24
                color: root.failed ? Theme.outline : Theme.primaryText
            }
            MouseArea {
                id: playMouse
                anchors.fill: parent
                enabled: !root.failed
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.toggle()
            }
        }

        Text {
            visible: root.failed
            anchors.left: playButton.right
            anchors.leftMargin: 16
            anchors.right: muteButton.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: "Can't play this here" + (player.errorString ? ": " + player.errorString : "")
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        }

        Text {
            id: posText
            visible: !root.failed
            anchors.left: playButton.right
            anchors.leftMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(implicitWidth, durText.implicitWidth)
            horizontalAlignment: Text.AlignRight
            text: root.timeText(seek.dragging ? seek.dragValue * player.duration : player.position)
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textColor
        }
        Track {
            id: seek
            visible: !root.failed
            anchors.left: posText.right
            anchors.leftMargin: 14
            anchors.right: durText.left
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            enabled: player.seekable && player.duration > 0
            value: root.duration > 0 ? Math.min(1, player.position / root.duration) : 0
            onMoved: (v) => root.seekTo(v * player.duration)
            // Time under the pointer
            Rectangle {
                visible: seek.hovered && seek.enabled
                x: Math.max(0, Math.min(seek.width - width, seek.hoverX - 4 - width / 2))
                y: -height - 12
                width: tipText.implicitWidth + 16
                height: 26
                radius: 9
                color: Theme.surfaceContainerHighest
                Text {
                    id: tipText
                    anchors.centerIn: parent
                    text: root.timeText(Math.max(0, Math.min(1, (seek.hoverX - 4) / seek.width)) * player.duration)
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textColor
                }
            }
        }
        Text {
            id: durText
            visible: !root.failed
            anchors.right: muteButton.left
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: root.duration > 0 ? root.timeText(root.duration) : "–:––"
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textVariant
        }
        IconButton {
            id: muteButton
            anchors.right: volumeTrack.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            icon: root.muted || root.volume === 0 ? Icons.volumeOff : root.volume < 0.5 ? Icons.volumeLow : Icons.volumeHigh
            tip: root.muted ? "Unmute (M)" : "Mute (M)"
            onClicked: root.toggleMute()
        }
        Track {
            id: volumeTrack
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(110, root.width * 0.14)
            value: root.muted ? 0 : root.volume
            onMoved: (v) => root.setVolume(v)
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => root.setVolume((root.muted ? 0 : root.volume) + (e.angleDelta.y > 0 ? 0.05 : -0.05))
        }
    }
}
