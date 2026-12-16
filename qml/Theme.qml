pragma Singleton
import QtQuick

// Tokyo Night mapped onto Material 3 colour roles, plus the M3 Expressive
// shape scale and motion curves. Swap values here to retheme the whole app.
QtObject {
    // ---- Tokyo Night palette
    readonly property color bgDark:      "#16161e"
    readonly property color bg:          "#1a1b26"
    readonly property color bgHighlight: "#292e42"
    readonly property color terminal:    "#414868"
    readonly property color fg:          "#c0caf5"
    readonly property color fgDark:      "#a9b1d6"
    readonly property color comment:     "#565f89"
    readonly property color dark5:       "#737aa2"
    readonly property color blue:        "#7aa2f7"
    readonly property color cyan:        "#7dcfff"
    readonly property color blue1:       "#2ac3de"
    readonly property color blue7:       "#394b70"
    readonly property color blue0:       "#3d59a1"
    readonly property color magenta:     "#bb9af7"
    readonly property color purple:      "#9d7cd8"
    readonly property color orange:      "#ff9e64"
    readonly property color yellow:      "#e0af68"
    readonly property color green:       "#9ece6a"
    readonly property color teal:        "#1abc9c"
    readonly property color green1:      "#73daca"
    readonly property color red:         "#f7768e"

    // ---- M3 roles
    readonly property color surfaceDim:              bgDark
    readonly property color surface:                 bg
    readonly property color surfaceContainerLow:     "#1d1f2d"
    readonly property color surfaceContainer:        "#212335"
    readonly property color surfaceContainerHigh:    "#272a3d"
    readonly property color surfaceContainerHighest: "#2f3349"
    readonly property color textColor:               fg
    readonly property color textVariant:        fgDark
    readonly property color outline:                 comment
    readonly property color outlineVariant:          "#2f3349"

    readonly property color primary:            blue
    readonly property color primaryText:          bgDark
    readonly property color primaryContainer:   "#2e3d66"
    readonly property color primaryContainerText: "#d5e0ff"
    readonly property color secondary:            magenta
    readonly property color secondaryContainer:   "#3a3157"
    readonly property color secondaryContainerText: "#e6dbff"
    readonly property color tertiary:             cyan
    readonly property color tertiaryContainer:    "#1f4357"
    readonly property color errorColor:              red
    readonly property color errorContainerColor:       "#4a2231"

    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

    // State layers (M3: hover 8%, focus/press 10-12%)
    readonly property real hoverOpacity: 0.08
    readonly property real pressOpacity: 0.12

    // ---- Shape scale (M3 Expressive)
    readonly property int radiusXs:   4
    readonly property int radiusSm:   8
    readonly property int radiusMd:   12
    readonly property int radiusLg:   16
    readonly property int radiusLgx:  20
    readonly property int radiusXl:   28
    readonly property int radiusXlx:  32
    readonly property int radiusXxl:  48

    // ---- Spacing
    readonly property int gap:      8
    readonly property int gapLg:    12
    readonly property int padding:  16

    // ---- Type
    readonly property string font:     "Google Sans"
    readonly property string iconFont: "JetBrainsMono Nerd Font"
    readonly property int textSm:    12
    readonly property int textMd:    13
    readonly property int textLg:    15
    readonly property int textTitle: 22

    // ---- Motion (M3 Expressive spring approximations)
    // fast spatial: small elements moving/resizing, with a little overshoot
    readonly property var curveFastSpatial:    [0.42, 1.67, 0.21, 0.90, 1, 1]
    readonly property int durFastSpatial:      350
    // default spatial: panels, larger shape changes
    readonly property var curveSpatial:        [0.38, 1.21, 0.22, 1.00, 1, 1]
    readonly property int durSpatial:          500
    // effects: colour / opacity, never overshoots
    readonly property var curveEffects:        [0.34, 0.80, 0.34, 1.00, 1, 1]
    readonly property int durEffects:          200
}
