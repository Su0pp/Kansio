import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Kansio

// Right-hand details pane: a big preview of the selection plus its details.
// With nothing selected it describes the folder you're in.
Rectangle {
    id: root

    property FileModel fm
    signal openRequested
    signal openWithRequested(var paths)
    signal openInNewTab(string path)
    signal navigateTo(string path)
    signal permissionsRequested(var paths)

    // Selection, debounced so arrowing through files stays smooth.
    property var paths: []
    Connections {
        target: root.fm
        function onSelectionChanged() { debounce.restart() }
        function onPathChanged() { debounce.restart() }
        function onCountChanged() { debounce.restart() }
    }
    onFmChanged: debounce.restart()
    Timer {
        id: debounce
        interval: 90
        onTriggered: root.paths = root.fm ? root.fm.selectedPaths() : []
    }

    readonly property bool folderMode: paths.length === 0
    readonly property bool multi: paths.length > 1
    readonly property var entry: !folderMode && !multi && fm ? fm.get(fm.indexOfPath(paths[0])) : ({})

    FileInfo {
        id: loader
        paths: (root.folderMode ? (root.fm && !root.fm.isTrash && !root.fm.isRecent ? [root.fm.path] : []) : root.paths)
               .filter(p => p && p.length > 0)
    }
    readonly property var info: loader.info
    function reload() { loader.reload() }

    function suffixOf(name) {
        const dot = name ? name.lastIndexOf(".") : -1
        return dot > 0 ? name.substring(dot + 1).toLowerCase() : ""
    }
    readonly property string kind: info.isDir ? (entry.special || "folder")
                                  : Icons.kindOf(false, "", suffixOf(info.name), !!info.executable, info.name)

    function countText() {
        const f = info.files || 0, d = info.folders || 0
        const parts = []
        if (f || !d) parts.push(f + (f === 1 ? " file" : " files"))
        if (d) parts.push(d + (d === 1 ? " folder" : " folders"))
        return parts.join(", ") + (info.shallow ? " directly inside" : "") + (loader.counting ? "…" : "")
    }
    function bytesText(b) {
        if (b === undefined) return ""
        const exact = b >= 1000 ? " (" + Number(b).toLocaleString(Qt.locale("en_GB"), "f", 0) + " bytes)" : ""
        return Fs.formatSize(b) + exact
    }

    // Detail rows: [label, value, (optional) path to open]
    readonly property var rows: {
        const r = []
        if (!info || info.count === undefined) return r
        if (multi) {
            r.push(["Selected", paths.length + " items"])
            r.push(["Contains", countText()])
            if (!info.shallow) r.push(["Total size", Fs.formatSize(info.size || 0) + (loader.counting ? "…" : "")])
            return r
        }
        if (info.isDir) {
            r.push(["Contains", countText()])
            // On a phone or share the size isn't added up (it would read every folder over USB).
            if (!info.shallow) r.push(["Size", Fs.formatSize(info.size || 0) + (loader.counting ? "…" : "")])
        } else {
            r.push(["Size", bytesText(info.size)])
        }
        if (entry.snippet) r.push(["Match", entry.snippet])
        if (info.width) r.push(["Dimensions", info.width + " × " + info.height])
        if (entry.originalPath) {
            r.push(["Deleted", Fs.formatDateLong(entry.deletedAt)])
            r.push(["From", Fs.prettyPath(Fs.parent(entry.originalPath)), Fs.parent(entry.originalPath)])
        }
        if (info.modified) r.push(["Modified", Fs.formatDateLong(info.modified)])
        if (info.created) r.push(["Created", Fs.formatDateLong(info.created)])
        if (!folderMode && !entry.originalPath && info.location)
            r.push(["Location", info.location === Fs.homePath ? "Home" : Fs.prettyPath(info.location), info.location])
        if (info.isLink) r.push(["Links to", info.linkTarget, info.linkTarget])
        if (info.owner) r.push(["Owner", info.owner + " · " + info.ownerAccess])
        if (info.group) r.push(["Group", info.group + " · " + info.groupAccess])
        if (info.otherAccess) r.push(["Others", info.otherAccess])
        if (info.permissions) r.push(["Permissions", info.permissions])
        return r
    }

    color: Theme.surfaceContainerLow
    radius: Theme.radiusXl
    clip: true

    // A rounded card of label/value rows, optionally with a small title.
    component DetailCard: Rectangle {
        id: card
        property string title
        property var rows: []
        width: parent ? parent.width : 0
        height: cardCol.implicitHeight + 16
        radius: Theme.radiusLg
        color: Theme.surfaceContainer
        visible: rows.length > 0

        Column {
            id: cardCol
            x: 14
            y: 8
            width: parent.width - 28

            Text {
                visible: card.title.length > 0
                topPadding: 4
                bottomPadding: 2
                text: card.title.toUpperCase()
                font.family: Theme.font
                font.pixelSize: 10
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
                color: Theme.primary
            }
            Repeater {
                model: card.rows
                delegate: Item {
                    required property var modelData
                    width: cardCol.width
                    height: Math.max(30, val.implicitHeight + 12)
                    Text {
                        id: lbl
                        width: 92
                        anchors.top: parent.top
                        anchors.topMargin: 6
                        text: modelData[0]
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.outline
                    }
                    Text {
                        id: val
                        anchors.left: lbl.right
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: 6
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        text: modelData[1]
                        font.family: modelData[0] === "Permissions" ? Theme.iconFont : Theme.font
                        font.pixelSize: Theme.textSm
                        color: modelData[2] ? Theme.primary : Theme.textColor
                        MouseArea {
                            anchors.fill: parent
                            enabled: !!modelData[2]
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.navigateTo(modelData[2])
                        }
                    }
                }
            }
        }
    }

    // Nothing to describe (Trash root with no selection)
    EmptyState {
        anchors.centerIn: parent
        visible: root.folderMode && root.fm && (root.fm.isTrash || root.fm.isRecent)
        glyph: Icons.info
        title: "Select something"
        subtitle: "Its details show up here"
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !(root.folderMode && root.fm && (root.fm.isTrash || root.fm.isRecent))
        contentHeight: col.implicitHeight + 32
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBarM3 {}
        // Below the content (z -1) so inner scrollers (the text box) get the wheel first.
        WheelScroller { flick: flick; z: -1 }

        Column {
            id: col
            x: 16
            y: 16
            width: flick.width - 32
            spacing: 14

            // ---------------- preview
            Item {
                id: previewBox
                width: parent.width
                height: Math.min(width, 260)
                visible: !textPreview.visible

                // Several items: a little fanned stack
                Repeater {
                    model: root.multi ? Math.min(3, root.paths.length) : 0
                    delegate: FileGlyph {
                        required property int index
                        readonly property var it: root.fm ? root.fm.get(root.fm.indexOfPath(root.paths[index])) : ({})
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: (index - 1) * 26
                        size: Math.min(previewBox.height * 0.62, 150)
                        rotation: (index - 1) * 8
                        z: index === 1 ? 3 : 1
                        kind: Icons.kindOf(!!it.isDir, it.special || "", it.suffix || "", !!it.isExec, it.name || "")
                        filePath: it.filePath || ""
                        modified: it.modified || 0
                        thumbnail: true
                    }
                }

                FileGlyph {
                    id: big
                    visible: !root.multi
                    anchors.centerIn: parent
                    size: Math.min(previewBox.width, previewBox.height)
                    kind: root.kind
                    filePath: root.folderMode || root.info.isDir ? "" : (root.info.path || "")
                    modified: root.info.modified || 0
                    thumbnail: true
                    isLink: !!root.info.isLink
                    // Expressive entrance whenever the selection changes
                    scale: 1
                    onFilePathChanged: pop.restart()
                    SequentialAnimation {
                        id: pop
                        NumberAnimation { target: big; property: "scale"; to: 0.9; duration: 0 }
                        NumberAnimation {
                            target: big; property: "scale"; to: 1
                            duration: Theme.durSpatial
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: Theme.curveSpatial
                        }
                    }
                }
            }

            // Text files: scrollable (wheel, scrollbar, or select and drag)
            Rectangle {
                id: textPreview
                visible: !root.multi && !!root.info.text
                width: parent.width
                height: Math.min(420, textBody.implicitHeight + 24)
                radius: Theme.radiusLg
                color: Theme.bgDark
                clip: true

                Flickable {
                    id: textFlick
                    anchors.fill: parent
                    anchors.margins: 12
                    anchors.rightMargin: 6
                    contentHeight: textBody.implicitHeight + (root.info.textTruncated ? 28 : 0)
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: ScrollBarM3 {}
                    WheelScroller { flick: textFlick; notch: 60; chain: true }

                    TextEdit {
                        id: textBody
                        width: textFlick.width - 10
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        text: root.info.text || ""
                        font.family: Theme.iconFont
                        font.pixelSize: 11
                        color: Theme.fgDark
                        selectionColor: Theme.primaryContainer
                    }
                    Text {
                        visible: !!root.info.textTruncated
                        y: textBody.implicitHeight + 8
                        text: "… the rest is cut off here. Open the file to see everything."
                        font.family: Theme.font
                        font.pixelSize: 11
                        font.italic: true
                        color: Theme.outline
                    }
                }
                // Reset to the top for each new file
                Connections {
                    target: root
                    function onInfoChanged() { textFlick.contentY = 0 }
                }
            }

            // ---------------- title
            Column {
                width: parent.width
                spacing: 8
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    maximumLineCount: 3
                    elide: Text.ElideMiddle
                    text: root.multi ? root.paths.length + " items"
                        : root.folderMode && root.fm ? Fs.displayName(root.fm.path)
                        : (root.entry.name || root.info.name || "")
                    font.family: Theme.font
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: Theme.textColor
                }
                Rectangle {
                    visible: !root.multi && !!root.info.typeName
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, typeText.implicitWidth + 20)
                    height: 24
                    radius: 12
                    color: Theme.secondaryContainer
                    Text {
                        id: typeText
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, parent.width - 20)
                        elide: Text.ElideRight
                        text: root.info.typeName || ""
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: Theme.secondaryContainerText
                    }
                }
            }

            // ---------------- actions
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                visible: !root.folderMode
                M3Button {
                    style: "tonal"
                    height: 36
                    icon: root.info.isDir ? Icons.folderOpen : Icons.openWith
                    text: "Open"
                    onClicked: root.openRequested()
                }
                M3Button {
                    style: "text"
                    height: 36
                    visible: !root.multi && !!root.info.isDir
                    icon: Icons.newTab
                    text: "New tab"
                    onClicked: root.openInNewTab(root.info.path)
                }
                M3Button {
                    style: "text"
                    height: 36
                    visible: !root.info.isDir || root.multi
                    text: "Open with…"
                    onClicked: root.openWithRequested(root.paths)
                }
            }

            // ---------------- media (audio / video)
            Repeater {
                model: !root.multi && root.info.media ? (root.info.media.sections || []) : []
                delegate: DetailCard {
                    required property var modelData
                    title: modelData.title
                    rows: modelData.rows
                }
            }
            Rectangle {
                visible: !root.multi && !!root.info.media && !!root.info.media.missing
                width: parent.width
                height: hint.implicitHeight + 20
                radius: Theme.radiusLg
                color: Theme.surfaceContainer
                Text {
                    id: hint
                    x: 14
                    y: 10
                    width: parent.width - 28
                    wrapMode: Text.Wrap
                    text: "Install ffmpeg to see codecs, sample rate, frame rate and duration here."
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
            }

            // ---------------- what's inside (archives)
            ArchiveCard {
                visible: !root.folderMode && !root.multi && !!root.info.archive
                contents: root.info.archive || ({})
            }

            // ---------------- details
            DetailCard {
                title: root.info.media && root.info.media.sections ? "Details" : ""
                rows: root.rows
            }
            M3Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: (root.multi || root.info.mode !== undefined) && !(root.fm && root.fm.isTrash)
                style: "text"
                height: 34
                icon: Icons.locked
                text: "Permissions…"
                onClicked: root.permissionsRequested(root.folderMode ? [root.info.path] : root.paths)
            }

            // ---------------- checksum (one regular file)
            ChecksumCard {
                visible: !root.folderMode && !root.multi && root.info.isRegular === true
                path: visible ? (root.info.path || "") : ""
            }

            // ---------------- drive space
            Rectangle {
                width: parent.width
                height: 62
                radius: Theme.radiusLg
                color: Theme.surfaceContainer
                visible: !!root.info.volumeTotal && (root.folderMode || !!root.info.isDir)
                Text {
                    id: volIcon
                    x: 14
                    y: 12
                    text: Icons.harddisk
                    font.family: Theme.iconFont
                    font.pixelSize: 16
                    color: Theme.cyan
                }
                Text {
                    anchors.left: volIcon.right
                    anchors.leftMargin: 8
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 12
                    elide: Text.ElideRight
                    text: (root.info.volumeName || "Drive") + " · " + Fs.formatSize(root.info.volumeFree || 0)
                          + " free of " + Fs.formatSize(root.info.volumeTotal || 0)
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textVariant
                }
                Rectangle {
                    x: 14
                    y: 40
                    width: parent.width - 28
                    height: 6
                    radius: 3
                    color: Theme.surfaceContainerHighest
                    Rectangle {
                        readonly property real used: root.info.volumeTotal ? 1 - root.info.volumeFree / root.info.volumeTotal : 0
                        width: Math.max(height, parent.width * used)
                        height: parent.height
                        radius: 3
                        color: used > 0.9 ? Theme.red : Theme.cyan
                    }
                }
            }
        }
    }
}
