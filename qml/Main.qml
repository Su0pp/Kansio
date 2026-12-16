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
    title: Fs.displayName(fileModel.path) + " — Kansio"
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
        saveSession()
        Fs.setSetting("window/width", width)
        Fs.setSetting("window/height", height)
    }

    // ------------------------------------------------------------ shared view options

    property bool showHidden: boolSetting("view/showHidden", false)
    onShowHiddenChanged: Fs.setSetting("view/showHidden", showHidden)
    property int sortKey: intSetting("view/sortKey", 0)
    onSortKeyChanged: Fs.setSetting("view/sortKey", sortKey)
    property bool sortAscending: boolSetting("view/sortAscending", true)
    onSortAscendingChanged: Fs.setSetting("view/sortAscending", sortAscending)
    property bool previewOpen: boolSetting("view/preview", false)
    onPreviewOpenChanged: Fs.setSetting("view/preview", previewOpen)
    property int previewWidth: intSetting("view/previewWidth", 320)

    // ------------------------------------------------------------ tabs

    required property bool restoreSession
    ListModel { id: tabsModel }
    property int currentIndex: 0
    property var tabItems: []
    property var currentTab: null
    // Everything below works on the current tab's model and view.
    readonly property FileModel fileModel: currentTab ? currentTab.model : placeholderModel
    readonly property Item currentView: currentTab ? currentTab.view : null
    FileModel { id: placeholderModel }
    property var closedTabs: []

    function syncTabs() {
        const a = []
        for (let i = 0; i < tabRepeater.count; ++i) a.push(tabRepeater.itemAt(i))
        tabItems = a
        currentTab = a[Math.max(0, Math.min(currentIndex, a.length - 1))] || null
    }
    function focusView() {
        Qt.callLater(() => { if (win.currentView && !pathBar.editing) win.currentView.forceActiveFocus() })
    }
    onCurrentIndexChanged: {
        syncTabs()
        if (search.open) search.dismiss()
        focusView()
        saveSession()
    }
    function openTab(path, activate) {
        const i = Math.min(currentIndex + 1, tabsModel.count)
        tabsModel.insert(i, { initialPath: path })
        if (activate) currentIndex = i
        else syncTabs()
        saveSession()
    }
    function closeTab(i) {
        if (tabsModel.count <= 1) { win.close(); return }
        closedTabs.push({ path: tabItems[i].model.path, index: i })
        const wasCurrent = i === currentIndex
        tabsModel.remove(i)
        if (currentIndex >= tabsModel.count) currentIndex = tabsModel.count - 1
        else if (i < currentIndex) currentIndex--
        syncTabs()
        if (wasCurrent) focusView()
        saveSession()
    }
    function reopenTab() {
        if (!closedTabs.length) return
        const t = closedTabs.pop()
        const i = Math.min(t.index, tabsModel.count)
        tabsModel.insert(i, { initialPath: t.path }) // back where it was
        currentIndex = i
        syncTabs()
        saveSession()
    }
    function cycleTab(step) {
        if (tabsModel.count > 1) currentIndex = (currentIndex + step + tabsModel.count) % tabsModel.count
    }
    function saveSession() {
        if (!tabItems.length) return
        Fs.setSetting("session/tabs", JSON.stringify(tabItems.map(t => t.model.path)))
        Fs.setSetting("session/current", currentIndex)
    }
    function restoreTabs() {
        let paths = []
        if (win.restoreSession && boolSetting("session/restoreTabs", true)) {
            try { paths = JSON.parse(String(Fs.setting("session/tabs", "[]"))) } catch (e) { paths = [] }
            paths = paths.filter(p => typeof p === "string" && Fs.isDir(p))
        }
        if (!paths.length) paths = [win.startPath]
        for (const p of paths) tabsModel.append({ initialPath: p })
        const cur = Math.max(0, Math.min(intSetting("session/current", 0), paths.length - 1))
        if (cur !== currentIndex) currentIndex = cur
        syncTabs()
        focusView()
    }
    Connections {
        target: win.fileModel
        function onPathChanged() {
            if (search.open) search.dismiss()
            win.saveSession()
        }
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
        const v = win.currentView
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

    // ------------------------------------------------------------ search

    // Plain typing filters the current folder. Subfolders, contents or any filter
    // switches to a real search (results stream in from the background).
    property string searchScope: String(Fs.setting("search/scope", "folder"))
    onSearchScopeChanged: { Fs.setSetting("search/scope", searchScope); searchDebounce.restart() }
    property bool searchContents: false
    property string searchKind: ""
    property double searchMinSize: 0
    property int searchDays: 0
    onSearchContentsChanged: searchDebounce.restart()
    onSearchKindChanged: searchDebounce.restart()
    onSearchMinSizeChanged: searchDebounce.restart()
    onSearchDaysChanged: searchDebounce.restart()
    readonly property bool searchFiltered: searchContents || searchKind !== "" || searchMinSize > 0 || searchDays > 0
    readonly property bool deepSearch: search.open && !fileModel.isTrash && (searchScope === "tree" || searchFiltered)

    Timer {
        id: searchDebounce
        interval: 280
        onTriggered: win.runSearch()
    }
    function runSearch() {
        const q = search.text.trim()
        if (deepSearch && (q.length > 0 || searchFiltered)) {
            fileModel.search({
                query: q,
                contents: searchContents,
                kind: searchKind,
                minSize: searchMinSize,
                maxAgeDays: searchDays,
                recursive: searchScope === "tree"
            })
        } else if (fileModel.isSearch) {
            fileModel.endSearch()
        }
    }
    function resetSearchFilters() {
        searchContents = false
        searchKind = ""
        searchMinSize = 0
        searchDays = 0
    }

    // ------------------------------------------------------------ quick look

    function openQuickLook() {
        const v = win.currentView
        let i = fileModel.firstSelectedIndex()
        if (v && v.currentIndex >= 0 && fileModel.isSelected(v.currentIndex)) i = v.currentIndex
        if (i < 0 && fileModel.count > 0) { i = 0; if (v) v.moveTo(0, null) }
        if (i < 0) return
        quickLook.show(fileModel.get(i).filePath, i + 1, fileModel.count)
    }
    function quickLookStep(dx, dy) {
        const v = win.currentView
        if (!v) return
        const cur = v.currentIndex >= 0 ? v.currentIndex : fileModel.firstSelectedIndex()
        const cols = win.viewMode === "grid" && v.columns ? v.columns : 1
        const next = Math.max(0, Math.min(fileModel.count - 1, cur + dx + dy * cols))
        if (next === cur) return
        v.moveTo(next, null)
        quickLook.show(fileModel.get(next).filePath, next + 1, fileModel.count)
    }

    // ------------------------------------------------------------ bookmarks

    function toggleBookmark(path) {
        if (Fs.isBookmarked(path)) {
            Fs.removeBookmark(path)
            snackbar.show("Removed “" + Fs.displayName(path) + "” from bookmarks", false, false)
        } else if (Fs.addBookmark(path)) {
            snackbar.show("Bookmarked “" + Fs.displayName(path) + "”", false, false)
        }
    }
    function openBookmarkMenu(path, name, x, y) {
        contextMenu.openAt(x, y, [
            { label: "Open", icon: Icons.folderOpen, action: () => fileModel.navigate(path) },
            { label: "Open in new tab", icon: Icons.newTab, action: () => openTab(path, false) },
            { separator: true },
            { label: "Rename bookmark…", icon: Icons.rename, action: () =>
                inputDialog.ask("Rename bookmark", name, "Leave it empty to use the folder's name.", "Rename",
                                (v) => Fs.renameBookmark(path, v)) },
            { label: "Move up", icon: Icons.up, action: () => Fs.moveBookmark(path, -1) },
            { label: "Move down", icon: Icons.downArrow, action: () => Fs.moveBookmark(path, 1) },
            { separator: true },
            { label: "Remove from bookmarks", icon: Icons.close, action: () => Fs.removeBookmark(path) }
        ])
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
                { label: Fs.isBookmarked(fileModel.path) ? "Remove bookmark" : "Bookmark this folder",
                  icon: Icons.bookmark, shortcut: "Ctrl+D", action: () => toggleBookmark(fileModel.path) },
                { label: "Copy folder path", icon: Icons.link, action: () => Fs.copyText(fileModel.path) },
                { separator: true },
                { label: "Select all", icon: Icons.selectAll, shortcut: "Ctrl+A", action: () => fileModel.selectAll() },
                { label: win.thumbnails ? "Hide thumbnails" : "Show thumbnails", icon: Icons.fileImage,
                  action: () => win.thumbnails = !win.thumbnails },
                { label: fileModel.showHidden ? "Hide hidden files" : "Show hidden files",
                  icon: fileModel.showHidden ? Icons.eyeOff : Icons.eye, shortcut: "Ctrl+H",
                  action: () => win.showHidden = !win.showHidden },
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
            ...(fileModel.isSearch && single ? [{ label: "Open containing folder", icon: Icons.folderOpen,
                action: () => { fileModel.navigate(it.location); fileModel.selectWhenReady([it.filePath], false) } }] : []),
            { label: "Open in new tab", icon: Icons.newTab, shortcut: "Middle-click", enabled: singleDir,
              action: () => openTab(it.filePath, false) },
            { label: "Open with…", icon: Icons.fileApp, action: () => openWithDialog.show(paths) },
            { label: "Quick look", icon: Icons.eye, shortcut: "Space", enabled: single,
              action: () => openQuickLook() },
            { label: "Open in terminal", icon: Icons.terminal, enabled: singleDir,
              action: () => FileOps.openTerminal(it.filePath) },
            { label: singleDir && Fs.isBookmarked(it.filePath) ? "Remove from bookmarks" : "Add to bookmarks",
              icon: Icons.bookmark, enabled: singleDir, action: () => toggleBookmark(it.filePath) },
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
        // An undo makes the snackbar's own Undo stale.
        function onUndoChanged() { if (snackbar.undoable) snackbar.hide() }
        function onJobDone(id, kind, dest, created) {
            sidebar.refreshTrash()
            if (win.fileModel.isSearch) { win.fileModel.pruneMissing(); return }
            // Select what just arrived in the folder you're looking at.
            if (kind !== "trash" && kind !== "delete" && kind !== "restore" && dest === fileModel.path && created.length)
                fileModel.selectWhenReady(created, false)
        }
    }
    Connections {
        target: Apps
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }
    Component.onCompleted: restoreTabs()

    // ------------------------------------------------------------ keyboard

    property string typeAhead: ""
    Timer { id: typeAheadReset; interval: 900; onTriggered: win.typeAhead = "" }

    function handleKey(event) {
        const v = win.currentView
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
        case Qt.Key_Space:
            if (!ctrl && !shift) { openQuickLook(); event.accepted = true; return }
            break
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
    Shortcut { sequence: "Ctrl+H"; onActivated: win.showHidden = !win.showHidden }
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
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.closeTab(win.currentIndex) }
    Shortcut { sequence: "Ctrl+T"; onActivated: win.openTab(win.fileModel.path, true) }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: win.reopenTab() }
    Shortcut { sequences: ["Ctrl+Tab", "Ctrl+PgDown"]; onActivated: win.cycleTab(1) }
    Shortcut { sequences: ["Ctrl+Shift+Tab", "Ctrl+Backtab", "Ctrl+PgUp"]; onActivated: win.cycleTab(-1) }
    Shortcut { sequence: "Alt+1"; onActivated: if (tabsModel.count > 0) win.currentIndex = 0 }
    Shortcut { sequence: "Alt+2"; onActivated: if (tabsModel.count > 1) win.currentIndex = 1 }
    Shortcut { sequence: "Alt+3"; onActivated: if (tabsModel.count > 2) win.currentIndex = 2 }
    Shortcut { sequence: "Alt+4"; onActivated: if (tabsModel.count > 3) win.currentIndex = 3 }
    Shortcut { sequence: "Alt+5"; onActivated: if (tabsModel.count > 4) win.currentIndex = 4 }
    Shortcut { sequence: "Alt+6"; onActivated: if (tabsModel.count > 5) win.currentIndex = 5 }
    Shortcut { sequence: "Alt+7"; onActivated: if (tabsModel.count > 6) win.currentIndex = 6 }
    Shortcut { sequence: "Alt+8"; onActivated: if (tabsModel.count > 7) win.currentIndex = 7 }
    Shortcut { sequence: "Alt+9"; onActivated: win.currentIndex = tabsModel.count - 1 } // last, like browsers
    Shortcut { sequence: "Ctrl+I"; onActivated: win.previewOpen = !win.previewOpen }
    Shortcut { sequence: "Ctrl+D"; onActivated: if (!win.fileModel.isTrash) win.toggleBookmark(win.fileModel.path) }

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
        onOpenInNewTab: (p) => win.openTab(p, false)
        onDropOn: (urls, p) => win.handleDrop(urls, p)
        onDriveClicked: (id) => win.openDrive(id)
        onDriveEject: (id) => {
            const d = Drives.get(id)
            if (d.canEject) win.ejectDrive(id); else win.unmountDrive(id)
        }
        onDriveMenu: (id, x, y) => win.openDriveMenu(id, x, y)
        onBookmarkMenu: (p, n, x, y) => win.openBookmarkMenu(p, n, x, y)
        dragActive: win.currentView ? win.currentView.dragging : false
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
                onEditFinished: if (win.currentView) win.currentView.forceActiveFocus()
            }

            SearchPill {
                id: search
                placeholder: win.deepSearch ? "Search " + Fs.displayName(win.fileModel.path) + " and subfolders"
                                            : "Filter this folder"
                onTextChanged: searchDebounce.restart()
                onOpenChanged: if (!open) { win.resetSearchFilters(); if (win.fileModel.isSearch) win.fileModel.endSearch() }
                anchors.right: tools.left
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                onDone: if (win.currentView) win.currentView.forceActiveFocus()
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
                    onClicked: win.showHidden = !win.showHidden
                }
                IconButton {
                    icon: Icons.sidePanel
                    tip: win.previewOpen ? "Hide details (Ctrl+I)" : "Show details (Ctrl+I)"
                    checked: win.previewOpen
                    onClicked: win.previewOpen = !win.previewOpen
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
                        onSortKeyPicked: (k) => win.sortKey = k
                        onAscendingPicked: (a) => win.sortAscending = a
                    }
                }
            }
        }

        // ---- search options
        SearchOptions {
            id: searchOptions
            anchors.top: toolbar.bottom
            anchors.topMargin: visible ? 6 : 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            visible: search.open && !win.fileModel.isTrash
            height: visible ? 40 : 0
            scope: win.searchScope
            contents: win.searchContents
            kind: win.searchKind
            minSize: win.searchMinSize
            days: win.searchDays
            onScopeChanged: win.searchScope = scope
            onContentsChanged: win.searchContents = contents
            onKindChanged: win.searchKind = kind
            onSizeMenuRequested: (x, y) => contextMenu.openAt(x, y, [
                { label: "Any size", action: () => win.searchMinSize = 0 },
                { label: "Over 1 MB", action: () => win.searchMinSize = 1e6 },
                { label: "Over 10 MB", action: () => win.searchMinSize = 1e7 },
                { label: "Over 100 MB", action: () => win.searchMinSize = 1e8 },
                { label: "Over 1 GB", action: () => win.searchMinSize = 1e9 }
            ])
            onDateMenuRequested: (x, y) => contextMenu.openAt(x, y, [
                { label: "Any time", action: () => win.searchDays = 0 },
                { label: "Today", action: () => win.searchDays = 1 },
                { label: "Past week", action: () => win.searchDays = 7 },
                { label: "Past month", action: () => win.searchDays = 30 },
                { label: "Past year", action: () => win.searchDays = 365 }
            ])
        }

        // ---- content
        Item {
            id: content
            anchors.top: searchOptions.bottom
            anchors.topMargin: 8
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            clip: true

            TabBar {
                id: tabBar
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                visible: tabsModel.count > 1
                height: visible ? 38 : 0
                tabs: win.tabItems
                currentIndex: win.currentIndex
                onActivate: (i) => win.currentIndex = i
                onCloseTab: (i) => win.closeTab(i)
                onNewTab: win.openTab(win.fileModel.path, true)
                onDropOn: (urls, p) => win.handleDrop(urls, p)
            }

            Item {
                id: pages
                anchors.top: tabBar.bottom
                anchors.topMargin: tabBar.visible ? 6 : 0
                anchors.left: parent.left
                anchors.right: previewPane.left
                anchors.rightMargin: previewPane.width > 0 ? 6 : 0
                anchors.bottom: parent.bottom

                Repeater {
                    id: tabRepeater
                    model: tabsModel
                    delegate: TabPage {
                        required initialPath
                        required property int index
                        anchors.fill: parent
                        current: index === win.currentIndex
                        viewMode: win.viewMode
                        iconSize: win.iconSize
                        thumbnails: win.thumbnails
                        showHidden: win.showHidden
                        sortKey: win.sortKey
                        sortAscending: win.sortAscending
                        filter: current && !win.deepSearch ? search.text : ""
                        holdFocus: pathBar.editing || search.open
                        onKeyFallback: (e) => win.handleKey(e)
                        onContextMenu: (i, x, y) => win.openContextMenu(i, x, y)
                        onRenameError: (msg) => snackbar.show(msg, false, true)
                        onDropRequested: (urls, dest) => win.handleDrop(urls, dest)
                        onZoomRequested: (st) => win.zoom(st)
                        onOpenInNewTab: (p) => win.openTab(p, false)
                        onEmptyTrashRequested: win.emptyTrash()
                        onSortEdited: (k, a) => { win.sortKey = k; win.sortAscending = a }
                    }
                }
            }

            PreviewPane {
                id: previewPane
                anchors.top: tabBar.bottom
                anchors.topMargin: tabBar.visible ? 6 : 0
                anchors.right: parent.right
                anchors.rightMargin: width > 0 ? 8 : 0
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                width: win.previewOpen ? win.previewWidth : 0
                visible: width > 1
                Behavior on width {
                    enabled: !resizer.pressed
                    NumberAnimation {
                        duration: Theme.durSpatial
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.curveSpatial
                    }
                }
                fm: win.previewOpen ? win.fileModel : null
                onOpenRequested: win.fileModel.activateSelection()
                onOpenWithRequested: (paths) => openWithDialog.show(paths)
                onOpenInNewTab: (p) => win.openTab(p, false)
                onNavigateTo: (p) => win.fileModel.navigate(p)

                // Drag the left edge to resize.
                MouseArea {
                    id: resizer
                    x: -6
                    width: 10
                    height: parent.height
                    cursorShape: Qt.SplitHCursor
                    property real startX: 0
                    property int startW: 0
                    onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startW = win.previewWidth }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const dx = startX - mapToItem(null, m.x, 0).x
                        win.previewWidth = Math.max(240, Math.min(600, startW + dx))
                    }
                    onReleased: Fs.setSetting("view/previewWidth", win.previewWidth)
                }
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
            anchors.rightMargin: 14 + (previewPane.width > 0 ? previewPane.width + 8 : 0)
        }

        Snackbar {
            id: snackbar
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: -previewPane.width / 2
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

    QuickLook {
        id: quickLook
        onStep: (dx, dy) => win.quickLookStep(dx, dy)
        onOpenRequested: win.fileModel.activateSelection()
        onOpenWithRequested: (p) => openWithDialog.show([p])
        onClosed: win.focusView()
    }
    InputDialog {
        id: inputDialog
        onClosed: win.focusView()
    }
    PasswordDialog {
        id: passwordDialog
        onAccepted: (id, pass) => { win.pendingDriveOpen = id; Drives.unlock(id, pass) }
    }
    OpenWithDialog {
        id: openWithDialog
        onClosed: if (win.currentView) win.currentView.forceActiveFocus()
    }
    ContextMenu {
        id: contextMenu
        onClosed: if (win.currentView && !win.currentView.renamingPath) win.currentView.forceActiveFocus()
    }
    ConflictDialog {
        id: conflictDialog
        onClosed: if (win.currentView) win.currentView.forceActiveFocus()
    }
    ConfirmDialog {
        id: confirmDialog
        onClosed: if (win.currentView) win.currentView.forceActiveFocus()
    }
}
