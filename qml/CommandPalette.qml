import QtQuick
import QtQuick.Controls
import Kansio

// Command palette (Ctrl+Shift+P or Ctrl+K): one box for every action, every place, and
// every file in the folder you're in. Fuzzy matching, so "nwtb" finds "New tab".
// Typing a path ("/etc", "~/Music") goes there; a server address connects to it.
Popup {
    id: root

    // Set by the window: () => [{ id, label, icon, shortcut, keywords, run }]
    property var commandSource: function () { return [] }
    // () => [{ kind, label, detail, icon, path | uri | index, isDir }]
    property var placeSource: function () { return [] }
    property var fileNames: []          // names in the current folder, in view order
    property var commands: []
    property var places: []
    property var results: []
    property int current: 0
    property var recent: []

    signal runCommand(var cmd)
    signal goTo(string path)
    signal connectTo(string uri)
    signal revealIndex(int index, bool open)

    function show() {
        commands = commandSource()
        places = placeSource()
        fileNames = []
        try { recent = JSON.parse(String(Fs.setting("palette/recent", "[]"))) } catch (e) { recent = [] }
        field.text = ""
        update()
        open()
        field.forceActiveFocus()
    }
    function remember(id) {
        const r = [id].concat(recent.filter(x => x !== id)).slice(0, 8)
        recent = r
        Fs.setSetting("palette/recent", JSON.stringify(r))
    }

    // ---------------------------------------------------------------- matching

    function isWordStart(t, i) {
        if (i === 0) return true
        const p = t[i - 1], c = t[i]
        return p === " " || p === "-" || p === "_" || p === "." || p === "/" || p === "("
            || (p === p.toLowerCase() && c !== c.toLowerCase())   // camelCase
    }
    // Score one token against text, or null. Returns {score, hits: [indexes]}.
    function matchToken(tok, text) {
        const t = text.toLowerCase()
        const at = t.indexOf(tok)
        if (at >= 0) {
            // Prefer a match at a word start over the first one.
            let best = at
            for (let i = at; i >= 0 && i < t.length; i = t.indexOf(tok, i + 1)) {
                if (isWordStart(text, i)) { best = i; break }
            }
            const hits = []
            for (let k = 0; k < tok.length; ++k) hits.push(best + k)
            return { score: 100 + tok.length * 10 + (best === 0 ? 60 : isWordStart(text, best) ? 35 : 0) - best,
                     hits: hits }
        }
        // In order, not together: word starts and runs count most.
        let score = 0, ti = 0, prev = -2
        const hits = []
        for (let k = 0; k < tok.length; ++k) {
            const ch = tok[k]
            let found = -1
            // Look for a word start first, then any position.
            for (let i = ti; i < t.length; ++i) {
                if (t[i] === ch && isWordStart(text, i)) { found = i; break }
            }
            if (found < 0) found = t.indexOf(ch, ti)
            if (found < 0) return null
            score += 2 + (found === prev + 1 ? 6 : 0) + (isWordStart(text, found) ? 10 : 0)
            hits.push(found)
            prev = found
            ti = found + 1
        }
        return { score: score - (hits[hits.length - 1] - hits[0]) * 0.5, hits: hits }
    }
    // Every word of the query has to match (in the label, or for the score only, the keywords).
    function match(query, label, keywords) {
        const toks = query.toLowerCase().split(/\s+/).filter(x => x.length)
        let score = 0
        let hits = []
        for (const tok of toks) {
            const m = matchToken(tok, label)
            if (m) { score += m.score; hits = hits.concat(m.hits); continue }
            if (keywords && keywords.toLowerCase().indexOf(tok) >= 0) { score += 40; continue }
            return null
        }
        return { score: score - label.length * 0.2, hits: hits }
    }
    function highlight(label, hits) {
        const set = {}
        for (const h of hits || []) set[h] = true
        const esc = c => c === "<" ? "&lt;" : c === ">" ? "&gt;" : c === "&" ? "&amp;" : c
        let out = "", on = false
        for (let i = 0; i < label.length; ++i) {
            if (set[i] && !on) { out += "<font color=\"" + Theme.primary + "\"><b>"; on = true }
            if (!set[i] && on) { out += "</b></font>"; on = false }
            out += esc(label[i])
        }
        return on ? out + "</b></font>" : out
    }

    function expandPath(q) {
        if (q === "~" || q.startsWith("~/")) return Fs.homePath + q.substring(1)
        return q
    }

    function update() {
        const q = field.text.trim()
        let out = []
        if (!q.length) {
            // Recently used first, then everything else, as they come.
            const byId = {}
            for (const c of commands) byId[c.id] = c
            for (const id of recent) if (byId[id]) out.push({ type: "command", item: byId[id], hits: [], recent: true })
            for (const c of commands) if (recent.indexOf(c.id) < 0) out.push({ type: "command", item: c, hits: [] })
            results = out
            current = 0
            return
        }
        // A path or an address
        if (/^[a-z][a-z0-9+.-]*:\/\//i.test(q) && !/^file:/i.test(q)) {
            out.push({ type: "connect", item: { label: "Connect to " + q, icon: Icons.lanConnect, uri: q }, hits: [], score: 1e6 })
        } else if (q.startsWith("/") || q.startsWith("~")) {
            // A folder by its path, and the folders it could be leading to.
            const p = expandPath(q)
            let rank = 1e6
            if (Fs.isDir(p)) out.push({ type: "go", item: { label: "Go to " + p, icon: Icons.folderOpen, path: p }, hits: [], score: rank-- })
            for (const d of Fs.completeDir(p, 8))
                out.push({ type: "go", item: { label: d, icon: Icons.folder, path: d }, hits: [], score: rank-- })
        }
        for (const c of commands) {
            const m = match(q, c.label, c.keywords || "")
            if (m) out.push({ type: "command", item: c, hits: m.hits, score: m.score + 30 + (recent.indexOf(c.id) >= 0 ? 25 : 0) })
        }
        for (const p of places) {
            const m = match(q, p.label, p.detail || "")
            if (m) out.push({ type: "place", item: p, hits: m.hits, score: m.score + 10 })
        }
        // Files and folders here; read once per opening, only when there's something to match.
        if (!fileNames.length && root.fileSource) fileNames = root.fileSource()
        let fileHits = []
        for (let i = 0; i < fileNames.length; ++i) {
            const m = match(q, fileNames[i], "")
            if (m) fileHits.push({ type: "file", index: i, name: fileNames[i], hits: m.hits, score: m.score })
        }
        fileHits.sort((a, b) => b.score - a.score)
        fileHits = fileHits.slice(0, 40)
        // Folder or file, for the icon (only for those shown)
        for (const f of fileHits) f.isDir = root.fileInfo ? !!root.fileInfo(f.index).isDir : false
        out = out.concat(fileHits)
        out.sort((a, b) => b.score - a.score)
        results = out.slice(0, 60)
        current = 0
    }
    property var fileSource: null       // () => names
    property var fileInfo: null         // (index) => { isDir, … }

    function activate(i, modifier) {
        const r = results[i]
        if (!r) return
        close()
        Qt.callLater(() => {
            if (r.type === "command") { remember(r.item.id); root.runCommand(r.item) }
            else if (r.type === "go") root.goTo(r.item.path)
            else if (r.type === "connect") root.connectTo(r.item.uri)
            else if (r.type === "place") {
                if (r.item.uri) root.connectTo(r.item.uri)
                else root.goTo(r.item.path)
            }
            else if (r.type === "file") root.revealIndex(r.index, modifier)
        })
    }

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: 64
    width: Math.min(680, parent.width - 48)
    height: Math.min(contentCol.implicitHeight + 16, parent.height - 96)
    modal: true
    focus: true
    padding: 8
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.45) }
    background: Rectangle {
        color: Theme.surfaceContainerHigh
        radius: Theme.radiusXl
        border.width: 1
        border.color: Theme.alpha(Theme.outline, 0.25)
    }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "y"; from: 44; to: 64
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }

    contentItem: Column {
        id: contentCol
        spacing: 6

        Rectangle {
            width: parent.width
            height: 52
            radius: Theme.radiusLg
            color: Theme.surfaceContainerHighest
            Text {
                id: searchIcon
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.search
                font.family: Theme.iconFont
                font.pixelSize: 20
                color: Theme.primary
            }
            TextInput {
                id: field
                anchors.left: searchIcon.right
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                font.family: Theme.font
                font.pixelSize: Theme.textLg
                color: Theme.textColor
                selectionColor: Theme.primaryContainer
                selectByMouse: true
                clip: true
                onTextChanged: root.update()
                Keys.onUpPressed: root.current = Math.max(0, root.current - 1)
                Keys.onDownPressed: root.current = Math.min(root.results.length - 1, root.current + 1)
                Keys.onPressed: (e) => {
                    if (Shortcuts.matches("palette", e.key, e.modifiers)) { root.close(); e.accepted = true }
                    else if (e.key === Qt.Key_PageDown) { root.current = Math.min(root.results.length - 1, root.current + 8); e.accepted = true }
                    else if (e.key === Qt.Key_PageUp) { root.current = Math.max(0, root.current - 8); e.accepted = true }
                    else if (e.key === Qt.Key_Tab) {
                        // On a folder path: complete it into the box, like a shell.
                        const r = root.results[root.current]
                        if (r && r.type === "go") field.text = r.item.path === "/" ? "/" : r.item.path + "/"
                        else root.current = Math.min(root.results.length - 1, root.current + 1)
                        e.accepted = true
                    }
                    else if (e.key === Qt.Key_Backtab) { root.current = Math.max(0, root.current - 1); e.accepted = true }
                    else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                        root.activate(root.current, !!(e.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)))
                        e.accepted = true
                    }
                }
                Text {
                    visible: !field.text.length
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Type a command, a place or a file name"
                    font: field.font
                    color: Theme.outline
                }
            }
        }

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, 9 * 46)
            visible: root.results.length > 0
            clip: true
            model: root.results
            currentIndex: root.current
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            ScrollBar.vertical: ScrollBarM3 {}
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property var r: modelData
                readonly property bool isCurrent: index === root.current
                readonly property bool firstOfRest: r.type === "command" && !r.recent && index > 0
                                                    && root.results[index - 1].recent === true
                width: list.width - 6
                height: 46
                radius: Theme.radiusLg
                color: isCurrent ? Theme.secondaryContainer : rowMouse.containsMouse ? Theme.surfaceContainerHighest : "transparent"

                // A thin line between "recently used" and the rest
                Rectangle {
                    visible: row.firstOfRest
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width - 24
                    height: 1
                    color: Theme.alpha(Theme.outline, 0.25)
                }

                Rectangle {
                    id: iconBox
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32
                    radius: 11
                    color: row.isCurrent ? Theme.alpha(Theme.primary, 0.18) : Theme.surfaceContainer
                    Text {
                        anchors.centerIn: parent
                        text: row.r.type === "file" && row.r.isDir ? Icons.folder
                              : row.r.type === "file"
                              ? Icons.glyph(Icons.kindOf(false, "", (row.r.name.lastIndexOf(".") > 0 ? row.r.name.substring(row.r.name.lastIndexOf(".") + 1).toLowerCase() : ""), false, row.r.name))
                              : (row.r.item.icon || Icons.chevron)
                        font.family: Theme.iconFont
                        font.pixelSize: 17
                        color: row.r.type === "file" && row.r.isDir ? Theme.primary
                               : row.r.type === "file"
                               ? Icons.color(Icons.kindOf(false, "", (row.r.name.lastIndexOf(".") > 0 ? row.r.name.substring(row.r.name.lastIndexOf(".") + 1).toLowerCase() : ""), false, row.r.name))
                               : row.isCurrent ? Theme.primary : Theme.textVariant
                    }
                }
                Column {
                    anchors.left: iconBox.right
                    anchors.leftMargin: 12
                    anchors.right: rightSide.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        textFormat: Text.StyledText
                        text: root.highlight(row.r.type === "file" ? row.r.name : row.r.item.label, row.r.hits)
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        color: row.isCurrent ? Theme.secondaryContainerText : Theme.textColor
                    }
                    Text {
                        visible: text.length > 0
                        width: parent.width
                        elide: Text.ElideMiddle
                        text: row.r.type === "place" ? (row.r.item.detail || "")
                            : row.r.type === "file" ? (row.r.isDir ? "Folder here" : "File here")
                            : ""
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.textVariant
                    }
                }
                Row {
                    id: rightSide
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text {
                        visible: row.r.recent === true
                        anchors.verticalCenter: parent.verticalCenter
                        text: "recent"
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.outline
                    }
                    Text {
                        visible: row.r.type === "place"
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.r.type === "place" ? row.r.item.kind : ""
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.outline
                    }
                    Rectangle {
                        visible: row.r.type === "command" && !!row.r.item.shortcut
                        anchors.verticalCenter: parent.verticalCenter
                        width: keyText.implicitWidth + 14
                        height: 22
                        radius: 7
                        color: Theme.surfaceContainer
                        border.width: 1
                        border.color: Theme.alpha(Theme.outline, 0.3)
                        Text {
                            id: keyText
                            anchors.centerIn: parent
                            text: row.r.type === "command" ? (row.r.item.shortcut || "") : ""
                            font.family: Theme.font
                            font.pixelSize: 11
                            color: Theme.textVariant
                        }
                    }
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (m) => root.activate(row.index, !!(m.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)))
                }
            }
        }

        Text {
            visible: root.results.length === 0
            width: parent.width
            topPadding: 6
            bottomPadding: 10
            horizontalAlignment: Text.AlignHCenter
            text: "Nothing matches “" + field.text.trim() + "”"
            font.family: Theme.font
            font.pixelSize: Theme.textSm
            color: Theme.textVariant
        }

        // Keys
        Row {
            x: 10
            spacing: 16
            bottomPadding: 4
            Repeater {
                model: [["↑↓", "move"], ["↵", "run · go · show"], ["Shift+↵", "open a file"], ["Esc", "close"]]
                delegate: Row {
                    required property var modelData
                    spacing: 5
                    Text {
                        text: modelData[0]
                        font.family: Theme.font
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: Theme.textVariant
                    }
                    Text {
                        text: modelData[1]
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.outline
                    }
                }
            }
        }
    }
}
