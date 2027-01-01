import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Kansio

// Space: a large preview of the selected file. Arrow keys step through the
// folder, Enter opens, Space/Esc closes. Video and audio play (MediaView.qml): K pauses,
// J / L or Shift+arrows jump, M mutes.
Popup {
    id: root

    property string path: ""
    property int position: 0   // 1-based, for the "3 / 26" counter
    property int total: 0
    signal step(int dx, int dy)
    signal openRequested
    signal openWithRequested(string path)

    function show(p, pos, count) {
        path = p
        position = pos
        total = count
        if (!opened) open()
        keys.forceActiveFocus()
    }

    FileInfo {
        id: loader
        paths: root.opened && root.path ? [root.path] : []
    }
    readonly property var info: loader.info
    readonly property string name: info.name || Fs.fileName(path)
    readonly property string suffix: {
        const d = name.lastIndexOf(".")
        return d > 0 ? name.substring(d + 1).toLowerCase() : ""
    }
    readonly property string kind: info.isDir ? "folder" : Icons.kindOf(false, "", suffix, !!info.executable, name)
    // Only when Qt could read the image's size; broken files fall back to the icon.
    readonly property bool isImage: !info.isDir && (info.mime || "").startsWith("image/") && (info.width || 0) > 0
    readonly property bool hasMedia: !!info.media && !!info.media.sections && info.media.sections.length > 0
    readonly property bool isText: !!info.text
    readonly property bool isArchive: !!info.archive
    readonly property bool isMarkdown: isText && ["md", "markdown", "mdown", "mkd"].indexOf(suffix) >= 0
    // Markdown shows rendered by default; the header button flips to the source.
    property bool showSource: false
    // Archive tree: indexes of folded folders. Big archives start with only the top level open.
    property var folded: ({})
    readonly property var archiveRows: info.archive ? (info.archive.rows || []) : []
    onArchiveRowsChanged: {
        const f = {}
        if (archiveRows.length > 300)
            archiveRows.forEach((r, i) => { if (r.dir && r.depth >= 1) f[i] = true })
        folded = f
    }
    readonly property var shownRows: {
        const out = []
        let hideDeeper = -1
        for (let i = 0; i < archiveRows.length; ++i) {
            const r = archiveRows[i]
            if (hideDeeper >= 0) {
                if (r.depth > hideDeeper) continue
                hideDeeper = -1
            }
            out.push(i)
            if (r.dir && folded[i]) hideDeeper = r.depth
        }
        return out
    }

    // ---------------- playing video and audio
    property bool autoplay: true
    // Set once the details of `path` are in, so stepping from song to song keeps the player.
    property string mediaPath: ""
    readonly property bool mediaActive: mediaLoader.status === Loader.Ready && mediaPath !== ""
    readonly property var media: mediaLoader.item
    function playable(m) {
        return (m.startsWith("video/") || m.startsWith("audio/"))
            && !/midi|mpegurl|scpls|x-ms-asx|x-pn-realaudio-plugin/.test(m)
    }
    onInfoChanged: if (info.path === path) mediaPath = !info.isDir && playable(info.mime || "") ? path : ""
    onPathChanged: if (media) media.stop()
    // Quiet at once, not after the closing animation.
    onAboutToHide: if (media) media.stop()
    onClosed: mediaPath = ""

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent.width * 0.86
    height: parent.height * 0.88
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.72) }
    background: Rectangle {
        color: Theme.surfaceContainer
        radius: Theme.radiusXlx
        border.width: 1
        border.color: Theme.alpha(Theme.fg, 0.06)
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.88; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: 140 }
            NumberAnimation { property: "scale"; to: 0.94; duration: 140 }
        }
    }

    contentItem: Item {
        id: keys
        focus: true
        Keys.onPressed: (e) => {
            if (Shortcuts.matches("quickLook", e.key, e.modifiers)) { e.accepted = true; root.close(); return }
            if (root.mediaActive && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
                const shift = e.modifiers & Qt.ShiftModifier
                e.accepted = true
                switch (e.key) {
                case Qt.Key_K:
                case Qt.Key_P:
                case Qt.Key_MediaTogglePlayPause:
                case Qt.Key_MediaPlay:
                case Qt.Key_MediaPause: if (!e.isAutoRepeat) root.media.toggle(); return
                case Qt.Key_J: root.media.seekBy(-10000); return
                case Qt.Key_L: root.media.seekBy(10000); return
                case Qt.Key_M: if (!e.isAutoRepeat) root.media.toggleMute(); return
                case Qt.Key_Left: if (shift) { root.media.seekBy(-5000); return } break
                case Qt.Key_Right: if (shift) { root.media.seekBy(5000); return } break
                case Qt.Key_Up: if (shift) { root.media.setVolume(root.media.volume + 0.05); return } break
                case Qt.Key_Down: if (shift) { root.media.setVolume(root.media.volume - 0.05); return } break
                }
                e.accepted = false
            }
            switch (e.key) {
            case Qt.Key_Escape: root.close(); break
            case Qt.Key_Left: root.step(-1, 0); break
            case Qt.Key_Right: root.step(1, 0); break
            case Qt.Key_Up: root.step(0, -1); break
            case Qt.Key_Down: root.step(0, 1); break
            case Qt.Key_Return:
            case Qt.Key_Enter: root.close(); root.openRequested(); break
            default: return
            }
            e.accepted = true
        }

        // ---------------- header
        Item {
            id: header
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            height: 44

            FileGlyph {
                id: hIcon
                anchors.verticalCenter: parent.verticalCenter
                size: 36
                kind: root.kind
            }
            Column {
                anchors.left: hIcon.right
                anchors.leftMargin: 12
                anchors.right: actions.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: root.name
                    font.family: Theme.font
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: Theme.textColor
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: {
                        const bits = [root.info.typeName || ""]
                        if (root.info.isDir) bits.push((root.info.files || 0) + " files" + (loader.counting ? "…" : ""))
                        else if (root.info.size !== undefined) bits.push(Fs.formatSize(root.info.size))
                        if (root.info.width) bits.push(root.info.width + " × " + root.info.height)
                        const m = root.info.media
                        if (m && m.sections) for (const sec of m.sections) for (const r of sec.rows)
                            if (r[0] === "Duration" || r[0] === "Frame size") bits.push(r[1])
                        return bits.filter(b => b).join("  ·  ")
                    }
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
            }
            Row {
                id: actions
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.total > 1
                    rightPadding: 8
                    text: root.position + " / " + root.total
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.outline
                }
                IconButton {
                    visible: root.isMarkdown
                    icon: root.showSource ? Icons.eye : Icons.codeTags
                    tip: root.showSource ? "Show formatted" : "Show source"
                    onClicked: root.showSource = !root.showSource
                }
                IconButton { icon: Icons.back; tip: "Previous (←)"; enabled: root.position > 1; onClicked: root.step(-1, 0) }
                IconButton { icon: Icons.forward; tip: "Next (→)"; enabled: root.position < root.total; onClicked: root.step(1, 0) }
                M3Button {
                    anchors.verticalCenter: parent.verticalCenter
                    height: 36
                    style: "tonal"
                    icon: root.info.isDir ? Icons.folderOpen : Icons.openWith
                    text: "Open"
                    onClicked: { root.close(); root.openRequested() }
                }
                IconButton {
                    icon: Icons.fileApp
                    tip: "Open with…"
                    visible: !root.info.isDir
                    onClicked: { root.close(); root.openWithRequested(root.path) }
                }
                IconButton { icon: Icons.close; tip: "Close"; command: "quickLook"; onClicked: root.close() }
            }
        }

        // ---------------- body
        Item {
            id: body
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: header.bottom
            anchors.bottom: parent.bottom
            anchors.margins: 16
            anchors.topMargin: 12

            // Full-resolution image (sharper than any thumbnail)
            Image {
                id: fullImage
                anchors.fill: parent
                visible: root.isImage
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                autoTransform: true
                cache: false
                mipmap: true
                sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
                source: root.isImage && root.path ? "file://" + encodeURI(root.path).replace(/#/g, "%23").replace(/\?/g, "%3F") : ""
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 160 } }
            }

            // Text: the whole preview, scrollable
            Rectangle {
                anchors.fill: parent
                visible: root.isText && !root.isImage
                radius: Theme.radiusLg
                color: Theme.bgDark
                Flickable {
                    id: textFlick
                    anchors.fill: parent
                    anchors.margins: 18
                    anchors.rightMargin: 8
                    contentHeight: qlText.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: ScrollBarM3 {}
                    WheelScroller { flick: textFlick; notch: 80 }
                    TextEdit {
                        id: qlText
                        width: textFlick.width - 14
                        readOnly: true
                        selectByMouse: true
                        readonly property bool rich: root.isMarkdown && !root.showSource
                        wrapMode: rich ? TextEdit.Wrap : TextEdit.WrapAnywhere
                        textFormat: rich ? TextEdit.RichText : TextEdit.PlainText
                        text: rich ? Fs.markdownHtml(root.info.text || "", root.path, Theme.textColor, Theme.primary,
                                                     Theme.surfaceContainerHigh, Theme.textVariant, Math.max(100, width - 8))
                                   : (root.info.text || "")
                        // Pictures are laid over the places the text keeps for them.
                        property var pictures: []
                        function placePictures() {
                            if (rich)
                                Fs.drawWhole(qlText)
                            const now = rich ? Fs.textPictures(textDocument) : []
                            if (JSON.stringify(now) !== JSON.stringify(pictures))
                                pictures = now
                        }
                        onTextChanged: Qt.callLater(placePictures)
                        onWidthChanged: Qt.callLater(placePictures)
                        onContentSizeChanged: Qt.callLater(placePictures)
                        Repeater {
                            model: qlText.pictures
                            Image {
                                required property var modelData
                                x: modelData.x
                                y: modelData.y
                                width: modelData.width
                                height: modelData.height
                                source: modelData.source
                                sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                                asynchronous: true
                            }
                        }
                        font.family: rich ? Theme.font : Theme.iconFont
                        font.pixelSize: rich ? 14 : 13
                        onLinkActivated: link => Qt.openUrlExternally(link)
                        HoverHandler { cursorShape: qlText.hoveredLink ? Qt.PointingHandCursor : Qt.IBeamCursor }
                        color: rich ? Theme.textColor : Theme.fgDark
                        selectionColor: Theme.primaryContainer
                    }
                }
                Connections {
                    target: root
                    function onPathChanged() { textFlick.contentY = 0 }
                }
            }

            // Archives: the whole tree
            Rectangle {
                anchors.fill: parent
                visible: root.isArchive && !root.isText
                radius: Theme.radiusLg
                color: Theme.bgDark
                ArchiveCard {
                    id: archHead
                    x: 12
                    y: 10
                    width: parent.width - 24
                    color: "transparent"
                    listRows: false
                    contents: root.info.archive || ({})
                }
                ListView {
                    id: archList
                    anchors.fill: parent
                    anchors.topMargin: archHead.height + 4
                    anchors.leftMargin: 26
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 10
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.shownRows
                    ScrollBar.vertical: ScrollBarM3 {}
                    WheelScroller { flick: archList; notch: 84 }
                    delegate: ArchiveRow {
                        required property var modelData
                        width: archList.width - 14
                        indent: 20
                        entry: root.archiveRows[modelData] || ({})
                        collapsible: true
                        expanded: !root.folded[modelData]
                        onToggled: {
                            const f = Object.assign({}, root.folded)
                            if (f[modelData]) delete f[modelData]; else f[modelData] = true
                            root.folded = f
                        }
                    }
                    footer: Text {
                        visible: !!root.info.archive && (root.info.archive.rowsCut || root.info.archive.truncated)
                        topPadding: 8
                        text: "Too many to list them all here"
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.outline
                    }
                }
            }

            // Everything else: the biggest thumbnail (video frame, album art, PDF page...)
            // or the file-type icon, next to its media details.
            Item {
                id: stillView
                anchors.fill: parent
                // Above the player's controls, and out of the way of a playing video
                anchors.bottomMargin: root.mediaActive ? root.media.barHeight + 12 : 0
                visible: !root.isImage && !root.isText && !root.isArchive && !(root.mediaActive && root.media.showsVideo)
                readonly property bool sideDetails: root.hasMedia && !(root.mediaActive && (root.info.mime || "").startsWith("video/"))

                FileGlyph {
                    id: bigThumb
                    anchors.verticalCenter: parent.verticalCenter
                    x: stillView.sideDetails ? (parent.width - mediaCol.width - 24 - width) / 2
                                     : (parent.width - width) / 2
                    size: Math.min(parent.height, (stillView.sideDetails ? parent.width - mediaCol.width - 24 : parent.width), 1024)
                    kind: root.kind
                    filePath: root.info.isDir ? "" : root.path
                    modified: root.info.modified || 0
                    thumbnail: true
                }

                Flickable {
                    id: mediaFlick
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: mediaCol.width
                    contentHeight: mediaCol.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    visible: stillView.sideDetails
                    Column {
                        id: mediaCol
                        width: 320
                        spacing: 10
                        Repeater {
                            model: root.info.media && root.info.media.sections ? root.info.media.sections : []
                            delegate: Rectangle {
                                required property var modelData
                                width: mediaCol.width
                                height: secCol.implicitHeight + 16
                                radius: Theme.radiusLg
                                color: Theme.surfaceContainerHigh
                                Column {
                                    id: secCol
                                    x: 14; y: 8
                                    width: parent.width - 28
                                    Text {
                                        text: modelData.title.toUpperCase()
                                        topPadding: 4
                                        bottomPadding: 2
                                        font.family: Theme.font
                                        font.pixelSize: 10
                                        font.weight: Font.DemiBold
                                        font.letterSpacing: 0.6
                                        color: Theme.primary
                                    }
                                    Repeater {
                                        model: modelData.rows
                                        delegate: Item {
                                            required property var modelData
                                            width: secCol.width
                                            height: Math.max(28, v.implicitHeight + 10)
                                            Text {
                                                id: l
                                                width: 100
                                                y: 5
                                                text: modelData[0]
                                                font.family: Theme.font
                                                font.pixelSize: Theme.textSm
                                                color: Theme.outline
                                            }
                                            Text {
                                                id: v
                                                anchors.left: l.right
                                                anchors.right: parent.right
                                                y: 5
                                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                                text: modelData[1]
                                                font.family: Theme.font
                                                font.pixelSize: Theme.textSm
                                                color: Theme.textColor
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Loader {
                id: mediaLoader
                anchors.fill: parent
                active: root.visible && root.mediaPath !== ""
                source: active ? "MediaView.qml" : ""
                onLoaded: {
                    item.autoplay = Qt.binding(() => root.autoplay && !Fs.isSlow(root.mediaPath))
                    item.audioOnly = Qt.binding(() => (root.info.mime || "").startsWith("audio/")
                                                      || (!!root.info.media && root.info.media.isVideo === false))
                    item.knownDuration = Qt.binding(() => root.info.media ? root.info.media.durationMs || 0 : 0)
                    item.colorFix = Qt.binding(() => root.info.media ? root.info.media.colorFix : undefined)
                    item.path = Qt.binding(() => root.mediaPath)
                }
            }
        }
    }
}
