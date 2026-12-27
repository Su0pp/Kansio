pragma Singleton
import QtQuick

// Material Design glyphs from JetBrainsMono Nerd Font (nf-md-*), and the
// mapping from file types to glyph + accent colour.
QtObject {
    function g(cp) { return String.fromCodePoint(cp) }

    // UI
    readonly property string back:        g(0xF004D)
    readonly property string forward:     g(0xF0054)
    readonly property string up:          g(0xF005D)
    readonly property string downArrow:   g(0xF0045)
    readonly property string search:      g(0xF0349)
    readonly property string close:       g(0xF0156)
    readonly property string grid:        g(0xF0570)
    readonly property string list:        g(0xF0279)
    readonly property string eye:         g(0xF0208)
    readonly property string eyeOff:      g(0xF0209)
    readonly property string codeTags:    g(0xF0174)
    readonly property string serverNet:   g(0xF048D)
    readonly property string lanConnect:  g(0xF0318)
    readonly property string account:     g(0xF0004)
    readonly property string play:        g(0xF040A)
    readonly property string pause:       g(0xF03E4)
    readonly property string volumeHigh:  g(0xF057E)
    readonly property string volumeLow:   g(0xF057F)
    readonly property string volumeOff:   g(0xF0581)
    readonly property string history:     g(0xF02DA)
    readonly property string branch:      g(0xF062C)
    readonly property string flash:       g(0xF0241)
    readonly property string wand:        g(0xF0068)
    readonly property string send:        g(0xF048A)
    readonly property string sort:        g(0xF04BA)
    readonly property string sortAsc:     g(0xF04BC)
    readonly property string sortDesc:    g(0xF04BD)
    readonly property string refresh:     g(0xF0450)
    readonly property string chevron:     g(0xF0142)
    readonly property string check:       g(0xF012C)
    readonly property string keyboard:    g(0xF030C)
    readonly property string pencil:      g(0xF03EB)
    readonly property string alert:       g(0xF05D6)
    readonly property string emptyFolder: g(0xF0256)
    readonly property string noResults:   g(0xF0969)
    readonly property string locked:      g(0xF0341)
    readonly property string link:        g(0xF0339)
    readonly property string eject:       g(0xF01EA)
    readonly property string plus:        g(0xF0415)
    readonly property string sidePanel:   g(0xF06FE)
    readonly property string sidebarLeft: g(0xF06FD)
    readonly property string splitView:   g(0xF0BCC)
    readonly property string palette:     g(0xF03D8)
    readonly property string filter:      g(0xF0232)
    readonly property string chevronDown: g(0xF0140)
    readonly property string fileReplace: g(0xF0B32)
    readonly property string settings:    g(0xF0493)
    readonly property string zoomIn:      g(0xF06ED)
    readonly property string minus:       g(0xF0374)
    readonly property string swapSides:   g(0xF04E1)
    readonly property string fileMove:    g(0xF0AB9)
    readonly property string info:        g(0xF02FD)
    readonly property string newTab:      g(0xF075C)
    readonly property string cut:         g(0xF0190)
    readonly property string copy:        g(0xF018F)
    readonly property string paste:       g(0xF0192)
    readonly property string move:        g(0xF0252)
    readonly property string trash:       g(0xF0A7A)
    readonly property string deleteForever: g(0xF05E8)
    readonly property string selectAll:   g(0xF0486)
    readonly property string undo:        g(0xF054C)
    readonly property string redo:        g(0xF044E)
    readonly property string compare:     g(0xF1492)
    readonly property string arrowRight:  g(0xF0054)
    readonly property string arrowLeft:   g(0xF004D)
    readonly property string fileSearch:  g(0xF0C7C)
    readonly property string chart:       g(0xF012B)
    readonly property string duplicates:  g(0xF0191)
    readonly property string clock:       g(0xF0150)
    readonly property string shieldCheck: g(0xF0565)
    readonly property string openWith:    g(0xF03CC)
    readonly property string rename:      g(0xF0455)
    readonly property string newFolder:   g(0xF0257)
    readonly property string newFile:     g(0xF0752)
    readonly property string memory:      g(0xF035B)
    readonly property string folderOpen:  g(0xF0770)
    readonly property string checkOn:     g(0xF0132)
    readonly property string checkOff:    g(0xF0131)

    // Git states (GitStatus.stateOf) and how files compare (FolderCompare.mark)
    function gitLetter(s) {
        return ({ modified: "M", staged: "M", added: "A", renamed: "R", untracked: "U", conflict: "!",
                  only: "+", newer: "↑", older: "↓", differs: "≠" })[s] || ""
    }
    function gitColor(s) {
        return s === "conflict" ? Theme.red : ["modified", "differs", "inside"].includes(s) ? Theme.yellow
             : ["untracked", "new", "newer"].includes(s) ? Theme.cyan : s === "older" ? Theme.textVariant : Theme.green
    }
    // Folders with something going on inside get a dot instead of a letter.
    function gitDot(s, isDir) { return isDir && !["untracked", "conflict", "only", "differs", "newer", "older"].includes(s) }

    // Places
    readonly property string home:        g(0xF10B5)
    readonly property string desktop:     g(0xF01C4)
    readonly property string documents:   g(0xF0C82)
    readonly property string downloads:   g(0xF024D)
    readonly property string music:       g(0xF1359)
    readonly property string pictures:    g(0xF024F)
    readonly property string videos:      g(0xF19FA)
    readonly property string bookmark:    g(0xF00C0)
    readonly property string harddisk:    g(0xF02CA)
    readonly property string usb:         g(0xF129E)
    readonly property string android:     g(0xF0032)
    readonly property string appleIos:    g(0xF0037)
    readonly property string camera:      g(0xF0100)
    readonly property string folderNetwork: g(0xF0870)
    readonly property string computer:    g(0xF0379)

    // Files
    readonly property string folder:      g(0xF024B)
    readonly property string file:        g(0xF0214)
    readonly property string fileText:    g(0xF09EE)
    readonly property string fileImage:   g(0xF021F)
    readonly property string fileMusic:   g(0xF0223)
    readonly property string fileVideo:   g(0xF022B)
    readonly property string filePdf:     g(0xF0226)
    readonly property string fileArchive: g(0xF05C4)
    readonly property string fileCode:    g(0xF022E)
    readonly property string fileSheet:   g(0xF021B)
    readonly property string fileWord:    g(0xF022C)
    readonly property string fileSlides:  g(0xF0227)
    readonly property string fileFont:    g(0xF06D6)
    readonly property string fileDisc:    g(0xF05EE)
    readonly property string fileJson:    g(0xF0626)
    readonly property string fileMd:      g(0xF0354)
    readonly property string fileKey:     g(0xF030B)
    readonly property string fileDb:      g(0xF01BC)
    readonly property string fileWeb:     g(0xF059F)
    readonly property string fileBook:    g(0xF14F7)
    readonly property string fileApp:     g(0xF0614)
    readonly property string filePackage: g(0xF03D6)
    readonly property string terminal:    g(0xF018D)
    readonly property string python:      g(0xF0320)
    readonly property string javascript:  g(0xF031E)
    readonly property string typescript:  g(0xF06E6)
    readonly property string cpp:         g(0xF0672)
    readonly property string clang:       g(0xF0671)
    readonly property string rust:        g(0xF1617)
    readonly property string golang:      g(0xF07D3)
    readonly property string java:        g(0xF0B37)
    readonly property string lua:         g(0xF08B1)
    readonly property string html:        g(0xF031D)
    readonly property string css:         g(0xF031C)
    readonly property string qml:         g(0xF0169)

    readonly property var groups: ({
        image:   ["png", "jpg", "jpeg", "gif", "webp", "avif", "bmp", "svg", "tif", "tiff", "ico", "heic", "jxl", "xcf", "kra", "psd"],
        audio:   ["mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "wma", "alac", "aiff", "mka"],
        video:   ["mp4", "mkv", "webm", "avi", "mov", "wmv", "flv", "m4v", "mpg", "mpeg", "ts"],
        archive: ["zip", "tar", "gz", "xz", "zst", "bz2", "7z", "rar", "tgz", "lz4", "lzma", "cab"],
        pkg:     ["deb", "rpm", "pkg", "flatpak", "flatpakref", "snap", "whl", "jar"],
        app:     ["appimage", "exe", "msi", "desktop"],
        disc:    ["iso", "img", "qcow2", "vdi", "vmdk"],
        font:    ["ttf", "otf", "woff", "woff2", "pcf", "bdf"],
        sheet:   ["xlsx", "xls", "ods", "csv", "tsv"],
        doc:     ["docx", "doc", "odt", "rtf"],
        slides:  ["pptx", "ppt", "odp", "key"],
        book:    ["epub", "mobi", "azw3", "djvu", "cbz", "cbr"],
        key:     ["pem", "key", "crt", "gpg", "asc", "pub", "kdbx"],
        db:      ["db", "sqlite", "sqlite3", "sql"],
        text:    ["txt", "log", "nfo", "rst", "org"],
        config:  ["conf", "cfg", "ini", "toml", "yaml", "yml", "xml", "kdl", "env", "lock", "service"],
        shell:   ["sh", "bash", "zsh", "fish", "nu"]
    })

    readonly property var langs: ({
        py: "python", js: "javascript", mjs: "javascript", cjs: "javascript", jsx: "javascript",
        ts: "typescript", tsx: "typescript", cpp: "cpp", cc: "cpp", cxx: "cpp", hpp: "cpp", hh: "cpp",
        c: "clang", h: "clang", rs: "rust", go: "golang", java: "java", kt: "java", lua: "lua",
        html: "html", htm: "html", css: "css", scss: "css", sass: "css", qml: "qml", json: "json",
        jsonc: "json", md: "md", markdown: "md", vue: "javascript", svelte: "javascript",
        zig: "code", nim: "code", rb: "code", php: "code", cs: "code", swift: "code", dart: "code",
        hs: "code", ml: "code", ex: "code", exs: "code", el: "code", vim: "code", glsl: "code",
        frag: "code", vert: "code", cmake: "code", mk: "code", nix: "code", pl: "code", r: "code"
    })

    // suffix -> kind, from the lists above. Looked up for every item that scrolls into view.
    readonly property var bySuffix: {
        const m = Object.create(null)
        for (const k in groups)
            for (const s of groups[k]) if (!m[s]) m[s] = k
        for (const s in langs) m[s] = langs[s]
        m.pdf = "pdf"
        return m
    }
    readonly property var noThumb: {
        const m = Object.create(null)
        for (const k of ["text", "md", "json", "code", "config", "shell", "key", "db", "file-text"]) m[k] = true
        for (const s in langs) m[langs[s]] = true
        return m
    }
    readonly property var folderKinds: ({ folder: true, home: true, desktop: true, documents: true, downloads: true,
                                          music: true, pictures: true, videos: true })

    function kindOf(isDir, special, suffix, isExec, name) {
        if (isDir) return special && special.length ? special : "folder"
        const known = bySuffix[suffix]
        if (known) return known
        const lower = (name || "").toLowerCase()
        if (lower === "makefile" || lower === "cmakelists.txt" || lower === "dockerfile"
                || lower === "pkgbuild" || lower === "justfile") return "code"
        if (lower.startsWith("readme") || lower === "license" || lower === "copying") return "text"
        if (lower.startsWith(".") && !suffix) return "config" // dotfiles: .bashrc, .zshrc ...
        if (isExec) return "shell"
        return "file"
    }

    function glyph(kind) {
        switch (kind) {
        case "folder": return folder
        case "home": return home
        case "desktop": return desktop
        case "documents": return documents
        case "downloads": return downloads
        case "music": return music
        case "pictures": return pictures
        case "videos": return videos
        case "trash": return trash
        case "recent": return history
        case "image": return fileImage
        case "audio": return fileMusic
        case "video": return fileVideo
        case "archive": return fileArchive
        case "pkg": return filePackage
        case "app": return fileApp
        case "disc": return fileDisc
        case "font": return fileFont
        case "sheet": return fileSheet
        case "doc": return fileWord
        case "slides": return fileSlides
        case "book": return fileBook
        case "key": return fileKey
        case "db": return fileDb
        case "text": return fileText
        case "config": return fileCode
        case "shell": return terminal
        case "pdf": return filePdf
        case "python": return python
        case "javascript": return javascript
        case "typescript": return typescript
        case "cpp": return cpp
        case "clang": return clang
        case "rust": return rust
        case "golang": return golang
        case "java": return java
        case "lua": return lua
        case "html": return html
        case "css": return css
        case "qml": return qml
        case "json": return fileJson
        case "md": return fileMd
        case "code": return fileCode
        }
        return file
    }

    function color(kind) {
        switch (kind) {
        case "folder": case "home": case "desktop": case "documents": case "downloads":
        case "music": case "pictures": case "videos":
            return Theme.blue
        case "image": return Theme.magenta
        case "audio": return Theme.cyan
        case "video": return Theme.purple
        case "archive": case "pkg": case "disc": return Theme.orange
        case "app": case "shell": return Theme.green
        case "pdf": return Theme.red
        case "doc": case "md": case "text": case "book": return Theme.fgDark
        case "sheet": return Theme.green
        case "slides": return Theme.orange
        case "font": return Theme.yellow
        case "key": return Theme.yellow
        case "db": return Theme.teal
        case "config": return Theme.dark5
        case "python": case "javascript": case "lua": return Theme.yellow
        case "typescript": case "cpp": case "clang": case "golang": return Theme.blue1
        case "rust": case "java": case "html": return Theme.orange
        case "css": case "qml": return Theme.green1
        case "json": case "code": return Theme.green1
        }
        return Theme.dark5
    }

    // Plain text and source files never get a picture; everything else is worth asking
    // for once (a miss is remembered in the thumbnail cache's fail folder).
    function mayHaveThumb(kind) { return !noThumb[kind] }

    function kindLabel(kind, suffix) {
        switch (kind) {
        case "folder": case "home": case "desktop": case "documents": case "downloads":
        case "music": case "pictures": case "videos":
            return "Folder"
        case "image": return "Image"
        case "audio": return "Audio"
        case "video": return "Video"
        case "archive": return "Archive"
        case "pkg": return "Package"
        case "app": return "Application"
        case "disc": return "Disk image"
        case "font": return "Font"
        case "sheet": return "Spreadsheet"
        case "doc": return "Document"
        case "slides": return "Presentation"
        case "book": return "Book"
        case "key": return "Key"
        case "db": return "Database"
        case "text": return "Text"
        case "config": return "Config"
        case "shell": return "Script"
        case "pdf": return "PDF"
        case "md": return "Markdown"
        case "json": return "JSON"
        }
        if (langs[suffix]) return "Source code"
        return suffix && suffix.length ? suffix.toUpperCase() + " file" : "File"
    }
}
