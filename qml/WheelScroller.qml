import QtQuick
import Kansio

// Replaces Flickable's built-in wheel handling: mouse-wheel notches glide by a
// fixed distance, touchpads scroll 1:1 (scaled by the speed setting).
// Passes clicks and hover straight through (acceptedButtons: NoButton).
MouseArea {
    id: root

    required property Flickable flick
    // Pixels per wheel notch, before the speed multiplier.
    property real notch: 120
    property real speed: Number(Fs.setting("scroll/speed", 1.5))
    // Hand the wheel to whatever is underneath once this view can't scroll further
    // in that direction (scroll chaining, e.g. text box -> details pane).
    property bool chain: false

    parent: flick
    x: 0
    y: 0
    width: flick.width
    height: flick.height
    z: 1000
    acceptedButtons: Qt.NoButton

    property real target: 0
    property real zoomAccum: 0

    function maxY() {
        return Math.max(flick.originY - flick.topMargin,
                        flick.originY + flick.contentHeight + flick.bottomMargin - flick.height)
    }
    function minY() { return flick.originY - flick.topMargin }

    signal zoom(int steps)

    onWheel: (wheel) => {
        if (Fs.debugWheel)
            console.log("wheel angle", wheel.angleDelta.y, "pixel", wheel.pixelDelta.y)
        if (wheel.modifiers & Qt.ControlModifier) {
            // Ctrl+wheel zooms the icons instead of scrolling.
            zoomAccum += wheel.angleDelta.y
            if (Math.abs(zoomAccum) >= 120) {
                root.zoom(zoomAccum > 0 ? 1 : -1)
                zoomAccum = 0
            }
            wheel.accepted = true
            return
        }
        const base = glide.running ? target : flick.contentY
        if (chain) {
            const dy = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y
            const atTop = base <= minY() + 0.5, atBottom = base >= maxY() - 0.5
            if ((dy > 0 && atTop) || (dy < 0 && atBottom)) { wheel.accepted = false; return }
        }
        // Wayland sends a pixelDelta for ordinary mouse wheels too, so only treat it as a
        // touchpad when the angle isn't whole wheel notches (multiples of 120).
        const notchy = wheel.angleDelta.y !== 0 && wheel.angleDelta.y % 120 === 0
        if (wheel.pixelDelta.y !== 0 && !notchy) {
            // Touchpad / high-res: follow the fingers directly.
            glide.stop()
            flick.contentY = Math.max(minY(), Math.min(maxY(), flick.contentY - wheel.pixelDelta.y * speed))
        } else if (wheel.angleDelta.y !== 0) {
            target = Math.max(minY(), Math.min(maxY(), base - wheel.angleDelta.y / 120 * notch * speed))
            glide.to = target
            glide.restart()
        }
        wheel.accepted = true
    }

    NumberAnimation {
        id: glide
        target: root.flick
        property: "contentY"
        duration: 220
        easing.type: Easing.OutCubic
    }
}
