import QtQuick
import Kansio
import QtQuick.Controls

ApplicationWindow {
    id: win

    required property string startPath

    // QSettings hands values back as strings after a restart.
    function boolSetting(key, def) { return String(Fs.setting(key, def)) === "true" }
    function intSetting(key, def) { return Number(Fs.setting(key, def)) }

    width: intSetting("window/width", 1180)
    height: intSetting("window/height", 740)
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    color: Theme.surfaceDim
    title: Fs.fileName(fileModel.path) + " — Kansio"
    font.family: Theme.font

    property string viewMode: String(Fs.setting("view/mode", "grid"))
    onViewModeChanged: Fs.setSetting("view/mode", viewMode)

    // Grid icon / thumbnail size: Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0
    readonly property var iconSizes: [48, 64, 80, 96, 128, 160, 200, 256]
    property int iconSize: intSetting("view/iconSize", 64)
    onIconSizeChanged: Fs.setSetting("view/iconSize", iconSize)
    function zoom(steps) {
        if (steps === 0) { iconSize = 64; return }
        let i = iconSizes.indexOf(iconSize)
        if (i < 0) i = 1
        iconSize = iconSizes[Math.max(0, Math.min(iconSizes.length - 1, i + steps))]
        if (viewMode !== "grid") viewMode = "grid"
    }
    property bool thumbnails: boolSetting("view/thumbnails", true)
    onThumbnailsChanged: Fs.setSetting("view/thumbnails", thumbnails)

    onClosing: {
        Fs.setSetting("window/width", width)
        Fs.setSetting("window/height", height)
    }

    FileModel {
        id: fileModel
        showHidden: win.boolSetting("view/showHidden", false)
        sortKey: win.intSetting("view/sortKey", 0)
        sortAscending: win.boolSetting("view/sortAscending", true)
        filter: search.text

        onShowHiddenChanged: Fs.setSetting("view/showHidden", showHidden)
        onSortKeyChanged: Fs.setSetting("view/sortKey", sortKey)
        onSortAscendingChanged: Fs.setSetting("view/sortAscending", sortAscending)

        onPathChanged: {
            if (search.open) search.dismiss()
        }
        onFolderLoaded: {
            const v = viewLoader.item
            if (!v) return
            v.currentIndex = -1
            v.keyboardNav = false
            v.toTop()
            if (!pathBar.editing && !search.open) v.forceActiveFocus()
        }
        onRevealIndex: (i) => {
            const v = viewLoader.item
            if (!v) return
            v.currentIndex = i
            Qt.callLater(() => v.positionViewAtIndex(i, GridView.Center))
        }

        Component.onCompleted: navigate(win.startPath)
    }

    // ------------------------------------------------------------ file actions

    function selection() { return fileModel.selectedPaths() }
    function joinPath(dir, name) { return dir === "/" ? "/" + name : dir + "/" + name }

    function copySelection(cut) {
        if (cut && fileModel.isTrash) return // restore instead
        const paths = selection()
        if (!paths.length) return
        FileOps.setClipboard(paths, cut)
        snackbar.show((cut ? "Cut " : "Copied ") + (paths.length === 1 ? "“" + Fs.fileName(paths[0]) + "”"
                                                                     : paths.length + " items"), false, false)
    }
    function pasteInto(dir) {
        if (fileModel.isTrash) return
        if (FileOps.canPaste) FileOps.paste(dir)
    }
    function restoreSelection() {
        const paths = selection()
        if (paths.length) FileOps.restore(paths)
    }
    function emptyTrash() {
        if (sidebar.trashCount === 0 && fileModel.count === 0) return
        confirmDialog.ask("Empty the Trash?",
                          "Everything in the Trash is deleted for good. This can't be undone.",
                          "Empty Trash", () => FileOps.emptyTrash())
    }
    function trashSelection() {
        if (fileModel.isTrash) { deleteSelection(); return }
        const paths = selection()
        if (paths.length) FileOps.trash(paths)
    }
    function deleteSelection() {
        const paths = selection()
        if (!paths.length) return
        const what = paths.length === 1 ? "“" + Fs.fileName(paths[0]) + "”" : paths.length + " items"
        confirmDialog.ask("Permanently delete " + what + "?",
                          "This skips the Trash and can't be undone.",
                          "Delete", () => FileOps.deletePermanently(paths))
    }
    function newFolder() {
        if (fileModel.isTrash) return
        const p = FileOps.createFolder(fileModel.path)
        if (p) fileModel.selectWhenReady([p], true)
    }
    function renameSelection() {
        if (fileModel.isTrash) return
        const v = viewLoader.item
        const i = fileModel.firstSelectedIndex()
        if (v && i >= 0) v.startRename(i)
    }

    function handleDrop(urls, dest) {
        const list = []
        for (let i = 0; i < urls.length; ++i) list.push(urls[i].toString())
        FileOps.drop(list, dest, Fs.keyboardModifiers())
    }

    // ------------------------------------------------------------ drives

    property string pendingDriveOpen: ""
    function openDrive(id) {
        const d = Drives.get(id)
        if (d.mounted) { fileModel.navigate(d.mountPoint); return }
        pendingDriveOpen = id
        Drives.mount(id) // locked drives ask for a passphrase first
    }
    // Step out of a drive before unmounting it, or it stays busy.
    function leaveDrive(id) {
        const mp = Drives.get(id).mountPoint
        if (mp && (fileModel.path === mp || fileModel.path.startsWith(mp + "/")))
            fileModel.navigate(Fs.homePath)
    }
    function unmountDrive(id) { leaveDrive(id); Drives.unmount(id) }
    function ejectDrive(id) { leaveDrive(id); Drives.eject(id) }
    function openDriveMenu(id, x, y) {
        const d = Drives.get(id)
        const items = [
            { label: d.locked ? "Unlock and open" : "Open", icon: d.locked ? Icons.locked : Icons.folderOpen,
              action: () => openDrive(id) },
        ]
        if (d.mounted) {
            items.push({ label: "Open in terminal", icon: Icons.terminal, action: () => FileOps.openTerminal(d.mountPoint) })
            items.push({ separator: true })
            items.push({ label: "Unmount", icon: Icons.eject, action: () => unmountDrive(id) })
        } else if (!d.locked) {
            items.push({ separator: true })
            items.push({ label: "Mount", icon: Icons.harddisk, action: () => Drives.mount(id) })
        }
        if (d.canEject)
            items.push({ label: "Safely remove", icon: Icons.eject, action: () => ejectDrive(id) })
        if (d.device)
            items.push({ separator: true }, { label: "Copy device path (" + d.device + ")", icon: Icons.link,
                                              action: () => Fs.copyText(d.device) })
        contextMenu.openAt(x, y, items)
    }
    Connections {
        target: Drives
        function onMounted(id, mountPoint) {
            if (win.pendingDriveOpen === id && mountPoint) {
                win.pendingDriveOpen = ""
                fileModel.navigate(mountPoint)
            }
        }
        function onPasswordNeeded(id, name, retry) { passwordDialog.ask(id, name, retry) }
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }

    function openContextMenu(index, x, y) {
        const p = Qt.point(x, y)
        if (fileModel.isTrash) {
            if (index < 0) {
                fileModel.clearSelection()
                contextMenu.openAt(p.x, p.y, [
                    { label: "Empty Trash", icon: Icons.deleteForever, danger: true,
                      enabled: fileModel.count > 0, action: emptyTrash },
                    { separator: true },
                    { label: "Select all", icon: Icons.selectAll, shortcut: "Ctrl+A", action: () => fileModel.selectAll() }
                ])
                return
            }
            const n = selection().length
            contextMenu.openAt(p.x, p.y, [
                { label: n === 1 ? "Restore" : "Restore " + n + " items", icon: Icons.undo, action: restoreSelection },
                { label: "Copy", icon: Icons.copy, shortcut: "Ctrl+C", action: () => copySelection(false) },
                { separator: true },
                { label: "Delete permanently", icon: Icons.deleteForever, shortcut: "Delete", danger: true,
                  action: deleteSelection }
            ])
            return
        }
        if (index < 0) {
            fileModel.clearSelection()
            contextMenu.openAt(p.x, p.y, [
                { label: "New folder", icon: Icons.newFolder, shortcut: "Ctrl+Shift+N", action: newFolder },
                { label: "Paste", icon: Icons.paste, shortcut: "Ctrl+V", enabled: FileOps.canPaste,
                  action: () => pasteInto(fileModel.path) },
                { separator: true },
                { label: "Open in terminal", icon: Icons.terminal, action: () => FileOps.openTerminal(fileModel.path) },
                { label: "Copy folder path", icon: Icons.link, action: () => Fs.copyText(fileModel.path) },
                { separator: true },
                { label: "Select all", icon: Icons.selectAll, shortcut: "Ctrl+A", action: () => fileModel.selectAll() },
                { label: win.thumbnails ? "Hide thumbnails" : "Show thumbnails", icon: Icons.fileImage,
                  action: () => win.thumbnails = !win.thumbnails },
                { label: fileModel.showHidden ? "Hide hidden files" : "Show hidden files",
                  icon: fileModel.showHidden ? Icons.eyeOff : Icons.eye, shortcut: "Ctrl+H",
                  action: () => fileModel.showHidden = !fileModel.showHidden },
                { separator: true },
                { label: FileOps.canUndo ? FileOps.undoLabel : "Undo", icon: Icons.undo, shortcut: "Ctrl+Z",
                  enabled: FileOps.canUndo, action: () => FileOps.undo() }
            ])
            return
        }
        const paths = selection()
        const it = fileModel.get(index)
        const single = paths.length === 1
        const singleDir = single && it.isDir
        // "Open with <default app>" for files; folders open in Kansio.
        const def = !singleDir ? Apps.defaultFor(it.filePath) : ({})
        contextMenu.openAt(p.x, p.y, [
            { label: singleDir ? "Open" : def.name ? "Open with " + def.name
                                         : single ? "Open" : "Open " + paths.length + " items",
              icon: singleDir ? Icons.folderOpen : Icons.openWith, shortcut: "Enter",
              action: () => fileModel.activateSelection() },
            { label: "Open with…", icon: Icons.fileApp, action: () => openWithDialog.show(paths) },
            { label: "Open in terminal", icon: Icons.terminal, enabled: singleDir,
              action: () => FileOps.openTerminal(it.filePath) },
            { separator: true },
            { label: "Cut", icon: Icons.cut, shortcut: "Ctrl+X", action: () => copySelection(true) },
            { label: "Copy", icon: Icons.copy, shortcut: "Ctrl+C", action: () => copySelection(false) },
            { label: "Paste into folder", icon: Icons.paste, enabled: singleDir && FileOps.canPaste,
              action: () => pasteInto(it.filePath) },
            { separator: true },
            { label: "Rename", icon: Icons.rename, shortcut: "F2", enabled: single, action: renameSelection },
            { label: single ? "Copy path" : "Copy paths", icon: Icons.link,
              action: () => Fs.copyText(paths.join("\n")) },
            { separator: true },
            { label: "Move to Trash", icon: Icons.trash, shortcut: "Delete", action: trashSelection },
            { label: "Delete permanently", icon: Icons.deleteForever, shortcut: "Shift+Del", danger: true,
              action: deleteSelection }
        ])
    }

    Connections {
        target: FileOps
        function onConflict(id, info) { conflictDialog.ask(id, info) }
        function onMessage(text, undoable, isError) { snackbar.show(text, undoable, isError) }
        function onClipboardChanged() { fileModel.setCutPaths(FileOps.cutPaths) }
        // An undo makes the snackbar's own Undo stale.
        function onUndoChanged() { if (snackbar.undoable) snackbar.hide() }
        function onJobDone(id, kind, dest, created) {
            sidebar.refreshTrash()
            // Select what just arrived in the folder you're looking at.
            if (kind !== "trash" && kind !== "delete" && kind !== "restore" && dest === fileModel.path && created.length)
                fileModel.selectWhenReady(created, false)
        }
    }
    Connections {
        target: Apps
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }
    Component.onCompleted: fileModel.setCutPaths(FileOps.cutPaths)

    // ------------------------------------------------------------ keyboard

    property string typeAhead: ""
    Timer { id: typeAheadReset; interval: 900; onTriggered: win.typeAhead = "" }

    function handleKey(event) {
        const v = viewLoader.item
        const ctrl = event.modifiers & Qt.ControlModifier
        const alt = event.modifiers & Qt.AltModifier

        if (alt) {
            if (event.key === Qt.Key_Left) fileModel.back()
            else if (event.key === Qt.Key_Right) fileModel.forward()
            else if (event.key === Qt.Key_Up) fileModel.up()
            else if (event.key === Qt.Key_Home) fileModel.navigate(Fs.homePath)
            else return
            event.accepted = true
            return
        }
        const shift = event.modifiers & Qt.ShiftModifier
        if (ctrl && shift && event.key === Qt.Key_N) { newFolder(); event.accepted = true; return }
        if (ctrl && !shift) {
            let handled = true
            switch (event.key) {
            case Qt.Key_C: copySelection(false); break
            case Qt.Key_X: copySelection(true); break
            case Qt.Key_V: pasteInto(fileModel.path); break
            case Qt.Key_Z: FileOps.undo(); break
            default: handled = false
            }
            if (handled) { event.accepted = true; return }
        }
        switch (event.key) {
        case Qt.Key_F2:
            renameSelection()
            event.accepted = true
            return
        case Qt.Key_Delete:
            if (shift || fileModel.isTrash) deleteSelection(); else trashSelection()
            event.accepted = true
            return
        case Qt.Key_Menu: {
            const i = v.currentIndex >= 0 ? v.currentIndex : fileModel.firstSelectedIndex()
            const item = i >= 0 ? v.itemAtIndex(i) : null
            if (item) {
                if (!fileModel.isSelected(i)) fileModel.select(i, FileModel.Replace)
                const p = item.mapToItem(null, item.width / 2, item.height / 2)
                openContextMenu(i, p.x, p.y)
            } else {
                openContextMenu(-1, v.width / 2, v.height / 3)
            }
            event.accepted = true
            return
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            fileModel.activateSelection()
            event.accepted = true
            return
        case Qt.Key_Backspace:
            fileModel.up()
            event.accepted = true
            return
        case Qt.Key_Escape:
            if (search.text.length) search.dismiss()
            else fileModel.clearSelection()
            event.accepted = true
            return
        case Qt.Key_A:
            if (ctrl) { fileModel.selectAll(); event.accepted = true; return }
            break
        }
        // Type-ahead: jump to the first entry starting with what you type.
        if (!ctrl && event.text.length === 1 && event.text.trim().length === 1 && v) {
            win.typeAhead += event.text
            typeAheadReset.restart()
            const from = win.typeAhead.length === 1 ? v.currentIndex + 1 : Math.max(0, v.currentIndex)
            const i = fileModel.indexOfPrefix(win.typeAhead, from)
            if (i >= 0) v.moveTo(i, null)
            event.accepted = true
        }
    }

    Shortcut { sequence: "Ctrl+L"; onActivated: pathBar.edit() }
    Shortcut { sequence: "Ctrl+F"; onActivated: search.activate() }
    Shortcut { sequence: "Ctrl+H"; onActivated: fileModel.showHidden = !fileModel.showHidden }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: fileModel.refresh() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.viewMode = "grid" }
    Shortcut { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: win.zoom(1) }
    Shortcut { sequence: "Ctrl+-"; onActivated: win.zoom(-1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: win.zoom(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.viewMode = "list" }
    Shortcut { sequence: "Alt+Left"; onActivated: fileModel.back() }
    Shortcut { sequence: "Alt+Right"; onActivated: fileModel.forward() }
    Shortcut { sequence: "Alt+Up"; onActivated: fileModel.up() }
    Shortcut { sequence: "Alt+Home"; onActivated: fileModel.navigate(Fs.homePath) }
    Shortcut { sequences: ["Ctrl+W", "Ctrl+Q"]; onActivated: win.close() }

    // Mouse back / forward buttons anywhere in the window.
    MouseArea {
        anchors.fill: parent
        z: 100
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onClicked: (m) => m.button === Qt.BackButton ? fileModel.back() : fileModel.forward()
    }

    // ------------------------------------------------------------ layout

    Sidebar {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 236
        currentPath: fileModel.path
        onNavigateTo: (p) => fileModel.navigate(p)
        onDropOn: (urls, p) => win.handleDrop(urls, p)
        onDriveClicked: (id) => win.openDrive(id)
        onDriveEject: (id) => {
            const d = Drives.get(id)
            if (d.canEject) win.ejectDrive(id); else win.unmountDrive(id)
        }
        onDriveMenu: (id, x, y) => win.openDriveMenu(id, x, y)
    }

    Rectangle {
        id: panel
        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 8
        anchors.leftMargin: 0
        radius: Theme.radiusXl
        color: Theme.surface

        // ---- toolbar
        Item {
            id: toolbar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 10
            height: 44

            Row {
                id: nav
                parent: sidebar.headerSlot
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                IconButton { icon: Icons.back; tip: "Back (Alt+←)"; enabled: fileModel.canGoBack; onClicked: fileModel.back() }
                IconButton { icon: Icons.forward; tip: "Forward (Alt+→)"; enabled: fileModel.canGoForward; onClicked: fileModel.forward() }
                IconButton { icon: Icons.up; tip: "Parent folder (Alt+↑)"; enabled: fileModel.canGoUp; onClicked: fileModel.up() }
            }

            PathBar {
                id: pathBar
                anchors.left: parent.left
                anchors.right: search.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                path: fileModel.path
                onNavigateTo: (p) => fileModel.navigate(p)
                onDropOn: (urls, p) => win.handleDrop(urls, p)
                onEditFinished: if (viewLoader.item) viewLoader.item.forceActiveFocus()
            }

            SearchPill {
                id: search
                anchors.right: tools.left
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                onDone: if (viewLoader.item) viewLoader.item.forceActiveFocus()
            }

            Row {
                id: tools
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                // Connected button group: the selected segment rounds out fully.
                Rectangle {
                    width: seg.implicitWidth + 8
                    height: 44
                    radius: height / 2
                    color: Theme.surfaceContainerHigh
                    Row {
                        id: seg
                        anchors.centerIn: parent
                        spacing: 2
                        IconButton {
                            size: 36; iconSize: 18
                            icon: Icons.grid; tip: "Grid (Ctrl+1)"
                            checked: win.viewMode === "grid"
                            onClicked: win.viewMode = "grid"
                        }
                        IconButton {
                            size: 36; iconSize: 18
                            icon: Icons.list; tip: "List (Ctrl+2)"
                            checked: win.viewMode === "list"
                            onClicked: win.viewMode = "list"
                        }
                    }
                }

                IconButton {
                    icon: fileModel.showHidden ? Icons.eye : Icons.eyeOff
                    tip: fileModel.showHidden ? "Hide hidden files (Ctrl+H)" : "Show hidden files (Ctrl+H)"
                    checked: fileModel.showHidden
                    onClicked: fileModel.showHidden = !fileModel.showHidden
                }
                IconButton {
                    id: sortButton
                    icon: fileModel.sortAscending ? Icons.sortAsc : Icons.sortDesc
                    tip: "Sort"
                    checked: sortMenu.visible
                    onClicked: sortMenu.visible ? sortMenu.close() : sortMenu.open()

                    SortMenu {
                        id: sortMenu
                        y: sortButton.height + 6
                        x: sortButton.width - width
                        sortKey: fileModel.sortKey
                        ascending: fileModel.sortAscending
                        onSortKeyPicked: (k) => fileModel.sortKey = k
                        onAscendingPicked: (a) => fileModel.sortAscending = a
                    }
                }
            }
        }

        // ---- content
        Item {
            id: content
            anchors.top: toolbar.bottom
            anchors.topMargin: 8
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            clip: true

            // Trash header: what this place is + Empty Trash
            Item {
                id: trashBanner
                visible: fileModel.isTrash
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 12
                anchors.rightMargin: 14
                height: visible ? 52 : 0
                Rectangle {
                    anchors.fill: parent
                    anchors.bottomMargin: 8
                    radius: Theme.radiusLg
                    color: Theme.surfaceContainerLow
                    Text {
                        id: tIcon
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: Icons.trash
                        font.family: Theme.iconFont
                        font.pixelSize: 18
                        color: Theme.red
                    }
                    Text {
                        anchors.left: tIcon.right
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Restore items with right-click, or Ctrl+Z right after deleting"
                        font.family: Theme.font
                        font.pixelSize: Theme.textSm
                        color: Theme.textVariant
                    }
                    M3Button {
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        height: 36
                        style: "text"
                        textStyleColor: Theme.red
                        icon: Icons.deleteForever
                        text: "Empty Trash"
                        enabled: fileModel.count > 0
                        onClicked: win.emptyTrash()
                    }
                }
            }

            Loader {
                id: viewLoader
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.top: trashBanner.bottom
                sourceComponent: win.viewMode === "list" ? listComp : gridComp
                onLoaded: item.forceActiveFocus()
            }

            Component {
                id: gridComp
                FileGridView {
                    fm: fileModel
                    iconSize: win.iconSize
                    thumbnails: win.thumbnails
                    onZoomRequested: (st) => win.zoom(st)
                    onKeyFallback: (e) => win.handleKey(e)
                    onBackgroundClicked: fileModel.clearSelection()
                    onContextMenuRequested: (i, x, y) => win.openContextMenu(i, x, y)
                    onRenameError: (msg) => snackbar.show(msg, false, true)
                    onDropRequested: (urls, dest) => win.handleDrop(urls, dest)
                }
            }
            Component {
                id: listComp
                FileListView {
                    fm: fileModel
                    thumbnails: win.thumbnails
                    onZoomRequested: (st) => win.zoom(st)
                    onKeyFallback: (e) => win.handleKey(e)
                    onBackgroundClicked: fileModel.clearSelection()
                    onContextMenuRequested: (i, x, y) => win.openContextMenu(i, x, y)
                    onRenameError: (msg) => snackbar.show(msg, false, true)
                    onDropRequested: (urls, dest) => win.handleDrop(urls, dest)
                }
            }

            EmptyState {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -30
                visible: !fileModel.loading && fileModel.count === 0
                glyph: fileModel.error.length ? Icons.locked
                     : fileModel.isTrash && !fileModel.filter.length ? Icons.trash
                     : fileModel.filter.length ? Icons.noResults
                     : Icons.emptyFolder
                accent: fileModel.error.length ? Theme.red : Theme.blue
                title: fileModel.error.length ? "Can't open this folder"
                     : fileModel.filter.length ? "No matches"
                     : fileModel.isTrash ? "The Trash is empty"
                     : fileModel.totalCount > 0 ? "Only hidden files here"
                     : "This folder is empty"
                subtitle: fileModel.error.length ? fileModel.error
                        : fileModel.filter.length ? "Nothing here matches “" + fileModel.filter + "”"
                        : fileModel.totalCount > 0 ? "Press Ctrl+H to show them"
                        : ""
            }
        }

        StatusPill {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 14
            model: fileModel
        }

        JobsPanel {
            id: jobsPanel
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 14
        }

        Snackbar {
            id: snackbar
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            // Sit above the progress cards when any are showing.
            anchors.bottomMargin: jobsPanel.height > 0 ? jobsPanel.height + 22 : 14
            Behavior on anchors.bottomMargin {
                NumberAnimation {
                    duration: Theme.durSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveSpatial
                }
            }
            width: implicitWidth
        }
    }

    PasswordDialog {
        id: passwordDialog
        onAccepted: (id, pass) => { win.pendingDriveOpen = id; Drives.unlock(id, pass) }
    }
    OpenWithDialog {
        id: openWithDialog
        onClosed: if (viewLoader.item) viewLoader.item.forceActiveFocus()
    }
    ContextMenu {
        id: contextMenu
        onClosed: if (viewLoader.item && !viewLoader.item.renamingPath) viewLoader.item.forceActiveFocus()
    }
    ConflictDialog {
        id: conflictDialog
        onClosed: if (viewLoader.item) viewLoader.item.forceActiveFocus()
    }
    ConfirmDialog {
        id: confirmDialog
        onClosed: if (viewLoader.item) viewLoader.item.forceActiveFocus()
    }
}
