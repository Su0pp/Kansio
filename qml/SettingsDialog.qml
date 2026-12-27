import QtQuick
import QtQuick.Controls
import Kansio

// Settings (Ctrl+,): colours, how folders look, and what the window keeps between runs.
// Everything applies at once and is remembered; there is no Save button.
Popup {
    id: root

    // Main window: the settings live there as properties.
    required property var app
    // An action to edit, or null for a new one
    signal editAction(var action)
    signal shortcutsRequested

    function show() { Actions.reload(); open(); body.forceActiveFocus(); flick.contentY = 0 }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 48)
    height: Math.min(body.implicitHeight + 48, parent.height - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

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

    // ---- building blocks

    component SectionLabel: Text {
        topPadding: 10
        bottomPadding: 2
        leftPadding: 4
        font.family: Theme.font
        font.pixelSize: Theme.textSm
        font.weight: Font.DemiBold
        font.letterSpacing: 0.6
        font.capitalization: Font.AllUppercase
        color: Theme.primary
    }

    // One row: icon, title, a line under it, and a control on the right.
    component Row_: Item {
        id: row
        property string icon
        property string title
        property string subtitle
        property bool first: false
        property bool last: false
        default property alias control: slot.data
        signal clicked
        width: parent ? parent.width : 0
        height: Math.max(64, texts.implicitHeight + 24)
        readonly property color fill: rowMouse.containsMouse ? Qt.tint(Theme.surfaceContainer, Theme.alpha(Theme.fg, 0.04))
                                                              : Theme.surfaceContainer
        // Connected group: big corners at the ends of a group, small ones where rows meet.
        // (Drawn as two rectangles so it works without per-corner radii.)
        Rectangle {
            anchors.fill: parent
            radius: row.first || row.last ? Theme.radiusLgx : Theme.radiusXs
            color: row.fill
        }
        Rectangle {
            visible: row.first !== row.last
            anchors.left: parent.left
            anchors.right: parent.right
            height: parent.height / 2
            y: row.first ? parent.height / 2 : 0
            radius: Theme.radiusXs
            color: row.fill
        }
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: row.clicked()
        }
        Rectangle {
            id: iconBox
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36; radius: 18
            color: Theme.alpha(Theme.primary, 0.14)
            Text {
                anchors.centerIn: parent
                text: row.icon
                font.family: Theme.iconFont
                font.pixelSize: 18
                color: Theme.primary
            }
        }
        Column {
            id: texts
            anchors.left: iconBox.right
            anchors.leftMargin: 14
            anchors.right: slot.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width
                text: row.title
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: Theme.textMd + 1
                color: Theme.textColor
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: row.subtitle
                wrapMode: Text.Wrap
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.textVariant
            }
        }
        Item {
            id: slot
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
    }

    // M3 switch: the thumb grows when on and shows a tick.
    component Switch_: Item {
        id: sw
        property bool checked
        signal toggled
        width: 52; height: 32
        Rectangle {
            anchors.fill: parent
            radius: 16
            color: sw.checked ? Theme.primary : Theme.surfaceContainerHighest
            border.width: sw.checked ? 0 : 2
            border.color: Theme.outline
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        }
        Rectangle {
            id: thumb
            property real d: swMouse.pressed ? 28 : sw.checked ? 24 : 16
            width: d; height: d; radius: d / 2
            anchors.verticalCenter: parent.verticalCenter
            x: sw.checked ? sw.width - 4 - d : 8 - (d - 16) / 2
            color: sw.checked ? Theme.primaryText : Theme.outline
            Behavior on x { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Behavior on d { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Text {
                anchors.centerIn: parent
                visible: sw.checked
                text: Icons.check
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: Theme.primary
            }
        }
        MouseArea { id: swMouse; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sw.toggled() }
    }

    // Connected button group; the chosen one gets the pill shape and a tick.
    component Segmented: Row {
        id: seg
        property var options: []   // [{ id, label }]
        property var value
        property color restColor: Theme.surfaceContainerHigh
        signal picked(var id)
        spacing: 2
        Repeater {
            model: seg.options
            delegate: Rectangle {
                required property var modelData
                required property int index
                readonly property bool on: seg.value === modelData.id
                width: segText.implicitWidth + (on ? 40 : 28)
                height: 36
                radius: on ? 18 : 8
                Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial } }
                color: on ? Theme.secondaryContainer : segMouse.containsMouse ? Theme.surfaceContainerHighest : seg.restColor
                Behavior on width { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        visible: parent.parent.on
                        anchors.verticalCenter: parent.verticalCenter
                        text: Icons.check
                        font.family: Theme.iconFont
                        font.pixelSize: 13
                        color: Theme.secondaryContainerText
                    }
                    Text {
                        id: segText
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: parent.parent.on ? Theme.secondaryContainerText : Theme.textColor
                    }
                }
                MouseArea {
                    id: segMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: seg.picked(modelData.id)
                }
            }
        }
    }

    // ---- content

    contentItem: Item {
        id: body
        implicitHeight: header.height + flick.contentHeight + 8
        focus: true
        Keys.onPressed: (e) => { if (Shortcuts.matches("settings", e.key, e.modifiers)) { root.close(); e.accepted = true } }

        Item {
            id: header
            width: parent.width
            height: 72
            Text {
                x: 28
                anchors.verticalCenter: parent.verticalCenter
                text: "Settings"
                font.family: Theme.font
                font.pixelSize: Theme.textTitle
                color: Theme.textColor
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                icon: Icons.close
                tip: "Close (Esc)"
                onClicked: root.close()
            }
        }

        Flickable {
            id: flick
            anchors.top: header.bottom
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            width: parent.width
            contentHeight: col.implicitHeight + 16
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBarM3 {}

            Column {
                id: col
                x: 20
                width: parent.width - 40
                spacing: 2

                SectionLabel { text: "Appearance" }
                Row_ {
                    first: true
                    icon: Icons.palette
                    title: "Colours"
                    subtitle: root.app.colorMode !== "wallpaper" ? "Tokyo Night"
                            : ColorScheme.busy ? "Reading the wallpaper…"
                            : ColorScheme.fromWallpaper ? "From the wallpaper" + (ColorScheme.wallpaper.length ? ": " + Fs.fileName(ColorScheme.wallpaper) : "")
                            : "No shell-new or hyprpaper wallpaper found, so Tokyo Night"
                    Row {
                        spacing: 10
                        Rectangle {
                            visible: root.app.colorMode === "wallpaper" && ColorScheme.fromWallpaper
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20; height: 20; radius: 10
                            color: ColorScheme.source
                            border.width: 2
                            border.color: Theme.outlineVariant
                        }
                        Segmented {
                            options: [{ id: "wallpaper", label: "Wallpaper" }, { id: "tokyonight", label: "Tokyo Night" }]
                            value: root.app.colorMode
                            onPicked: (id) => root.app.colorMode = id
                        }
                    }
                }
                Row_ {
                    icon: Icons.grid
                    title: "Layout"
                    subtitle: root.app.perFolderView ? "For folders without a view of their own" : [Shortcuts.labels.grid, Shortcuts.labels.listView].filter(k => k).join(" / ")
                    Segmented {
                        options: [{ id: "grid", label: "Grid" }, { id: "list", label: "List" }]
                        value: root.app.viewMode
                        onPicked: (id) => root.app.viewMode = id
                    }
                }
                Row_ {
                    icon: Icons.zoomIn
                    title: "Icon size"
                    subtitle: root.app.iconSize + " px · Ctrl+wheel in the grid"
                    Row {
                        spacing: 2
                        IconButton {
                            size: 36; iconSize: 18
                            icon: Icons.minus
                            tip: "Smaller"; command: "zoomOut"
                            enabled: root.app.iconSize > root.app.iconSizes[0]
                            onClicked: root.app.iconSize = root.app.steppedSize(root.app.iconSize, -1)
                        }
                        IconButton {
                            size: 36; iconSize: 18
                            icon: Icons.plus
                            tip: "Bigger"; command: "zoomIn"
                            enabled: root.app.iconSize < root.app.iconSizes[root.app.iconSizes.length - 1]
                            onClicked: root.app.iconSize = root.app.steppedSize(root.app.iconSize, 1)
                        }
                    }
                }
                Row_ {
                    icon: Icons.bookmark
                    title: "Remember each folder's view"
                    subtitle: "Layout, icon size and sorting you change in a folder stay with that folder"
                    onClicked: root.app.perFolderView = !root.app.perFolderView
                    Switch_ { checked: root.app.perFolderView; onToggled: root.app.perFolderView = !checked }
                }
                Row_ {
                    last: true
                    icon: Icons.fileImage
                    title: "Thumbnails"
                    subtitle: "Pictures, videos, album art and documents show what's in them"
                    onClicked: root.app.thumbnails = !root.app.thumbnails
                    Switch_ { checked: root.app.thumbnails; onToggled: root.app.thumbnails = !checked }
                }

                SectionLabel { text: "Files" }
                Row_ {
                    first: true
                    icon: Icons.eye
                    title: "Show hidden files"
                    subtitle: "Names starting with a dot" + (Shortcuts.labels.hidden ? " · " + Shortcuts.labels.hidden : "")
                    onClicked: root.app.showHidden = !root.app.showHidden
                    Switch_ { checked: root.app.showHidden; onToggled: root.app.showHidden = !checked }
                }
                Row_ {
                    icon: Icons.branch
                    title: "Git status"
                    subtitle: Fs.hasProgram("git") ? "In folders kept in git: the branch at the bottom, and marks on files that changed"
                                                    : "Needs git, which isn't installed"
                    onClicked: root.app.gitStatus = !root.app.gitStatus
                    Switch_ { checked: root.app.gitStatus; onToggled: root.app.gitStatus = !checked }
                }
                Row_ {
                    icon: Icons.search
                    title: "Search in"
                    subtitle: "Where a new search starts"
                    Segmented {
                        options: [{ id: "folder", label: "This folder" }, { id: "tree", label: "Subfolders too" }]
                        value: root.app.searchDefaultScope
                        onPicked: (id) => root.app.searchDefaultScope = id
                    }
                }
                Row_ {
                    icon: root.app.sortAscending ? Icons.sortAsc : Icons.sortDesc
                    title: "Sort by"
                    subtitle: root.app.sortAscending ? "Ascending" : "Descending"
                    Row {
                        spacing: 6
                        Segmented {
                            options: [{ id: 0, label: "Name" }, { id: 1, label: "Size" }, { id: 2, label: "Date" }, { id: 3, label: "Type" }]
                            value: root.app.sortKey
                            onPicked: (id) => root.app.sortKey = id
                        }
                        IconButton {
                            size: 36; iconSize: 18
                            icon: root.app.sortAscending ? Icons.sortAsc : Icons.sortDesc
                            tip: root.app.sortAscending ? "Ascending" : "Descending"
                            onClicked: root.app.sortAscending = !root.app.sortAscending
                        }
                    }
                }
                Row_ {
                    last: true
                    icon: Icons.selectAll
                    title: "Group by"
                    subtitle: "With headings such as Today, Last week or Images"
                    Segmented {
                        options: [{ id: 0, label: "Nothing" }, { id: 1, label: "Date" }, { id: 2, label: "Type" }]
                        value: root.app.groupBy
                        onPicked: (id) => root.app.groupBy = id
                    }
                }

                SectionLabel { text: "Copying and moving" }
                Row_ {
                    first: true
                    icon: Icons.clock
                    title: "One at a time on the same drive"
                    subtitle: "Big copies wait for each other instead of slowing each other down. Small ones never wait"
                    onClicked: root.app.queueJobs = !root.app.queueJobs
                    Switch_ { checked: root.app.queueJobs; onToggled: root.app.queueJobs = !checked }
                }
                Row_ {
                    last: true
                    icon: Icons.shieldCheck
                    title: "Check copies"
                    subtitle: "Reads every copied file back from the drive and compares it with the original. Takes about twice as long, except for instant copies, which share the original's data"
                    onClicked: root.app.verifyCopies = !root.app.verifyCopies
                    Switch_ { checked: root.app.verifyCopies; onToggled: root.app.verifyCopies = !checked }
                }

                SectionLabel { text: "Trash" }
                Row_ {
                    first: true
                    last: true
                    icon: Icons.deleteForever
                    title: "Delete old things"
                    subtitle: "For good, once they've been in the Trash for this long"
                    Segmented {
                        value: root.app.trashDays
                        options: [{ id: 0, label: "Off" }, { id: 7, label: "7 days" }, { id: 30, label: "30 days" }, { id: 90, label: "90 days" }]
                        onPicked: (v) => { if (v !== root.app.trashDays) root.app.setTrashDays(v) }
                    }
                }

                SectionLabel { text: "Quick Look" }
                Row_ {
                    first: true
                    last: true
                    icon: Icons.play
                    title: "Play right away"
                    subtitle: "Start videos and songs when Quick Look opens on them. Off: press K or the play button"
                    onClicked: root.app.autoplay = !root.app.autoplay
                    Switch_ { checked: root.app.autoplay; onToggled: root.app.autoplay = !checked }
                }

                SectionLabel { text: "Keyboard" }
                Row_ {
                    first: true
                    last: true
                    icon: Icons.keyboard
                    title: "Keyboard shortcuts"
                    subtitle: "See and change the keys of every command"
                    onClicked: root.shortcutsRequested()
                    IconButton { size: 36; iconSize: 18; icon: Icons.chevron; tip: "Open"; onClicked: root.shortcutsRequested() }
                }

                SectionLabel { text: "Custom actions" }
                Repeater {
                    model: Actions.list
                    delegate: Row_ {
                        id: actionRow
                        required property var modelData
                        required property int index
                        first: index === 0
                        icon: Icons[modelData.icon] || Icons.flash
                        title: modelData.name
                        subtitle: (modelData.shortcut ? Shortcuts.pretty(modelData.shortcut) + " · " : "") + modelData.command
                        onClicked: root.editAction(modelData)
                        Row {
                            IconButton {
                                visible: actionRow.index > 0
                                size: 36; iconSize: 18
                                icon: Icons.up
                                tip: "Move up"
                                onClicked: Actions.moveUp(actionRow.modelData.id)
                            }
                            IconButton {
                                size: 36; iconSize: 18
                                icon: Icons.pencil
                                tip: "Edit"
                                onClicked: root.editAction(actionRow.modelData)
                            }
                            IconButton {
                                size: 36; iconSize: 18
                                icon: Icons.trash
                                tip: "Remove"
                                onClicked: Actions.remove(actionRow.modelData.id)
                            }
                        }
                    }
                }
                Row_ {
                    first: Actions.list.length === 0
                    last: true
                    icon: Icons.plus
                    title: "Add an action"
                    subtitle: "Your own commands in the right-click menu and the command palette, with a key of their own if you like"
                    onClicked: root.editAction(null)
                }

                SectionLabel { text: "Other apps" }
                Row_ {
                    first: true
                    icon: Icons.folderOpen
                    title: "“Show in folder” opens Kansio"
                    subtitle: "When a browser, chat app or anything else asks to show a file in its folder"
                    property bool on: false
                    function set(v) {
                        if (Fs.setShowsInFolder(v)) on = v
                    }
                    Component.onCompleted: on = Fs.showsInFolder()
                    id: showRow
                    onClicked: set(!on)
                    Switch_ { checked: showRow.on; onToggled: showRow.set(!showRow.on) }
                }
                Row_ {
                    last: true
                    icon: Icons.history
                    title: "Recent files"
                    subtitle: "A page in the sidebar, sharing its list with GTK apps. Off also stops Kansio from adding to it"
                    onClicked: root.app.recentFiles = !root.app.recentFiles
                    Switch_ { checked: root.app.recentFiles; onToggled: root.app.recentFiles = !checked }
                }

                SectionLabel { text: "Window" }
                Row_ {
                    first: true
                    icon: Icons.sidebarLeft
                    title: "Sidebar"
                    subtitle: Shortcuts.labels.sidebar
                    onClicked: root.app.sidebarOpen = !root.app.sidebarOpen
                    Switch_ { checked: root.app.sidebarOpen; onToggled: root.app.sidebarOpen = !checked }
                }
                Row_ {
                    icon: Icons.sidePanel
                    title: "Details pane"
                    subtitle: Shortcuts.labels.details
                    onClicked: root.app.previewOpen = !root.app.previewOpen
                    Switch_ { checked: root.app.previewOpen; onToggled: root.app.previewOpen = !checked }
                }
                Row_ {
                    icon: Icons.memory
                    title: "Draw without the GPU"
                    subtitle: "Uses much less memory (the graphics driver's share), scrolling and animations may be a bit less smooth. Applies the next time Kansio starts"
                    onClicked: root.app.softwareRendering = !root.app.softwareRendering
                    Switch_ { checked: root.app.softwareRendering; onToggled: root.app.softwareRendering = !checked }
                }
                Row_ {
                    last: true
                    icon: Icons.newTab
                    title: "Reopen last tabs"
                    subtitle: "Start with the tabs (and split views) you had open, unless a folder is given"
                    onClicked: root.app.reopenTabs = !root.app.reopenTabs
                    Switch_ { checked: root.app.reopenTabs; onToggled: root.app.reopenTabs = !checked }
                }
            }
        }
    }
}
