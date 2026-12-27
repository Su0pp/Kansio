import QtQuick
import Kansio
import QtQuick.Controls

ApplicationWindow {
    id: win

    required property string startPath
    // Folders and files given at the start: [{ path, select: [files] }], a tab each.
    property var startItems: []
    // Opened by another app ("Show in folder"): the saved session stays as it was.
    property bool guest: false
    property bool startWithDetails: false

    // QSettings hands values back as strings after a restart.
    function boolSetting(key, def) { return String(Fs.setting(key, def)) === "true" }
    function intSetting(key, def) { return Number(Fs.setting(key, def)) }

    width: pickerMode ? intSetting("picker/width", 980) : intSetting("window/width", 1180)
    height: pickerMode ? intSetting("picker/height", 640) : intSetting("window/height", 740)
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    color: Theme.surfaceDim
    title: pickerMode ? (picker.title || (pickKind === "save" ? "Save" : pickFolder ? "Choose a folder" : "Open"))
                      : Fs.displayName(fileModel.path) + " — Kansio"
    font.family: Theme.font

    property string viewMode: String(Fs.setting("view/mode", "grid"))
    onViewModeChanged: Fs.setSetting("view/mode", viewMode)

    // Grid icon / thumbnail size: Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0
    readonly property var iconSizes: [48, 64, 80, 96, 128, 160, 200, 256]
    property int iconSize: intSetting("view/iconSize", 64)
    onIconSizeChanged: Fs.setSetting("view/iconSize", iconSize)
    function steppedSize(size, steps) {
        if (steps === 0) return 64
        let i = iconSizes.indexOf(size)
        if (i < 0) i = 1
        return iconSizes[Math.max(0, Math.min(iconSizes.length - 1, i + steps))]
    }
    function zoom(steps, path) {
        const p = path || fileModel.path
        setView(p, { iconSize: steppedSize(viewFor(p).iconSize, steps), mode: "grid" })
    }

    // ------------------------------------------------------------ a view per folder

    // viewMode, iconSize, sortKey, sortAscending and groupBy are the defaults. With "Remember each
    // folder's view" on, changing any of them in a folder is kept for that folder only:
    // { path: { mode, iconSize, sortKey, sortAscending, groupBy } }, just the ones that were changed.
    property bool perFolderView: boolSetting("view/perFolder", true)
    onPerFolderViewChanged: Fs.setSetting("view/perFolder", perFolderView)
    property var folderViews: {
        try { return JSON.parse(String(Fs.setting("view/folders", "{}"))) } catch (e) { return {} }
    }
    function remembersView(path) { return !pickerMode && (perFolderView || path.startsWith("recent:")) }
    function viewFor(path) {
        const v = { mode: viewMode, iconSize: iconSize, sortKey: sortKey, sortAscending: sortAscending, groupBy: groupBy }
        // Newest first is what a recent list is for, whatever the default.
        if (path.startsWith("recent:")) { v.sortKey = 2; v.sortAscending = false }
        return remembersView(path) && folderViews[path] ? Object.assign(v, folderViews[path]) : v
    }
    function setView(path, changes) {
        if (!path) return
        if (!remembersView(path)) {
            if (changes.mode !== undefined) viewMode = changes.mode
            if (changes.iconSize !== undefined) iconSize = changes.iconSize
            if (changes.sortKey !== undefined) sortKey = changes.sortKey
            if (changes.sortAscending !== undefined) sortAscending = changes.sortAscending
            if (changes.groupBy !== undefined) groupBy = changes.groupBy
            return
        }
        const all = Object.assign({}, folderViews)
        const mine = Object.assign({}, all[path], changes)
        delete all[path]          // back in at the end: the oldest go first when it's full
        all[path] = mine
        const keys = Object.keys(all)
        for (let i = 0; i < keys.length - 1000; ++i) delete all[keys[i]]
        folderViews = all
        Fs.setSetting("view/folders", JSON.stringify(all))
    }
    function forgetView(path) {
        const all = Object.assign({}, folderViews)
        delete all[path]
        folderViews = all
        Fs.setSetting("view/folders", JSON.stringify(all))
    }
    // This folder's view becomes the default, and folders with their own forget it.
    function useViewEverywhere() {
        const v = viewFor(fileModel.path)
        const n = Object.keys(folderViews).filter(p => p !== fileModel.path).length
        const go = () => {
            folderViews = {}
            Fs.setSetting("view/folders", "{}")
            viewMode = v.mode; iconSize = v.iconSize; groupBy = v.groupBy
            if (!fileModel.isRecent) { sortKey = v.sortKey; sortAscending = v.sortAscending }
            snackbar.show("Every folder now uses this view", false, false)
        }
        if (n === 0) { go(); return }
        confirmDialog.get().ask("Use this view for every folder?",
                          (n === 1 ? "1 other folder has" : n + " other folders have") + " a view of their own, which is forgotten.",
                          "Use everywhere", go)
        confirmDialog.get().icon = Icons.grid
    }
    // The current folder's view, for the toolbar and menus.
    readonly property var view: viewFor(fileModel.path)
    property bool thumbnails: boolSetting("view/thumbnails", true)
    onThumbnailsChanged: Fs.setSetting("view/thumbnails", thumbnails)

    property bool quitAnyway: false
    onClosing: (close) => {
        const n = FileOps.jobs.count
        if (!pickerMode && n > 0 && !quitAnyway) {
            close.accepted = false
            confirmDialog.get().ask(n === 1 ? "Quit while something is still running?" : "Quit while " + n + " things are still running?",
                              "Quitting stops it. Files that are already done stay, a half-copied one is removed.",
                              "Quit", () => { quitAnyway = true; win.close() })
            confirmDialog.get().icon = Icons.alert
            return
        }
        if (pickerMode) {
            // The window's X counts as Cancel.
            if (!pickerFinished) { pickerFinished = true; pickerDone(false, [], [], -1) }
            Fs.setSetting("picker/width", width)
            Fs.setSetting("picker/height", height)
            return
        }
        saveSession()
        Fs.setSetting("window/width", width)
        Fs.setSetting("window/height", height)
    }

    // ------------------------------------------------------------ shared view options

    property bool showHidden: boolSetting("view/showHidden", false)
    // Set while something is switched for this window only (nothing is saved then).
    property bool passing: false
    onShowHiddenChanged: if (!passing) Fs.setSetting("view/showHidden", showHidden)
    property int sortKey: intSetting("view/sortKey", 0)
    onSortKeyChanged: Fs.setSetting("view/sortKey", sortKey)
    property bool sortAscending: boolSetting("view/sortAscending", true)
    onSortAscendingChanged: Fs.setSetting("view/sortAscending", sortAscending)
    property int groupBy: intSetting("view/groupBy", 0)
    onGroupByChanged: Fs.setSetting("view/groupBy", groupBy)
    property bool previewOpen: boolSetting("view/preview", false)
    onPreviewOpenChanged: if (!passing) Fs.setSetting("view/preview", previewOpen)
    property int previewWidth: intSetting("view/previewWidth", 320)
    property bool sidebarOpen: boolSetting("view/sidebar", true)
    onSidebarOpenChanged: Fs.setSetting("view/sidebar", sidebarOpen)
    // Takes effect at the next start (main.cpp reads it before any window exists).
    property bool softwareRendering: boolSetting("view/softwareRendering", false)
    onSoftwareRenderingChanged: Fs.setSetting("view/softwareRendering", softwareRendering)
    property bool autoplay: boolSetting("media/autoplay", true)
    onAutoplayChanged: Fs.setSetting("media/autoplay", autoplay)
    // Things that have been in the Trash for this many days are deleted for good (0: never).
    property int trashDays: intSetting("trash/days", 0)
    onTrashDaysChanged: Fs.setSetting("trash/days", trashDays)
    function setTrashDays(days) {
        const n = FileOps.oldInTrash(days)
        const go = () => { trashDays = days; FileOps.cleanTrash(days) }
        if (n === 0) { trashDays = days; return }
        confirmDialog.get().ask("Delete " + (n === 1 ? "1 item" : n + " items") + " from the Trash?",
                          (n === 1 ? "It has" : "They have") + " been there for more than " + days
                          + " days. From now on, things that get that old are deleted for good without asking.",
                          "Delete", go)
    }
    Timer {
        property bool ran: false
        interval: ran ? 6 * 3600 * 1000 : 10 * 1000 // soon after the start, then now and then
        repeat: true
        running: win.trashDays > 0 && !win.pickerMode
        onTriggered: { ran = true; FileOps.cleanTrash(win.trashDays) }
    }
    property bool queueJobs: boolSetting("copy/queue", true)
    onQueueJobsChanged: Fs.setSetting("copy/queue", queueJobs)
    Binding { target: FileOps; property: "queueJobs"; value: win.queueJobs }
    property bool verifyCopies: boolSetting("copy/verify", false)
    onVerifyCopiesChanged: Fs.setSetting("copy/verify", verifyCopies)
    Binding { target: FileOps; property: "verifyCopies"; value: win.verifyCopies }
    property bool gitStatus: boolSetting("view/git", true)
    onGitStatusChanged: Fs.setSetting("view/git", gitStatus)
    property bool recentFiles: boolSetting("view/recent", true)
    onRecentFilesChanged: {
        Fs.setSetting("view/recent", recentFiles)
        sidebar.reload()
        if (!recentFiles && fileModel.isRecent) fileModel.navigate(Fs.homePath)
    }
    property bool reopenTabs: boolSetting("session/restoreTabs", true)
    onReopenTabsChanged: Fs.setSetting("session/restoreTabs", reopenTabs)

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
        Qt.callLater(() => { if (win.currentView && !pathBar.editing && !dialogOpen()) win.currentView.forceActiveFocus() })
    }
    // Keys belong to a dialog for as long as it's there, also one that opened as another closed:
    // a Delete meant for it must never reach the folder behind it.
    function dialogOpen() {
        return [palette, quickLook, inputDialog, archivePass, permissionsDialog, settingsDialog, shortcutsDialog, actionDialog, usageDialog,
                duplicatesDialog, compareDialog, compressDialog, batchRename, connectDialog, serverLogin, serverQuestion, passwordDialog,
                openWithDialog, conflictDialog, confirmDialog].some(d => d.visible)
    }
    onCurrentIndexChanged: {
        syncTabs()
        if (search.open) search.dismiss()
        focusView()
        saveSession()
    }
    function openTab(path, activate) {
        const i = Math.min(currentIndex + 1, tabsModel.count)
        tabsModel.insert(i, tabEntry(path))
        if (activate) currentIndex = i
        else syncTabs()
        saveSession()
    }
    function closeTab(i) {
        if (tabsModel.count <= 1) { win.close(); return }
        closedTabs.push({ entry: tabItems[i].sessionEntry(), index: i })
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
        tabsModel.insert(i, tabEntry(t.entry)) // back where it was, split and all
        currentIndex = i
        syncTabs()
        saveSession()
    }
    function cycleTab(step) {
        if (tabsModel.count > 1) currentIndex = (currentIndex + step + tabsModel.count) % tabsModel.count
    }
    // A tabsModel row from a path or a saved split entry ({ paths: [a, b], side }).
    function tabEntry(e) {
        if (typeof e === "string") return { initialPath: e, initialPath2: "", initialSide: 0 }
        return { initialPath: e.paths[0], initialPath2: e.paths[1] || "", initialSide: e.side || 0 }
    }
    function saveSession() {
        if (!tabItems.length || pickerMode || guest) return
        Fs.setSetting("session/tabs", JSON.stringify(tabItems.map(t => t.sessionEntry())))
        Fs.setSetting("session/current", currentIndex)
    }
    function restoreTabs() {
        let paths = []
        if (win.restoreSession && win.reopenTabs) {
            try { paths = JSON.parse(String(Fs.setting("session/tabs", "[]"))) } catch (e) { paths = [] }
            paths = paths.map(e => {
                if (typeof e === "string") return Fs.isDir(e) ? e : null
                if (!e || !Array.isArray(e.paths)) return null
                const ok = e.paths.filter(p => typeof p === "string" && Fs.isDir(p))
                return ok.length === 2 ? { paths: ok, side: e.side === 1 ? 1 : 0 } : ok[0] || null
            }).filter(e => e !== null)
        }
        const restored = paths.length > 0
        if (startItems.length) paths = startItems.map(t => t.path)
        if (!paths.length) paths = [win.startPath]
        for (const p of paths) tabsModel.append(tabEntry(p))
        const cur = restored ? Math.max(0, Math.min(intSetting("session/current", 0), paths.length - 1)) : 0
        if (cur !== currentIndex) currentIndex = cur
        syncTabs()
        passing = true
        if (startWithDetails) previewOpen = true
        for (let i = 0; i < startItems.length; ++i) {
            const files = startItems[i].select || []
            if (files.some(f => Fs.fileName(f).startsWith("."))) showHidden = true
            if (files.length && tabItems[i] && tabItems[i].model) tabItems[i].model.selectWhenReady(files, false)
        }
        passing = false
        focusView()
    }
    Connections {
        target: win.fileModel
        function onPathChanged() {
            if (search.open) search.dismiss()
            win.saveSession()
        }
    }
    Connections {
        target: win.fileModel
        function onOpenWithRequested(paths) { openWithDialog.get().show(paths) }
    }
    Connections {
        target: win.currentTab
        // Switching sides in split view: search belongs to the side it was opened on.
        function onActiveSideChanged() { if (search.open) search.dismiss() }
    }

    // ------------------------------------------------------------ colours

    // "wallpaper": follow the wallpaper shell-new set on this monitor; "tokyonight": fixed.
    property string colorMode: String(Fs.setting("theme/colors", "wallpaper"))
    onColorModeChanged: Fs.setSetting("theme/colors", colorMode)
    Binding { target: ColorScheme; property: "mode"; value: win.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }
    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }

    // ------------------------------------------------------------ file picker

    // Set when another app asked for a file through the portal (or `kansio --pick`):
    // { kind: open|save|saveFiles, title, acceptLabel, multiple, directory, filters: [{ name,
    //   patterns }], currentFilter, choices: [{ id, label, options, value }], currentName, files }
    property var picker: null
    readonly property bool pickerMode: picker !== null && picker !== undefined
    readonly property string pickKind: pickerMode ? picker.kind : ""
    readonly property bool pickFolder: pickKind === "open" && picker.directory === true
    property int pickFilterIndex: pickerMode ? picker.currentFilter : -1
    readonly property var pickPatterns: pickerMode && pickFilterIndex >= 0 && picker.filters[pickFilterIndex]
                                        ? picker.filters[pickFilterIndex].patterns : []
    property var pickChoiceValues: ({})
    property bool pickerFinished: false
    signal pickerDone(bool accepted, var paths, var choices, int filterIndex)

    function setupPicker() {
        const v = {}
        for (const c of picker.choices || []) v[c.id] = c.value || (c.options && c.options.length ? c.options[0].id : "false")
        pickChoiceValues = v
        if (pickKind === "save") Qt.callLater(() => pickerBar.setName(picker.currentName || "", true))
    }
    function finishPick(paths) {
        if (pickerFinished || !paths.length) return
        pickerFinished = true
        Fs.setSetting("picker/lastFolder", fileModel.isGathered ? Fs.parent(paths[0]) : fileModel.path)
        const choices = (picker.choices || []).map(c => ({ id: c.id, value: pickChoiceValues[c.id] }))
        pickerDone(true, paths, choices, pickFilterIndex)
        close()
    }
    function cancelPick() {
        if (pickerFinished) return
        pickerFinished = true
        pickerDone(false, [], [], -1)
        close()
    }
    function join(dir, name) { return dir === "/" ? "/" + name : dir + "/" + name }

    readonly property var pickSelected: {
        void fileModel.selectionCount   // re-read when the selection changes
        return pickerMode ? fileModel.selectedPaths() : []
    }
    readonly property var pickSelectedFiles: pickSelected.filter(p => !Fs.isDir(p))
    readonly property bool pickCanAccept: {
        if (!pickerMode) return false
        if (pickKind === "save") return pickerBar.nameText.trim().length > 0 && !fileModel.isTrash && !fileModel.isGathered
        if (pickKind === "saveFiles" || pickFolder)
            return !fileModel.isTrash && (!fileModel.isGathered || (pickSelected.length === 1 && Fs.isDir(pickSelected[0])))
        return pickSelectedFiles.length > 0 || (pickSelected.length === 1 && Fs.isDir(pickSelected[0]))
    }
    readonly property string pickAcceptText: {
        if (!pickerMode) return ""
        if (picker.acceptLabel) return picker.acceptLabel.replace(/_/g, "")
        if (pickKind === "save") return "Save"
        if (pickKind === "saveFiles") return "Save here"
        if (pickFolder) return "Select"
        return "Open"
    }
    readonly property string pickSummary: {
        if (!pickerMode) return ""
        if (pickKind === "saveFiles") {
            const n = (picker.files || []).length
            return n === 1 ? "Saving “" + picker.files[0] + "”" : "Saving " + n + " files"
        }
        if (pickFolder) {
            const d = pickSelected.length === 1 && Fs.isDir(pickSelected[0]) ? pickSelected[0] : fileModel.path
            return "Folder: " + Fs.displayName(d)
        }
        const f = pickSelectedFiles
        if (!f.length) return picker.multiple ? "Pick one or more files" : "Pick a file"
        return f.length === 1 ? Fs.fileName(f[0]) : f.length + " files"
    }

    function pickAccept() {
        if (!pickCanAccept) return
        const sel = pickSelected
        if (pickKind === "open" && !pickFolder) {
            const files = pickSelectedFiles
            if (files.length) { finishPick(picker.multiple ? files : [files[0]]); return }
            if (sel.length === 1) fileModel.navigate(sel[0])   // a folder: go into it
            return
        }
        const folder = sel.length === 1 && Fs.isDir(sel[0]) ? sel[0] : fileModel.path
        if (pickFolder) { finishPick([folder]); return }
        if (pickKind === "saveFiles") {
            const targets = (picker.files || []).map(n => join(folder, n))
            const taken = targets.filter(t => Fs.exists(t))
            if (taken.length) confirmDialog.get().askReplace(taken.length === 1 ? "Replace “" + Fs.fileName(taken[0]) + "”?"
                                                                    : "Replace " + taken.length + " files?",
                                                "Files with these names already exist in “" + Fs.displayName(folder) + "”. Saving replaces them.",
                                                "Replace", () => finishPick(targets))
            else finishPick(targets)
            return
        }
        // Save
        const name = pickerBar.nameText.trim()
        if (name.indexOf("/") >= 0) { snackbar.show("A file name can't contain “/”", false, true); return }
        const target = join(fileModel.path, name)
        if (Fs.isDir(target)) { fileModel.navigate(target); return }
        if (Fs.exists(target))
            confirmDialog.get().askReplace("Replace “" + name + "”?",
                              "A file with this name already exists in “" + Fs.displayName(fileModel.path) + "”. Saving replaces it.",
                              "Replace", () => finishPick([target]))
        else finishPick([target])
    }
    // Double-click or Enter on files.
    function filesPicked(paths) {
        if (pickKind === "open" && !pickFolder) finishPick(picker.multiple ? paths : [paths[0]])
        else if (pickKind === "save") { pickerBar.setName(Fs.fileName(paths[0]), false); pickAccept() }
    }
    Connections {
        target: win.pickerMode ? win.fileModel : null
        // Save: clicking a file takes its name, like other pickers.
        function onSelectionChanged() {
            if (win.pickKind !== "save" || win.fileModel.selectionCount !== 1) return
            const p = win.fileModel.selectedPaths()[0]
            if (!Fs.isDir(p)) win.pickerBar_setName(Fs.fileName(p))
        }
    }
    function pickerBar_setName(n) { pickerBar.setName(n, false) }
    function openFilterMenu(x, y) {
        contextMenu.openAt(x, y, picker.filters.map((f, i) => ({
            label: f.name, icon: i === pickFilterIndex ? Icons.check : "",
            action: () => win.pickFilterIndex = i })))
    }
    function openChoiceMenu(index, x, y) {
        const c = picker.choices[index]
        contextMenu.openAt(x, y, c.options.map(o => ({
            label: o.label, icon: pickChoiceValues[c.id] === o.id ? Icons.check : "",
            action: () => { const v = Object.assign({}, win.pickChoiceValues); v[c.id] = o.id; win.pickChoiceValues = v } })))
    }
    function toggleChoice(index) {
        const c = picker.choices[index]
        const v = Object.assign({}, pickChoiceValues)
        v[c.id] = v[c.id] === "true" ? "false" : "true"
        pickChoiceValues = v
    }

    // ------------------------------------------------------------ split view

    readonly property bool split: currentTab ? currentTab.split : false
    readonly property FileModel otherModel: currentTab ? currentTab.otherModel : null
    readonly property bool otherIsFolder: otherModel !== null && !otherModel.isTrash && !otherModel.isGathered
    function toggleCompare() { if (split) currentTab.toggleCompare() }
    readonly property bool comparing: currentTab !== null && currentTab.compare.active
    function toggleSplit() { if (currentTab) currentTab.toggleSplit() }
    function copyToOther(move) {
        if (!otherIsFolder) return
        const paths = selection()
        if (!paths.length) return
        if (move) FileOps.move(paths, otherModel.path); else FileOps.copy(paths, otherModel.path)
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
        if (fileModel.isTrash || dir.startsWith("recent:")) return
        if (FileOps.canPaste) FileOps.paste(dir)
    }
    function restoreSelection() {
        const paths = selection()
        if (paths.length) FileOps.restore(paths)
    }
    function emptyTrash() {
        if (sidebar.trashCount === 0 && fileModel.count === 0) return
        confirmDialog.get().ask("Empty the Trash?",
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
        confirmDialog.get().ask("Permanently delete " + what + "?",
                          "This skips the Trash and can't be undone.",
                          "Delete", () => FileOps.deletePermanently(paths))
    }
    function newFile(templatePath) {
        if (fileModel.isTrash || fileModel.isGathered) return
        const p = FileOps.createFile(fileModel.path, templatePath || "")
        if (p) fileModel.selectWhenReady([p], true)   // straight into renaming
    }
    function newFolder() {
        if (fileModel.isTrash || fileModel.isRecent) return
        const p = FileOps.createFolder(fileModel.path)
        if (p) fileModel.selectWhenReady([p], true)
    }
    function renameSelection() {
        if (fileModel.isTrash) return
        // Several items: the batch rename dialog.
        if (fileModel.selectionCount > 1) {
            const list = []
            for (const p of fileModel.selectedPaths()) {
                const it = fileModel.get(fileModel.indexOfPath(p))
                list.push({ path: p, name: it.name, isDir: it.isDir })
            }
            batchRename.get().show(list)
            return
        }
        const v = win.currentView
        const i = fileModel.firstSelectedIndex()
        if (v && i >= 0) v.startRename(i)
    }

    function handleDrop(urls, dest) {
        if (dest.startsWith("recent:")) { snackbar.show("Recent files are only a list, nothing can be put here", false, false); return }
        const list = []
        for (let i = 0; i < urls.length; ++i) list.push(urls[i].toString())
        FileOps.drop(list, dest, Fs.keyboardModifiers())
    }

    function extract(archives, intoFolder, trashArchive) {
        FileOps.extract(archives, fileModel.isGathered ? Fs.parent(archives[0]) : fileModel.path, intoFolder, "", trashArchive)
    }

    // ------------------------------------------------------------ drives

    property string pendingDriveOpen: ""
    property var pendingExtract: null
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
            items.push({ label: "Open in new tab", icon: Icons.newTab, shortcut: "Middle-click", action: () => openTab(d.mountPoint, false) })
            items.push({ label: "Open in terminal", icon: Icons.terminal, shortcut: keyOf("terminal"), action: () => FileOps.openTerminal(d.mountPoint) })
            items.push(...toolEntries(d.mountPoint))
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
        function onPasswordNeeded(id, name, retry) { passwordDialog.get().ask(id, name, retry) }
        // Servers
        function onLoginNeeded(req, uri, msg, user, domain, nUser, nDomain, nPass, anon, save, retry) {
            serverLogin.get().ask(req, uri, msg, user, domain, nUser, nDomain, nPass, anon, save, retry)
        }
        function onQuestionAsked(req, msg, choices) { serverQuestion.get().ask(req, msg, choices) }
        function onPromptsClosed() {
            for (const d of [serverLogin.item, serverQuestion.item])
                if (d) { d.answered = true; d.close() }
        }
        function onServerConnected(uri, path) { fileModel.navigate(path) }
        function onServerFailed(uri, message) {
            if (!connectDialog.opened) snackbar.show("Couldn't connect to " + (Fs.urlHost(uri) || uri) + ": " + message, false, true)
        }
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }

    // ------------------------------------------------------------ search

    // Plain typing filters the current folder. Subfolders, contents or any filter
    // switches to a real search (results stream in from the background).
    // Where a new search looks first (Settings); the chip row can change it for that search.
    property string searchDefaultScope: String(Fs.setting("search/scope", "folder")) === "tree" ? "tree" : "folder"
    onSearchDefaultScopeChanged: { Fs.setSetting("search/scope", searchDefaultScope); searchScope = searchDefaultScope }
    property string searchScope: searchDefaultScope
    onSearchScopeChanged: searchDebounce.restart()
    Connections {
        target: search
        function onOpenChanged() { if (search.open) win.searchScope = win.searchDefaultScope }
    }
    property bool searchContents: false
    property string searchKind: ""
    property double searchMinSize: 0
    property int searchDays: 0
    onSearchContentsChanged: searchDebounce.restart()
    onSearchKindChanged: searchDebounce.restart()
    onSearchMinSizeChanged: searchDebounce.restart()
    onSearchDaysChanged: searchDebounce.restart()
    readonly property bool searchFiltered: searchContents || searchKind !== "" || searchMinSize > 0 || searchDays > 0
    readonly property bool deepSearch: search.open && !fileModel.isTrash && !fileModel.isRecent && (searchScope === "tree" || searchFiltered)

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
        quickLook.get().show(fileModel.get(i).filePath, i + 1, fileModel.count)
    }
    function quickLookStep(dx, dy) {
        const v = win.currentView
        if (!v) return
        const cur = v.currentIndex >= 0 ? v.currentIndex : fileModel.firstSelectedIndex()
        const cols = win.view.mode === "grid" && v.columns ? v.columns : 1
        const next = v.neighbour ? v.neighbour(cur, dx, dy)
                                 : Math.max(0, Math.min(fileModel.count - 1, cur + dx + dy * cols))
        if (next === cur) return
        v.moveTo(next, null)
        quickLook.get().show(fileModel.get(next).filePath, next + 1, fileModel.count)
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
                inputDialog.get().ask("Rename bookmark", name, "Leave it empty to use the folder's name.", "Rename",
                                (v) => Fs.renameBookmark(path, v)) },
            { label: "Move up", icon: Icons.up, action: () => Fs.moveBookmark(path, -1) },
            { label: "Move down", icon: Icons.downArrow, action: () => Fs.moveBookmark(path, 1) },
            { separator: true },
            { label: "Remove from bookmarks", icon: Icons.close, action: () => Fs.removeBookmark(path) }
        ])
    }

    function clearRecent() {
        confirmDialog.get().ask("Clear recent files?",
                          "The list is shared with other apps, so it's emptied there too. The files themselves stay.",
                          "Clear", () => Fs.clearRecent())
        confirmDialog.get().icon = Icons.history
    }

    // ------------------------------------------------------------ disk usage, duplicates

    function showInFolder(path) {
        fileModel.navigate(Fs.parent(path))
        fileModel.selectWhenReady([path], false)
    }
    function toolEntries(path) {
        return pickerMode ? [] : [
            { label: "Disk usage", icon: Icons.chart, action: () => usageDialog.get().show(path) },
            { label: "Find duplicates", icon: Icons.duplicates, action: () => duplicatesDialog.get().show(path) }]
    }

    // ------------------------------------------------------------ custom actions

    function runAction(a, paths, folder) {
        const go = () => Actions.run(a, paths, folder)
        if (!a.confirm) { go(); return }
        confirmDialog.get().ask("Run “" + a.name + "”?",
                          "On " + (paths.length === 1 ? "“" + Fs.fileName(paths[0]) + "”" : paths.length + " items") + ".", "Run", go)
        confirmDialog.get().icon = Icons[a.icon] || Icons.flash
    }
    // Menu entries for the actions that fit; the ones past the third are in a submenu.
    // The key of a command, for menus
    function keyOf(id) { return Shortcuts.labels[id] || "" }
    function actionEntries(paths, folder) {
        if (pickerMode) return []
        const all = Actions.forPaths(paths).map(a => ({ label: a.name, icon: Icons[a.icon] || Icons.flash,
                                                        shortcut: Shortcuts.pretty(a.shortcut || ""),
                                                        action: () => runAction(a, paths, folder) }))
        if (!all.length) return []
        const shown = all.length <= 4 ? all : all.slice(0, 3).concat([
            { label: "More actions", icon: Icons.flash, submenu: all.slice(3) }])
        return [...shown, { separator: true }]
    }
    Connections {
        target: Actions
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
                    { label: "Select all", icon: Icons.selectAll, shortcut: keyOf("selectAll"), action: () => fileModel.selectAll() }
                ])
                return
            }
            const n = selection().length
            contextMenu.openAt(p.x, p.y, [
                { label: n === 1 ? "Restore" : "Restore " + n + " items", icon: Icons.undo, action: restoreSelection },
                { label: "Copy", icon: Icons.copy, shortcut: keyOf("copy"), action: () => copySelection(false) },
                { separator: true },
                { label: "Delete permanently", icon: Icons.deleteForever, shortcut: keyOf("trash"), danger: true,
                  action: deleteSelection }
            ])
            return
        }
        if (index < 0 && fileModel.isRecent) {
            fileModel.clearSelection()
            contextMenu.openAt(p.x, p.y, [
                { label: "Select all", icon: Icons.selectAll, shortcut: keyOf("selectAll"), action: () => fileModel.selectAll() },
                { separator: true },
                { label: "Clear recent files…", icon: Icons.deleteForever, danger: true,
                  enabled: fileModel.count > 0, action: clearRecent }
            ])
            return
        }
        if (index < 0) {
            fileModel.clearSelection()
            contextMenu.openAt(p.x, p.y, [
                { label: "New folder", icon: Icons.newFolder, shortcut: keyOf("newFolder"), action: newFolder },
                { label: "New file", icon: Icons.newFile, shortcut: keyOf("newFile"), action: () => newFile("") },
                ...FileOps.templates().map(t => ({ label: "New " + t.name, icon: Icons.newFile,
                                                   action: () => newFile(t.path) })),
                { label: "Paste", icon: Icons.paste, shortcut: keyOf("paste"), enabled: FileOps.canPaste,
                  action: () => pasteInto(fileModel.path) },
                { separator: true },
                ...actionEntries([fileModel.path], fileModel.path),
                { label: "Open in terminal", icon: Icons.terminal, shortcut: keyOf("terminal"), action: () => FileOps.openTerminal(fileModel.path) },
                { label: Fs.isBookmarked(fileModel.path) ? "Remove bookmark" : "Bookmark this folder",
                  icon: Icons.bookmark, shortcut: keyOf("bookmark"), action: () => toggleBookmark(fileModel.path) },
                { label: "Copy folder path", icon: Icons.link, shortcut: keyOf("copyFolderPath"), action: () => Fs.copyText(fileModel.path) },
                ...toolEntries(fileModel.path),
                { separator: true },
                ...(win.split ? [
                    { label: "Show on other side", icon: Icons.swapSides, enabled: win.otherModel !== null,
                      action: () => win.otherModel.navigate(fileModel.path) },
                    { label: "Swap sides", icon: Icons.swapSides, shortcut: keyOf("swapSides"), action: () => currentTab.swapSides() },
                    { label: win.comparing ? "Stop comparing" : "Compare sides", icon: Icons.compare, shortcut: keyOf("compare"), action: toggleCompare },
                    { label: "Close split view", icon: Icons.splitView, shortcut: keyOf("split"), action: toggleSplit },
                    { separator: true }
                ] : [
                    { label: "Split view", icon: Icons.splitView, shortcut: keyOf("split"), action: toggleSplit },
                    { separator: true }
                ]),
                { label: "Select all", icon: Icons.selectAll, shortcut: keyOf("selectAll"), action: () => fileModel.selectAll() },
                { label: win.thumbnails ? "Hide thumbnails" : "Show thumbnails", icon: Icons.fileImage,
                  action: () => win.thumbnails = !win.thumbnails },
                { label: fileModel.showHidden ? "Hide hidden files" : "Show hidden files",
                  icon: fileModel.showHidden ? Icons.eyeOff : Icons.eye, shortcut: keyOf("hidden"),
                  action: () => win.showHidden = !win.showHidden },
                { label: "Use this view everywhere", icon: Icons.grid, action: useViewEverywhere },
                { separator: true },
                { label: FileOps.canUndo ? FileOps.undoLabel : "Undo", icon: Icons.undo, shortcut: keyOf("undo"),
                  enabled: FileOps.canUndo, action: () => FileOps.undo() },
                ...(FileOps.canRedo ? [{ label: FileOps.redoLabel, icon: Icons.redo, shortcut: keyOf("redo"),
                                         action: () => FileOps.redo() }] : [])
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
              icon: singleDir ? Icons.folderOpen : Icons.openWith, shortcut: keyOf("open"),
              action: () => fileModel.activateSelection() },
            ...(fileModel.isGathered && single ? [{ label: "Open containing folder", icon: Icons.folderOpen,
                action: () => { fileModel.navigate(it.location); fileModel.selectWhenReady([it.filePath], false) } }] : []),
            { label: "Open in new tab", icon: Icons.newTab, shortcut: "Middle-click", enabled: singleDir,
              action: () => openTab(it.filePath, false) },
            { label: "Open with…", icon: Icons.fileApp, shortcut: keyOf("openWith"), action: () => openWithDialog.get().show(paths) },
            { label: "Quick look", icon: Icons.eye, shortcut: keyOf("quickLook"), enabled: single,
              action: () => openQuickLook() },
            { label: "Open in terminal", icon: Icons.terminal, shortcut: keyOf("terminal"), enabled: singleDir,
              action: () => FileOps.openTerminal(it.filePath) },
            { label: singleDir && Fs.isBookmarked(it.filePath) ? "Remove from bookmarks" : "Add to bookmarks",
              icon: Icons.bookmark, enabled: singleDir, action: () => toggleBookmark(it.filePath) },
            { separator: true },
            { label: "Cut", icon: Icons.cut, shortcut: keyOf("cut"), action: () => copySelection(true) },
            { label: "Copy", icon: Icons.copy, shortcut: keyOf("copy"), action: () => copySelection(false) },
            { label: "Paste into folder", icon: Icons.paste, enabled: singleDir && FileOps.canPaste,
              action: () => pasteInto(it.filePath) },
            ...(win.split ? [
                { label: "Copy to other side", icon: Icons.copy, shortcut: keyOf("copyOther"), enabled: win.otherIsFolder,
                  action: () => copyToOther(false) },
                { label: "Move to other side", icon: Icons.fileMove, shortcut: keyOf("moveOther"), enabled: win.otherIsFolder,
                  action: () => copyToOther(true) }
            ] : []),
            { separator: true },
            { label: single ? "Rename" : "Rename " + paths.length + " items…", icon: Icons.rename, shortcut: keyOf("rename"),
              action: renameSelection },
            { separator: true },
            ...(paths.every(p => FileOps.isArchive(p)) ? [
                { label: "Extract", icon: Icons.fileArchive, submenu: [
                    { label: "Extract here", icon: Icons.fileArchive, shortcut: keyOf("extractHere"), action: () => extract(paths, false, false) },
                    { label: single ? "Extract here and trash archive" : "Extract here and trash archives", icon: Icons.trash, shortcut: keyOf("extractTrash"),
                      action: () => extract(paths, false, true) },
                    { label: single ? "Extract to “" + it.name.replace(/(\.tar)?\.[^.]+$/, "") + "/”" : "Extract each to its own folder",
                      icon: Icons.newFolder, shortcut: keyOf("extractFolder"), action: () => extract(paths, true, false) }
                ] }
            ] : []),
            { label: "Compress…", icon: Icons.fileArchive, shortcut: keyOf("compress"),
              action: () => compressDialog.get().show(paths, fileModel.isGathered ? Fs.parent(paths[0]) : fileModel.path) },
            { label: single ? "Copy path" : "Copy paths", icon: Icons.link, shortcut: keyOf("copyPath"),
              action: () => Fs.copyText(paths.join("\n")) },
            { label: "Permissions…", icon: Icons.locked, shortcut: keyOf("permissions"), enabled: !fileModel.isTrash,
              action: () => permissionsDialog.get().show(paths) },
            ...(singleDir ? toolEntries(it.filePath) : []),
            { separator: true },
            ...actionEntries(paths, fileModel.isGathered ? Fs.parent(paths[0]) : fileModel.path),
            ...(fileModel.isRecent ? [{ label: "Remove from Recent", icon: Icons.close,
                                        action: () => Fs.removeRecent(paths) }] : []),
            { label: "Move to Trash", icon: Icons.trash, shortcut: keyOf("trash"), action: trashSelection },
            { label: "Delete permanently", icon: Icons.deleteForever, shortcut: keyOf("deleteForever"), danger: true,
              action: deleteSelection }
        ])
    }

    Connections {
        target: FileOps
        function onConflict(id, info) { conflictDialog.get().ask(id, info) }
        // Some items belong to someone else: offer to do those as administrator.
        function onPermissionsDone(changed, needAdmin, error) {
            if (needAdmin.length) {
                const d = permissionsDialog.get()
                confirmDialog.get().ask(needAdmin.length === 1 ? "Change “" + Fs.fileName(needAdmin[0]) + "” as administrator?"
                                                          : "Change " + needAdmin.length + " items as administrator?",
                                  "They belong to another user (or are inside something that does), so this needs the administrator password.",
                                  "Continue", () => FileOps.changePermissionsAsAdmin(needAdmin,
                                      d.mode !== d.start.mode || d.start.mixed || d.recursive ? d.mode : -1,
                                      d.owner !== d.start.owner ? d.owner : "", d.group !== d.start.group ? d.group : "",
                                      d.recursive))
                confirmDialog.get().icon = Icons.locked
            } else if (error) {
                snackbar.show(error, false, true)
            } else if (changed) {
                previewPane.reload()
                snackbar.show("Permissions changed", false, false)
            }
        }
        function onMessage(text, undoable, isError) { snackbar.show(text, undoable, isError) }
        function onPassphraseNeeded(archives, dest, intoFolder, retry, trashArchive) {
            win.pendingExtract = { archives: archives, dest: dest, intoFolder: intoFolder, trashArchive: trashArchive }
            archivePass.get().ask("archive", archives.length === 1 ? Fs.fileName(archives[0]) : archives.length + " archives", retry)
        }
        // An undo makes the snackbar's own Undo stale.
        function onUndoChanged() { if (snackbar.undoable) snackbar.hide() }
        function onJobDone(id, kind, dest, created) {
            if (kind === "trash") { usageDialog.item?.checkGone(); duplicatesDialog.item?.forget() }
            else if (kind === "restore") { usageDialog.item?.rescan(); duplicatesDialog.item?.rescan() }
            for (let i = 0; i < tabRepeater.count; ++i) if (tabRepeater.itemAt(i)) tabRepeater.itemAt(i).filesChanged()
            sidebar.refreshTrash()
            if (win.fileModel.isSearch) { win.fileModel.pruneMissing(); return }
            if (win.fileModel.isRecent) { win.fileModel.refresh(); return }
            // Select what just arrived in the folder you're looking at.
            if (kind !== "trash" && kind !== "delete" && kind !== "restore" && created.length) {
                if (dest === fileModel.path) fileModel.selectWhenReady(created, false)
                else if (win.otherModel && dest === win.otherModel.path) win.otherModel.selectWhenReady(created, false)
            }
        }
    }
    Connections {
        target: Apps
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }
    Component.onCompleted: {
        ColorScheme.refresh()
        restoreTabs()
        if (pickerMode) setupPicker()
    }

    // ------------------------------------------------------------ keyboard

    property string typeAhead: ""
    Timer { id: typeAheadReset; interval: 900; onTriggered: win.typeAhead = "" }

    // Keys go to commands through Shortcuts, so all of them can be changed in Settings. What
    // isn't here is run the way the command palette does it.
    // The view or one of its items (the views pass focus on to the current one), but not a name
    // that's being edited there.
    readonly property bool filesFocused: !!currentView && currentView.activeFocus && !(activeFocusItem instanceof TextInput)
    function runCommand(id) {
        if (id.startsWith("tab")) {
            const n = Number(id.slice(3))
            if (n === 9) currentIndex = tabsModel.count - 1 // last, like browsers
            else if (n <= tabsModel.count) currentIndex = n - 1
            return
        }
        switch (id) {
        case "open":
            // Picker: Enter with nothing selected takes this folder (folder pickers) or saves.
            if (pickerMode && (fileModel.selectionCount === 0 || pickKind !== "open")) pickAccept()
            else fileModel.activateSelection()
            return
        case "quickLook": openQuickLook(); return
        case "cut": copySelection(true); return
        case "copy": copySelection(false); return
        case "paste": pasteInto(fileModel.path); return
        case "rename": renameSelection(); return
        case "trash": if (fileModel.isTrash) deleteSelection(); else trashSelection(); return
        case "deleteForever": deleteSelection(); return
        case "undo": FileOps.undo(); return
        case "redo": FileOps.redo(); return
        case "selectAll": fileModel.selectAll(); return
        case "newFolder": newFolder(); return
        case "newFile": newFile(""); return
        case "contextMenu": menuAtCurrent(); return
        case "back": fileModel.back(); return
        case "forward": fileModel.forward(); return
        case "up": fileModel.up(); return
        case "home": fileModel.navigate(Fs.homePath); return
        case "location": pathBar.edit(); return
        case "search": search.activate(); return
        case "refresh": fileModel.refresh(); currentTab.filesChanged(); return
        case "bookmark": if (!fileModel.isTrash && !fileModel.isRecent) toggleBookmark(fileModel.path); return
        case "newTab": openTab(fileModel.path, true); return
        case "closeTab": closeTab(currentIndex); return
        case "reopenTab": reopenTab(); return
        case "nextTab": cycleTab(1); return
        case "prevTab": cycleTab(-1); return
        case "split": toggleSplit(); return
        case "switchSide": if (currentTab) currentTab.switchSide(); return
        case "compare": toggleCompare(); return
        case "copyOther": copyToOther(false); return
        case "moveOther": copyToOther(true); return
        case "grid": setView(fileModel.path, { mode: "grid" }); return
        case "listView": setView(fileModel.path, { mode: "list" }); return
        case "zoomIn": zoom(1); return
        case "zoomOut": zoom(-1); return
        case "zoomReset": zoom(0); return
        case "hidden": showHidden = !showHidden; return
        case "details": previewOpen = !previewOpen; return
        case "sidebar": sidebarOpen = !sidebarOpen; return
        case "palette": palette.get().show(); return
        case "settings": settingsDialog.get().show(); return
        case "quit": close(); return
        }
        const c = paletteCommands().find(x => x.id === id)
        if (c) c.run()
        else if (!/^(sort|group)\d/.test(id)) // those are missing when it's that way already
            snackbar.show("“" + Array.from(Shortcuts.commands).find(x => x.id === id).label + "” doesn't work here", false, false)
    }
    function runActionKey(a) {
        const sel = fileModel.selectedPaths()
        const on = sel.length ? sel : [fileModel.path]
        if (pickerMode || fileModel.isTrash || (!sel.length && fileModel.isGathered)
                || !Actions.forPaths(on).some(x => x.id === a.id)) {
            snackbar.show("“" + a.name + "” doesn't work on " + (sel.length ? "what's selected" : "this folder"), false, false)
            return
        }
        runAction(a, on, fileModel.isGathered ? Fs.parent(on[0]) : fileModel.path)
    }
    function keyWorks(filesOnly, types) {
        return (!filesOnly || filesFocused) && (!types || typeAhead === "")
    }
    // A fixed number of Shortcuts that take on whatever keys there are: ones made anew after a
    // change would share their key with the old ones for a while, and then neither works
    // (Qt 6.4). It's room for three keys per command.
    Instantiator {
        model: Shortcuts.commands.length * 3
        delegate: Shortcut {
            required property int index
            readonly property var binding: Shortcuts.bindings[index] || null
            sequence: binding ? binding.key : ""
            enabled: binding !== null && win.keyWorks(binding.filesOnly, binding.types)
            onActivated: win.runCommand(binding.id)
        }
    }
    // Custom actions. A command's key wins, should one be in actions.json too.
    readonly property var actionKeys: {
        const taken = Array.from(Shortcuts.bindings).map(b => b.key)
        return Array.from(Actions.list).filter(a => a.shortcut && !taken.includes(a.shortcut))
    }
    Instantiator {
        model: 100
        delegate: Shortcut {
            required property int index
            readonly property var action: win.actionKeys[index] || null
            sequence: action ? action.shortcut : ""
            enabled: action !== null && win.keyWorks(Shortcuts.filesOnly(sequence), Shortcuts.types(sequence))
            onActivated: win.runActionKey(action)
        }
    }
    Connections {
        target: Shortcuts
        function onMessage(text, isError) { snackbar.show(text, false, isError) }
    }

    function menuAtCurrent() {
        const v = currentView
        const i = v.currentIndex >= 0 ? v.currentIndex : fileModel.firstSelectedIndex()
        const item = i >= 0 ? v.itemAtIndex(i) : null
        if (item) {
            if (!fileModel.isSelected(i)) fileModel.select(i, FileModel.Replace)
            const p = item.mapToItem(null, item.width / 2, item.height / 2)
            openContextMenu(i, p.x, p.y)
        } else {
            openContextMenu(-1, v.width / 2, v.height / 3)
        }
    }

    // What no command took.
    function handleKey(event) {
        const v = win.currentView
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
        if (event.key === Qt.Key_Escape) {
            if (search.text.length) search.dismiss()
            else if (pickerMode && fileModel.selectionCount === 0) cancelPick()
            else fileModel.clearSelection()
            event.accepted = true
            return
        }
        // Type-ahead: jump to the first entry starting with what you type.
        if (event.text.length === 1 && event.text.trim().length === 1 && v) {
            win.typeAhead += event.text
            typeAheadReset.restart()
            const from = win.typeAhead.length === 1 ? v.currentIndex + 1 : Math.max(0, v.currentIndex)
            const i = fileModel.indexOfPrefix(win.typeAhead, from)
            if (i >= 0) v.moveTo(i, null)
            event.accepted = true
        }
    }


    // ---------------------------------------------------------------- command palette

    // Everything the palette can run right now. Things that need a selection only appear
    // with one; labels follow the state ("Show hidden files" / "Hide hidden files").
    function paletteCommands() {
        const sel = fileModel.selectedPaths()
        const n = sel.length
        const trash = fileModel.isTrash
        const first = n ? fileModel.get(fileModel.indexOfPath(sel[0])) : ({})
        const singleDir = n === 1 && first.isDir
        const here = fileModel.isGathered ? (n ? Fs.parent(sel[0]) : fileModel.path) : fileModel.path
        const c = []
        const add = (id, label, icon, run, extra) => c.push(Object.assign({ id: id, label: label, icon: icon, run: run, shortcut: keyOf(id) }, extra || {}))

        // Selection
        if (n) {
            add("open", n === 1 ? "Open “" + first.name + "”" : "Open " + n + " items", singleDir ? Icons.folderOpen : Icons.openWith,
                () => fileModel.activateSelection())
            if (!trash) {
                add("openWith", "Open with…", Icons.fileApp, () => openWithDialog.get().show(sel), { keywords: "application app" })
                if (n === 1) add("quickLook", "Quick look", Icons.eye, openQuickLook, { keywords: "preview" })
                add("rename", n === 1 ? "Rename" : "Rename " + n + " items…", Icons.rename, renameSelection, { keywords: "batch" })
                add("cut", "Cut", Icons.cut, () => copySelection(true))
                add("copy", "Copy", Icons.copy, () => copySelection(false))
                add("copyPath", n === 1 ? "Copy path" : "Copy paths", Icons.link, () => Fs.copyText(sel.join("\n")))
                add("compress", "Compress…", Icons.fileArchive, () => compressDialog.get().show(sel, here), { keywords: "zip archive 7z tar" })
                if (sel.every(p => FileOps.isArchive(p))) {
                    add("extractHere", "Extract here", Icons.fileArchive, () => extract(sel, false, false), { keywords: "unzip unpack" })
                    add("extractTrash", n === 1 ? "Extract here and trash archive" : "Extract here and trash archives", Icons.fileArchive,
                        () => extract(sel, false, true), { keywords: "unzip unpack delete remove" })
                    add("extractFolder", "Extract to a folder", Icons.newFolder, () => extract(sel, true, false), { keywords: "unzip unpack" })
                }
                add("permissions", "Permissions…", Icons.locked, () => permissionsDialog.get().show(sel), { keywords: "chmod chown owner access" })
                if (singleDir) add("openTab", "Open in new tab", Icons.newTab, () => openTab(first.filePath, false))
                if (win.split && win.otherIsFolder) {
                    add("copyOther", "Copy to other side", Icons.copy, () => copyToOther(false))
                    add("moveOther", "Move to other side", Icons.fileMove, () => copyToOther(true))
                }
                add("trash", "Move to Trash", Icons.trash, trashSelection, { keywords: "remove delete" })
            } else {
                add("restore", "Restore from Trash", Icons.undo, restoreSelection)
            }
            add("deleteForever", "Delete permanently", Icons.deleteForever, deleteSelection, { keywords: "remove" })
            add("clearSelection", "Clear selection", Icons.close, () => fileModel.clearSelection(), { shortcut: "Esc" })
        }

        // The user's own actions, for the selection or else this folder
        if (!pickerMode && !trash && (n || !fileModel.isGathered)) {
            const on = n ? sel : [fileModel.path]
            for (const a of Actions.forPaths(on))
                add("action:" + a.id, a.name, Icons[a.icon] || Icons.flash, () => runAction(a, on, here),
                    { shortcut: Shortcuts.pretty(a.shortcut || ""), keywords: "custom action command" })
        }
        if (!pickerMode) add("newAction", "New custom action…", Icons.flash, () => actionDialog.get().show(), { keywords: "command script menu" })

        // This folder
        if (!pickerMode && !trash && (singleDir || !fileModel.isGathered)) {
            const where = singleDir ? first.filePath : fileModel.path
            add("diskUsage", "Disk usage of “" + Fs.displayName(where) + "”", Icons.chart, () => usageDialog.get().show(where), { keywords: "space size big large biggest treemap free" })
            add("duplicates", "Find duplicates in “" + Fs.displayName(where) + "”", Icons.duplicates, () => duplicatesDialog.get().show(where), { keywords: "same copies identical space free" })
        }
        if (!trash && !fileModel.isGathered) {
            add("newFolder", "New folder", Icons.newFolder, newFolder, { keywords: "create directory mkdir" })
            add("newFile", "New file", Icons.newFile, () => newFile(""), { keywords: "create touch" })
            for (const t of FileOps.templates())
                add("newTemplate:" + t.name, "New " + t.name, Icons.newFile, () => newFile(t.path), { keywords: "create template" })
            if (FileOps.canPaste) add("paste", "Paste", Icons.paste, () => pasteInto(fileModel.path))
            add("terminal", "Open in terminal", Icons.terminal, () => FileOps.openTerminal(fileModel.path), { keywords: "shell console" })
            add("bookmark", Fs.isBookmarked(fileModel.path) ? "Remove bookmark" : "Bookmark this folder", Icons.bookmark,
                () => toggleBookmark(fileModel.path), { keywords: "favourite favorite" })
            add("copyFolderPath", "Copy folder path", Icons.link, () => Fs.copyText(fileModel.path))
        }
        if (fileModel.count) add("selectAll", "Select all", Icons.selectAll, () => fileModel.selectAll())
        if (FileOps.canUndo) add("undo", FileOps.undoLabel, Icons.undo, () => FileOps.undo())
        if (FileOps.canRedo) add("redo", FileOps.redoLabel, Icons.redo, () => FileOps.redo())
        if (FileOps.jobs.count > 0) {
            add("pauseAll", "Pause everything that's running", Icons.pause, () => FileOps.setAllPaused(true), { keywords: "copy move jobs stop" })
            add("resumeAll", "Continue everything that's paused", Icons.play, () => FileOps.setAllPaused(false), { keywords: "copy move jobs resume" })
        }
        add("verify", win.verifyCopies ? "Stop checking copies" : "Check copies after copying", Icons.shieldCheck,
            () => win.verifyCopies = !win.verifyCopies, { keywords: "verify compare checksum" })
        if (fileModel.isRecent) {
            if (n) add("forgetRecent", "Remove from Recent", Icons.close, () => Fs.removeRecent(sel), { keywords: "history forget" })
            add("clearRecent", "Clear recent files…", Icons.deleteForever, clearRecent, { keywords: "history forget" })
        }
        if (trash) add("emptyTrash", "Empty Trash", Icons.deleteForever, emptyTrash)
        add("search", "Search", Icons.search, () => search.activate(), { keywords: "find" })
        add("refresh", "Reload", Icons.refresh, () => fileModel.refresh(), { keywords: "refresh" })

        // Going places
        add("back", "Back", Icons.back, () => fileModel.back())
        add("forward", "Forward", Icons.forward, () => fileModel.forward())
        add("up", "Up to the parent folder", Icons.up, () => fileModel.up())
        add("home", "Go home", Icons.home, () => fileModel.navigate(Fs.homePath))
        add("location", "Type a location", Icons.pencil, () => pathBar.edit(), { keywords: "path address go to" })
        if (Drives.canConnect) add("connect", "Connect to server…", Icons.lanConnect, () => connectDialog.get().show(),
                                   { keywords: "network smb sftp ssh ftp webdav nfs share samba nas" })

        // Tabs
        add("newTab", "New tab", Icons.newTab, () => openTab(fileModel.path, true))
        if (tabsModel.count > 1) {
            add("closeTab", "Close tab", Icons.close, () => closeTab(currentIndex))
            add("nextTab", "Next tab", Icons.forward, () => cycleTab(1))
            add("prevTab", "Previous tab", Icons.back, () => cycleTab(-1))
        }
        add("reopenTab", "Reopen closed tab", Icons.undo, reopenTab)

        // View
        add("grid", "Grid view", Icons.grid, () => setView(fileModel.path, { mode: "grid" }), { keywords: "icons" })
        add("listView", "List view", Icons.list, () => setView(fileModel.path, { mode: "list" }), { keywords: "details" })
        add("zoomIn", "Zoom in", Icons.zoomIn, () => zoom(1), { keywords: "bigger larger" })
        add("zoomOut", "Zoom out", Icons.minus, () => zoom(-1), { keywords: "smaller" })
        add("zoomReset", "Reset zoom", Icons.zoomIn, () => zoom(0))
        add("hidden", win.showHidden ? "Hide hidden files" : "Show hidden files", win.showHidden ? Icons.eyeOff : Icons.eye,
            () => win.showHidden = !win.showHidden, { keywords: "dotfiles" })
        add("thumbs", win.thumbnails ? "Hide thumbnails" : "Show thumbnails", Icons.fileImage,
            () => win.thumbnails = !win.thumbnails, { keywords: "previews pictures" })
        add("details", win.previewOpen ? "Hide details pane" : "Show details pane", Icons.sidePanel,
            () => win.previewOpen = !win.previewOpen, { keywords: "info preview panel" })
        add("viewEverywhere", "Use this view everywhere", Icons.grid, useViewEverywhere, { keywords: "default layout sort size all every folder" })
        if (remembersView(fileModel.path) && folderViews[fileModel.path])
            add("viewReset", "Reset this folder's view", Icons.undo, () => forgetView(fileModel.path), { keywords: "default layout sort size" })
        add("sidebar", win.sidebarOpen ? "Hide sidebar" : "Show sidebar", Icons.sidebarLeft,
            () => win.sidebarOpen = !win.sidebarOpen, { keywords: "places panel" })
        add("split", win.split ? "Close split view" : "Split view", Icons.splitView, toggleSplit, { keywords: "dual pane two" })
        if (win.split) {
            add("switchSide", "Switch to the other side", Icons.swapSides, () => currentTab.switchSide())
            add("swapSides", "Swap sides", Icons.swapSides, () => currentTab.swapSides())
            add("compare", win.comparing ? "Stop comparing the sides" : "Compare the sides", Icons.compare, toggleCompare,
                { keywords: "differences diff sync backup folders" })
            if (win.comparing && !currentTab.compare.running && currentTab.compare.count > 0)
                add("copyDiff", "Copy differences…", Icons.compare, () => compareDialog.get().show(currentTab.compare, currentTab.activeSide),
                    { keywords: "sync backup missing newer" })
        }
        const sortNames = ["name", "size", "modified date", "type"]
        for (let k = 0; k < 4; ++k)
            if (fileModel.sortKey !== k)
                add("sort" + k, "Sort by " + sortNames[k], Icons.sort, () => setView(fileModel.path, { sortKey: k }), { keywords: "order" })
        add("sortDir", fileModel.sortAscending ? "Sort descending" : "Sort ascending",
            fileModel.sortAscending ? Icons.sortDesc : Icons.sortAsc,
            () => setView(fileModel.path, { sortAscending: !fileModel.sortAscending }), { keywords: "order reverse" })
        const groupNames = ["Stop grouping", "Group by date", "Group by type"]
        for (let k = 0; k < 3; ++k)
            if (fileModel.groupBy !== k)
                add("group" + k, groupNames[k], Icons.sort, () => setView(fileModel.path, { groupBy: k }), { keywords: "group headings sections" })

        // Kansio
        add("settings", "Settings", Icons.settings, () => settingsDialog.get().show(), { keywords: "preferences options theme" })
        add("shortcuts", "Keyboard shortcuts", Icons.keyboard, () => shortcutsDialog.get().show(), { keywords: "keys hotkeys bindings change" })
        if (!pickerMode) add("quit", "Quit Kansio", Icons.close, () => win.close(), { keywords: "exit close" })
        return c
    }

    // Places, bookmarks, drives and recent servers, to jump to by name.
    function palettePlaces() {
        const out = []
        for (const p of Fs.places())
            out.push({ kind: "place", label: p.name, detail: p.path, icon: p.kind === "recent" ? Icons.history : Icons.folder, path: p.path })
        for (const b of Fs.bookmarks())
            out.push({ kind: "bookmark", label: b.name, detail: b.path, icon: Icons.bookmark, path: b.path })
        for (const d of Fs.drives())
            out.push({ kind: "drive", label: d.name, detail: d.path, icon: Icons.harddisk, path: d.path })
        for (const r of Drives.recentServers())
            out.push({ kind: "server", label: r.label, detail: r.uri, icon: Icons.serverNet, uri: r.uri })
        return out
    }

    Lazy {
        id: palette
        host: win.contentItem
        CommandPalette {
            commandSource: win.paletteCommands
            placeSource: win.palettePlaces
            fileSource: () => win.fileModel.names()
            fileInfo: (i) => win.fileModel.get(i)
            onRunCommand: (cmd) => cmd.run()
            onGoTo: (p) => fileModel.navigate(p)
            onConnectTo: (uri) => Drives.connectToServer(uri)
            onRevealIndex: (i, open) => {
                const v = win.currentView
                fileModel.select(i, FileModel.Replace)
                if (v) v.moveTo(i, null)
                if (open) fileModel.activateSelection()
            }
            onClosed: win.focusView()
        }
    }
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
        width: win.sidebarOpen ? 236 : 0
        clip: true
        Behavior on width {
            NumberAnimation {
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
        currentPath: fileModel.path
        onNavigateTo: (p) => fileModel.navigate(p)
        onOpenInNewTab: (p) => win.openTab(p, false)
        onDropOn: (urls, p) => win.handleDrop(urls, p)
        onDriveClicked: (id) => win.openDrive(id)
        onConnectRequested: connectDialog.get().show()
        onDriveEject: (id) => {
            const d = Drives.get(id)
            if (d.canEject) win.ejectDrive(id); else win.unmountDrive(id)
        }
        onDriveMenu: (id, x, y) => win.openDriveMenu(id, x, y)
        onSystemMenu: (p, x, y) => contextMenu.openAt(x, y, [
            { label: "Open", icon: Icons.folderOpen, action: () => win.fileModel.navigate(p) },
            { label: "Open in new tab", icon: Icons.newTab, shortcut: "Middle-click", action: () => win.openTab(p, false) },
            { label: "Open in terminal", icon: Icons.terminal, shortcut: keyOf("terminal"), action: () => FileOps.openTerminal(p) },
            ...(win.pickerMode ? [] : [{ separator: true }, ...win.toolEntries(p)])
        ])
        onBookmarkMenu: (p, n, x, y) => win.openBookmarkMenu(p, n, x, y)
        onPlaceMenu: (p, x, y) => contextMenu.openAt(x, y, [
            { label: "Open", icon: Icons.folderOpen, action: () => win.fileModel.navigate(p) },
            { label: "Open in new tab", icon: Icons.newTab, shortcut: "Middle-click", action: () => win.openTab(p, false) },
            ...(p.startsWith("recent:") ? [{ separator: true },
                { label: "Clear recent files…", icon: Icons.deleteForever, danger: true, action: win.clearRecent }] : [])
        ])
        dragActive: win.currentView ? win.currentView.dragging : false
    }

    Rectangle {
        id: panel
        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 8
        anchors.leftMargin: win.sidebarOpen ? 0 : 8
        Behavior on anchors.leftMargin { NumberAnimation { duration: Theme.durSpatial } }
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

            // Holds the nav buttons while the sidebar is closed.
            Item {
                id: toolbarNav
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                height: 44
                // nav sits at a fixed spot (x 10) that is 8px left of this item while
                // the sidebar is hidden, so reserve its width minus that overlap.
                width: win.sidebarOpen ? 0 : nav.width
                Behavior on width {
                    NumberAnimation {
                        duration: Theme.durSpatial
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.curveSpatial
                    }
                }
            }

            // Fixed to the window's top-left corner, above the sidebar and the panel, so the
            // buttons never move when the sidebar opens or closes. The sidebar header and the
            // toolbar both centre on y 40.
            Row {
                id: nav
                parent: sidebar.parent
                x: 10
                y: 40 - height / 2
                z: 50
                spacing: 2
                IconButton {
                    icon: Icons.sidebarLeft
                    tip: win.sidebarOpen ? "Hide sidebar" : "Show sidebar"
                    command: "sidebar"
                    onClicked: win.sidebarOpen = !win.sidebarOpen
                }
                IconButton { icon: Icons.back; tip: "Back"; command: "back"; enabled: fileModel.canGoBack; onClicked: fileModel.back() }
                IconButton { icon: Icons.forward; tip: "Forward"; command: "forward"; enabled: fileModel.canGoForward; onClicked: fileModel.forward() }
                IconButton { icon: Icons.up; tip: "Parent folder"; command: "up"; enabled: fileModel.canGoUp; onClicked: fileModel.up() }
            }
            PathBar {
                id: pathBar
                anchors.left: toolbarNav.right
                anchors.right: search.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                path: fileModel.path
                onNavigateTo: (p) => fileModel.navigate(p)
                onDropOn: (urls, p) => win.handleDrop(urls, p)
                onEditFinished: if (win.currentView) win.currentView.forceActiveFocus()
                onConnectTo: (uri) => Drives.connectToServer(uri)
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
                            icon: Icons.grid; tip: "Grid"; command: "grid"
                            checked: win.view.mode === "grid"
                            onClicked: win.setView(win.fileModel.path, { mode: "grid" })
                        }
                        IconButton {
                            size: 36; iconSize: 18
                            icon: Icons.list; tip: "List"; command: "listView"
                            checked: win.view.mode === "list"
                            onClicked: win.setView(win.fileModel.path, { mode: "list" })
                        }
                    }
                }

                IconButton {
                    icon: fileModel.showHidden ? Icons.eye : Icons.eyeOff
                    tip: fileModel.showHidden ? "Hide hidden files" : "Show hidden files"
                    command: "hidden"
                    checked: fileModel.showHidden
                    onClicked: win.showHidden = !win.showHidden
                }
                IconButton {
                    icon: Icons.splitView
                    tip: win.split ? "Close split view" : "Split view"
                    command: "split"
                    checked: win.split
                    onClicked: win.toggleSplit()
                }
                IconButton {
                    icon: Icons.sidePanel
                    tip: win.previewOpen ? "Hide details" : "Show details"
                    command: "details"
                    checked: win.previewOpen
                    onClicked: win.previewOpen = !win.previewOpen
                }
                IconButton {
                    id: sortButton
                    icon: fileModel.sortAscending ? Icons.sortAsc : Icons.sortDesc
                    tip: sortMenu.visible ? "" : "Sort and group"
                    checked: sortMenu.visible
                    onClicked: sortMenu.visible ? sortMenu.close() : sortMenu.open()

                    SortMenu {
                        id: sortMenu
                        y: sortButton.height + 6
                        x: sortButton.width - width
                        sortKey: fileModel.sortKey
                        ascending: fileModel.sortAscending
                        onSortKeyPicked: (k) => win.setView(win.fileModel.path, { sortKey: k })
                        onAscendingPicked: (a) => win.setView(win.fileModel.path, { sortAscending: a })
                        groupBy: fileModel.groupBy
                        onGroupPicked: (g) => win.setView(win.fileModel.path, { groupBy: g })
                    }
                }
                IconButton {
                    icon: Icons.settings
                    tip: "Settings"
                    command: "settings"
                    checked: settingsDialog.opened
                    onClicked: settingsDialog.get().show()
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
            visible: search.open && !win.fileModel.isTrash && !win.fileModel.isRecent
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
            anchors.bottom: pickerBar.visible ? pickerBar.top : parent.bottom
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
                        required initialPath2
                        required initialSide
                        required property int index
                        anchors.fill: parent
                        current: index === win.currentIndex
                        viewFor: win.viewFor
                        thumbnails: win.thumbnails
                        showHidden: win.showHidden
                        gitStatus: win.gitStatus
                        filter: current && !win.deepSearch ? search.text : ""
                        holdFocus: pathBar.editing || search.open || pickerBar.nameFocused
                        pickMode: win.pickerMode
                        pickPatterns: win.pickPatterns
                        dirsOnly: win.pickFolder
                        trashDays: win.trashDays
                        onFilesPicked: (paths) => win.filesPicked(paths)
                        onKeyFallback: (e) => win.handleKey(e)
                        onContextMenu: (i, x, y) => win.openContextMenu(i, x, y)
                        onRenameError: (msg) => snackbar.show(msg, false, true)
                        onDropRequested: (urls, dest) => win.handleDrop(urls, dest)
                        onZoomRequested: (st, path) => win.zoom(st, path)
                        onOpenInNewTab: (p) => win.openTab(p, false)
                        onEmptyTrashRequested: win.emptyTrash()
                        onSortEdited: (k, a, path) => win.setView(path, { sortKey: k, sortAscending: a })
                        onLayoutChanged: win.saveSession()
                        onCompareReviewRequested: compareDialog.get().show(compare, activeSide)
                        onMessage: (text) => snackbar.show(text, false, true)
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
                onOpenWithRequested: (paths) => openWithDialog.get().show(paths)
                onPermissionsRequested: (paths) => permissionsDialog.get().show(paths)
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

        PickerBar {
            id: pickerBar
            visible: win.pickerMode
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: visible ? implicitHeight : 0
            kind: win.pickKind || "open"
            summary: win.pickSummary
            acceptText: win.pickAcceptText
            acceptEnabled: win.pickCanAccept
            filters: win.pickerMode ? win.picker.filters : []
            filterIndex: win.pickFilterIndex
            choices: win.pickerMode ? (win.picker.choices || []) : []
            choiceValues: win.pickChoiceValues
            onAccepted: win.pickAccept()
            onCancelled: win.cancelPick()
            onFilterMenuRequested: (x, y) => win.openFilterMenu(x, y)
            onChoiceMenuRequested: (i, x, y) => win.openChoiceMenu(i, x, y)
            onChoiceToggled: (i) => win.toggleChoice(i)
        }

        StatusPill {
            anchors.left: parent.left
            anchors.bottom: pickerBar.visible ? pickerBar.top : parent.bottom
            anchors.margins: 14
            model: fileModel
            git: win.currentTab && win.currentTab.activePane ? win.currentTab.activePane.git : null
        }

        JobsPanel {
            id: jobsPanel
            anchors.right: parent.right
            anchors.bottom: pickerBar.visible ? pickerBar.top : parent.bottom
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

    Lazy {
        id: quickLook
        host: win.contentItem
        QuickLook {
            autoplay: win.autoplay
            onStep: (dx, dy) => win.quickLookStep(dx, dy)
            onOpenRequested: win.fileModel.activateSelection()
            onOpenWithRequested: (p) => openWithDialog.get().show([p])
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: inputDialog
        host: win.contentItem
        InputDialog {
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: archivePass
        host: win.contentItem
        PasswordDialog {
            actionText: "Open"
            promptText: "This archive is password protected."
            onAccepted: (id, pass) => {
                const x = win.pendingExtract
                if (x) FileOps.extract(x.archives, x.dest, x.intoFolder, pass, x.trashArchive)
            }
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: permissionsDialog
        host: win.contentItem
        PermissionsDialog {
            onPickRequested: (items, x, y) => contextMenu.openAt(x, y, items)
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: settingsDialog
        host: win.contentItem
        SettingsDialog {
            app: win
            onEditAction: (a) => actionDialog.get().show(a)
            onShortcutsRequested: shortcutsDialog.get().show()
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: shortcutsDialog
        host: win.contentItem
        ShortcutsDialog {
            onClosed: win.focusView()
            onResetAllRequested: confirmDialog.get().ask("Reset all shortcuts?", "Every command gets its default keys back. "
                + "Custom actions keep theirs, unless a command needs the key.", "Reset",
                () => { Shortcuts.resetAll(); dropClashes() })
        }
    }
    Lazy {
        id: actionDialog
        host: win.contentItem
        ActionDialog {
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: usageDialog
        host: win.contentItem
        DiskUsageDialog {
            onShowRequested: (p) => { close(); win.showInFolder(p) }
            onOpenRequested: (p) => Apps.openWithDefaults([p])
            onTrashRequested: (p) => FileOps.trash([p])
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: compareDialog
        host: win.contentItem
        CompareDialog {
            keepReplaced: win.boolSetting("compare/keepReplaced", true)
            onKeepReplacedChanged: Fs.setSetting("compare/keepReplaced", keepReplaced)
            onShowRequested: (rel) => { close(); win.currentTab.reveal(rel) }
            onCopyRequested: (plan, keep) => {
                if (plan.pairs.length || plan.extras.length) FileOps.copyDifferences(plan.pairs, plan.extras, keep)
                if (plan.skipped) {
                    snackbar.show((plan.skipped === 1 ? "1 item has" : plan.skipped + " items have") + " changed since the comparison, so "
                                  + (plan.skipped === 1 ? "it was" : "they were") + " left alone", false, true)
                    win.currentTab.filesChanged()
                }
            }
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: duplicatesDialog
        host: win.contentItem
        DuplicatesDialog {
            showHidden: win.showHidden
            onShowRequested: (p) => { close(); win.showInFolder(p) }
            onTrashRequested: (paths) => {
                if (paths.length) FileOps.trash(paths)
                else snackbar.show("Those files have changed since they were compared. Look again first", false, true)
            }
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: compressDialog
        host: win.contentItem
        CompressDialog {
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: batchRename
        host: win.contentItem
        BatchRenameDialog {
            onRenamed: (newPaths) => {
                if (win.fileModel.isSearch) win.fileModel.pruneMissing()
                else if (win.fileModel.isRecent) win.fileModel.refresh()
                else win.fileModel.selectWhenReady(newPaths, false)
            }
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: connectDialog
        host: win.contentItem
        ConnectDialog {
            onClosed: win.focusView()
        }
    }
    Lazy { id: serverLogin; host: win.contentItem; ServerLoginDialog {} }
    Lazy { id: serverQuestion; host: win.contentItem; ServerQuestionDialog {} }
    Lazy {
        id: passwordDialog
        host: win.contentItem
        PasswordDialog {
            onAccepted: (id, pass) => { win.pendingDriveOpen = id; Drives.unlock(id, pass) }
        }
    }
    Lazy {
        id: openWithDialog
        host: win.contentItem
        OpenWithDialog {
            onClosed: win.focusView()
        }
    }
    ContextMenu {
        id: contextMenu
        onClosed: if (win.currentView && !win.currentView.renamingPath) win.focusView()
    }
    Lazy {
        id: conflictDialog
        host: win.contentItem
        ConflictDialog {
            onClosed: win.focusView()
        }
    }
    Lazy {
        id: confirmDialog
        host: win.contentItem
        ConfirmDialog {
            onClosed: win.focusView()
        }
    }
}
