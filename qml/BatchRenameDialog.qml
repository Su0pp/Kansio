import QtQuick
import QtQuick.Controls
import Kansio

// Rename several items at once, with a live preview.
Popup {
    id: root

    property var items: []          // [{ path, name, isDir }]
    property var taken: ({})        // other names already in those folders
    property string mode: "replace" // replace | number | case
    property bool matchCase: false
    property bool useRegex: false
    property bool withExtension: false
    property string caseMode: "lower"
    signal renamed(var newPaths)

    function show(list) {
        items = list
        // Names that exist next to the items but aren't being renamed would clash.
        const t = {}
        const own = {}
        for (const it of list) own[it.path] = true
        for (const it of list) {
            const dir = Fs.parent(it.path)
            if (t[dir]) continue
            t[dir] = {}
            for (const n of Fs.listNames(dir))
                if (!own[(dir === "/" ? "" : dir) + "/" + n]) t[dir][n] = true
        }
        taken = t
        findField.text = ""
        replaceField.text = ""
        patternField.text = "File #"
        startField.text = "1"
        open()
        findField.forceActiveFocus()
    }

    function splitExt(name, isDir) {
        if (isDir || withExtension) return [name, ""]
        const lower = name.toLowerCase()
        for (const c of [".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2"])
            if (lower.endsWith(c) && name.length > c.length) return [name.slice(0, -c.length), name.slice(-c.length)]
        const d = name.lastIndexOf(".")
        return d > 0 ? [name.slice(0, d), name.slice(d)] : [name, ""]
    }
    function titleCase(s) { return s.toLowerCase().replace(/(^|[\s_\-.(\[])(\S)/g, (m, a, b) => a + b.toUpperCase()) }

    // [{ path, name, next, changed, problem }]
    readonly property var preview: {
        const out = []
        const seen = {}
        const pad = (patternField.text.match(/#+/) || ["#"])[0].length
        let counter = parseInt(startField.text) || 0
        let rx = null, rxError = ""
        if (mode === "replace" && useRegex && findField.text.length) {
            try { rx = new RegExp(findField.text, matchCase ? "g" : "gi") } catch (e) { rxError = "Invalid pattern" }
        }
        for (const it of items) {
            const [base, ext] = splitExt(it.name, it.isDir)
            let nb = base
            if (mode === "replace" && findField.text.length && !rxError) {
                if (rx) nb = base.replace(rx, replaceField.text)
                else {
                    const f = findField.text
                    const esc = f.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
                    nb = base.replace(new RegExp(esc, matchCase ? "g" : "gi"), () => replaceField.text)
                }
            } else if (mode === "number") {
                const num = String(counter++).padStart(pad, "0")
                nb = patternField.text.replace(/#+/, num).replace(/\*/g, base)
                if (!/#/.test(patternField.text)) nb = patternField.text.replace(/\*/g, base) + " " + num
            } else if (mode === "case") {
                nb = caseMode === "lower" ? base.toLowerCase() : caseMode === "upper" ? base.toUpperCase()
                   : caseMode === "title" ? titleCase(base)
                   : base.charAt(0).toUpperCase() + base.slice(1).toLowerCase()
            }
            const next = nb + ext
            const dir = Fs.parent(it.path)
            let problem = rxError
            if (!problem && !next.trim().length) problem = "Empty name"
            else if (!problem && next.indexOf("/") >= 0) problem = "Contains “/”"
            else if (!problem && taken[dir] && taken[dir][next]) problem = "Already exists"
            const key = dir + "/" + next
            if (!problem && seen[key]) problem = "Duplicate"
            seen[key] = true
            out.push({ path: it.path, name: it.name, next: next, changed: next !== it.name, problem: problem })
        }
        return out
    }
    readonly property int changes: preview.filter(p => p.changed).length
    readonly property int problems: preview.filter(p => p.problem).length

    function apply() {
        if (problems || !changes) return
        const pairs = preview.filter(p => p.changed).map(p => [p.path, p.next])
        const err = FileOps.batchRename(pairs)
        if (err) { errorText.text = err; return }
        renamed(preview.map(p => Fs.parent(p.path) + (Fs.parent(p.path) === "/" ? "" : "/") + p.next))
        close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 48)
    height: Math.min(620, parent.height - 48)
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle { color: Theme.surfaceContainerHigh; radius: Theme.radiusXl }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.92; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    component Field: Rectangle {
        id: fieldBox
        property alias text: input.text
        property alias input: input
        property string placeholder
        height: 44
        radius: Theme.radiusLg
        color: Theme.surfaceContainerHighest
        border.width: 2
        border.color: input.activeFocus ? Theme.primary : "transparent"
        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            verticalAlignment: TextInput.AlignVCenter
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textColor
            selectionColor: Theme.primaryContainer
            selectByMouse: true
            clip: true
            Keys.onReturnPressed: root.apply()
            Keys.onEnterPressed: root.apply()
            Text {
                visible: !input.text.length
                anchors.verticalCenter: parent.verticalCenter
                text: fieldBox.placeholder
                font: input.font
                color: Theme.outline
            }
        }
    }
    component Toggle: Rectangle {
        id: tg
        property string label
        property bool on: false
        signal toggled
        width: tgRow.implicitWidth + 22
        height: 32
        radius: on ? 16 : Theme.radiusSm
        color: on ? Theme.secondaryContainer : tm.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
        border.width: on ? 0 : 1
        border.color: Theme.outlineVariant
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Row {
            id: tgRow
            anchors.centerIn: parent
            spacing: 6
            Text {
                visible: tg.on
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.check
                font.family: Theme.iconFont
                font.pixelSize: 13
                color: Theme.secondaryContainerText
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: tg.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: tg.on ? Theme.secondaryContainerText : Theme.textColor
            }
        }
        MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tg.toggled() }
    }

    contentItem: Item {
        Text {
            id: title
            text: "Rename " + root.items.length + " items"
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }

        // Mode: connected button group
        Rectangle {
            id: modes
            anchors.top: title.bottom
            anchors.topMargin: 14
            width: modeRow.implicitWidth + 6
            height: 40
            radius: 20
            color: Theme.surfaceContainerHighest
            Row {
                id: modeRow
                anchors.centerIn: parent
                spacing: 2
                Repeater {
                    model: [{ id: "replace", label: "Find & replace" }, { id: "number", label: "Number" },
                            { id: "case", label: "Change case" }]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: root.mode === modelData.id
                        width: ml.implicitWidth + 28
                        height: 34
                        radius: on ? 17 : 8
                        color: on ? Theme.primaryContainer : mm.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
                        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                        Text {
                            id: ml
                            anchors.centerIn: parent
                            text: modelData.label
                            font.family: Theme.font
                            font.pixelSize: Theme.textMd
                            font.weight: parent.on ? Font.DemiBold : Font.Normal
                            color: parent.on ? Theme.primaryContainerText : Theme.textVariant
                        }
                        MouseArea { id: mm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.mode = modelData.id }
                    }
                }
            }
        }

        // Mode settings
        Column {
            id: settings
            anchors.top: modes.bottom
            anchors.topMargin: 14
            width: parent.width
            spacing: 10

            Row {
                visible: root.mode === "replace"
                width: parent.width
                spacing: 8
                Field { id: findField; width: (parent.width - 8) / 2; placeholder: "Find" }
                Field { id: replaceField; width: (parent.width - 8) / 2; placeholder: "Replace with" }
            }
            Row {
                visible: root.mode === "number"
                width: parent.width
                spacing: 8
                Field { id: patternField; width: parent.width - 108; placeholder: "Pattern, e.g. Holiday ### or * (#)" }
                Field { id: startField; width: 100; placeholder: "Start at"; input.validator: IntValidator { bottom: 0; top: 999999 } }
            }
            Text {
                visible: root.mode === "number"
                text: "# is the number (### pads to 001), * is the original name"
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.outline
            }
            Row {
                visible: root.mode === "case"
                spacing: 6
                Repeater {
                    model: [{ id: "lower", label: "lowercase" }, { id: "upper", label: "UPPERCASE" },
                            { id: "title", label: "Title Case" }, { id: "sentence", label: "Sentence case" }]
                    delegate: Toggle {
                        required property var modelData
                        label: modelData.label
                        on: root.caseMode === modelData.id
                        onToggled: root.caseMode = modelData.id
                    }
                }
            }
            Row {
                spacing: 6
                Toggle { visible: root.mode === "replace"; label: "Match case"; on: root.matchCase; onToggled: root.matchCase = !root.matchCase }
                Toggle { visible: root.mode === "replace"; label: "Regular expression"; on: root.useRegex; onToggled: root.useRegex = !root.useRegex }
                Toggle { visible: root.mode !== "number"; label: "Include extension"; on: root.withExtension; onToggled: root.withExtension = !root.withExtension }
            }
        }

        // Preview
        Rectangle {
            id: previewBox
            anchors.top: settings.bottom
            anchors.topMargin: 14
            anchors.bottom: footer.top
            anchors.bottomMargin: 12
            width: parent.width
            radius: Theme.radiusLg
            color: Theme.surfaceContainer
            clip: true
            ListView {
                id: plist
                anchors.fill: parent
                anchors.margins: 8
                model: root.preview
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: plist }
                delegate: Item {
                    required property var modelData
                    width: plist.width - 10
                    height: 34
                    Text {
                        id: oldName
                        x: 8
                        width: (parent.width - 60) / 2
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        text: modelData.name
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: modelData.changed ? Theme.textVariant : Theme.outline
                    }
                    Text {
                        id: arrow
                        anchors.left: oldName.right
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: Icons.forward
                        font.family: Theme.iconFont
                        font.pixelSize: 14
                        color: modelData.problem ? Theme.red : modelData.changed ? Theme.primary : Theme.outlineVariant
                    }
                    Text {
                        anchors.left: arrow.right
                        anchors.leftMargin: 8
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        text: modelData.problem ? modelData.next + "  ·  " + modelData.problem : modelData.next
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        font.weight: modelData.changed ? Font.Medium : Font.Normal
                        color: modelData.problem ? Theme.red : modelData.changed ? Theme.textColor : Theme.outline
                    }
                }
            }
        }

        Item {
            id: footer
            anchors.bottom: parent.bottom
            width: parent.width
            height: 40
            Text {
                id: errorText
                anchors.left: parent.left
                anchors.right: buttons.left
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: root.problems ? root.problems + " name" + (root.problems > 1 ? "s need" : " needs") + " fixing"
                    : root.changes + " of " + root.items.length + " will change"
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: root.problems ? Theme.red : Theme.textVariant
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: "Cancel"; onClicked: root.close() }
                M3Button {
                    style: "filled"
                    text: "Rename"
                    enabled: root.changes > 0 && root.problems === 0
                    onClicked: root.apply()
                }
            }
        }
    }
}
