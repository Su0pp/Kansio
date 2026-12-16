# Kansio

A Linux file manager in the Tokyo Night + Material 3 Expressive style. C++ / Qt 6 / QML.

## Build (Arch)

```sh
sudo pacman -S --needed qt6-base qt6-declarative libarchive cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/kansio            # or: ./build/kansio ~/Downloads
```

Install system-wide (optional): `sudo cmake --install build`

Fonts: Google Sans (text) and JetBrainsMono Nerd Font (icons), both set in `qml/Theme.qml`.

Hyprland window rules match `class:^(kansio)$`.

## Stage 1 — browsing

- Grid and list views (Ctrl+1 / Ctrl+2), list columns sortable by clicking the header
- Sidebar: XDG places, GTK bookmarks (`~/.config/gtk-3.0/bookmarks`, shared with other apps), drives with usage bars
- Breadcrumb path bar; click it or press Ctrl+L to type a path (`~` works)
- Filter the current folder (Ctrl+F), type-ahead jump by just typing
- Sort by name / size / modified / type, folders first, natural number order
- Hidden files toggle (Ctrl+H), dimmed when shown
- Live updates when files change on disk, without losing scroll position
- Selection: click, Ctrl+click, Shift+click, Ctrl+A, Shift+arrows
- Back / forward / up with history, mouse back/forward buttons
- Going up selects the folder you came from
- View mode, sort, hidden toggle and window size are remembered (`~/.config/kansio/kansio.conf`)

## Stage 2 — file operations

- Cut / copy / paste, sharing the clipboard with Nautilus, Dolphin and Thunar
- Cut items are dimmed until pasted
- Copy and move run in the background with a progress card (cancel any time;
  cancelling never leaves half-written files)
- Moves within a drive are instant; across drives they copy, then remove the originals
- "Already exists" dialog: Replace / Merge (folders) / Keep both / Skip, with "do this for every conflict"
- Pasting into the same folder makes "name (copy).ext"
- Move to Trash following the freedesktop.org spec (shared with other file managers,
  uses the drive's own `.Trash-$UID` on other drives)
- Delete permanently with confirmation
- Inline rename (selects the name without the extension; validates as you type)
- New folder, opened straight into rename
- Undo (Ctrl+Z) for copy, move, trash, rename and new folder
- Right-click menus for items and empty space, Open in terminal (`$TERMINAL`, or the first of
  kitty, foot, alacritty, wezterm, ghostty, konsole, gnome-terminal, xterm)
- Faster, smoother wheel scrolling. Speed is `speed` under `[scroll]` in
  `~/.config/kansio/kansio.conf` (default 1.5)

## Stage 3 — thumbnails, trash, zoom

- Thumbnails for images (Qt decoders; WebP/AVIF/HEIC need `qt6-imageformats` / `kimageformats`)
  and anything a system thumbnailer handles: install `ffmpegthumbnailer` for videos,
  `papers`/`evince` for PDFs and ebooks, `gnome-font-viewer` for fonts
- Album art for songs, read straight from the file: mp3 (ID3v2.2/2.3/2.4), flac, opus,
  ogg vorbis, m4a/aac/alac, wav and aiff (ID3 chunks). Songs without embedded art use
  cover.jpg / folder.jpg / front.png ... from the same folder
- Uses the shared freedesktop.org cache in `~/.cache/thumbnails` (normal/large/x-large),
  so thumbnails made by Nautilus/Thunar/Dolphin are reused and vice versa
- Files that can't be thumbnailed are remembered in `~/.cache/thumbnails/fail/kansio`
- Icon size: Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0 (48 to 256 px)
- Thumbnails can be turned off from the empty-space right-click menu
- Trash page in the sidebar (with item count): every trash on every drive in one list,
  with original location and deletion date; Restore, Delete permanently, Empty Trash

If wheel scrolling still feels off, run `KANSIO_DEBUG_WHEEL=1 ./build/kansio` and scroll:
it prints what your mouse sends.

## Stage 4 — drag and drop

- Drag files out to other apps (browsers, chat apps, other file managers) as `text/uri-list`
- Drop onto folders, empty space, sidebar places/bookmarks/drives, path bar crumbs, or Trash
- Same drive: move. Different drive: copy. Hold Ctrl to copy, Shift to move,
  Ctrl+Shift to create links (all undoable)
- Hold a drag over a folder for a moment to open it (spring-loaded folders)
- Dragging near the top or bottom edge scrolls
- Drag icon: stacked card with the thumbnail or file-type glyph and an item count

## Stage 5 — Open with, drives

- Right-click → "Open with <default app>" and "Open with…": apps for the file's type first,
  then every installed app, with search and app icons from your icon theme
  (from `~/.config/gtk-3.0/settings.ini` / `kdeglobals` when Qt has none set)
- "Always use for <type>" writes `~/.config/mimeapps.list`, so `xdg-open` and other apps follow it
- Apps are read from the standard `.desktop` locations (Flatpak exports included via
  `XDG_DATA_DIRS`); terminal apps open in your terminal
- Drives via UDisks2: USB sticks, SD cards, other partitions and encrypted (LUKS) drives,
  mounted or not, with proper names and sizes. Click to mount and open; eject button
  safely removes (unmounts everything on the drive, locks it, powers it off)
- Passphrase prompt for encrypted drives; clear errors when a drive is busy
- Needs `udisks2` running (it is on most systems) and a polkit agent such as
  `hyprpolkitagent` for anything that asks for a password. Without UDisks2 the
  sidebar falls back to listing mounted drives

## Stage 6 — tabs, details pane

- Tabs: each keeps its own folder, history, selection and scroll position; the tab bar
  appears once you have two. Middle-click a folder (or a sidebar place) to open it in a
  background tab; drop files on a tab to move/copy them there, or hover to switch to it
- Tabs are restored on the next launch (unless you start Kansio with a folder argument)
- Details pane (Ctrl+I or the toolbar button, drag its edge to resize): big preview with
  thumbnails, the start of text files, folder sizes counted in the background, dimensions,
  dates, owner and permissions, link targets, trash origin, free space; a summary for
  multiple items, and the current folder when nothing is selected

### 6.1
- Scroll the tab bar with the mouse wheel; the current tab always slides into view
- Details pane: audio and video details via `ffprobe` (part of `ffmpeg`): duration,
  container, codecs and profiles, frame size and rate, colour depth / HDR, sample rate,
  channels, bit depth, bitrates, track language, extra audio/subtitle tracks, and song
  tags (title, artist, album, track, year, genre)
- Text preview scrolls (up to 256 kB / 5000 lines) and is shown for any text file,
  including configs and scripts without a known extension

## Stage 7 — selection box, bookmarks, Quick Look

- Drag on empty space to draw a selection box (Ctrl/Shift adds to the selection);
  it scrolls when you reach the edge. In grid view the blank space beside an icon is
  "empty"; in list view, dragging from the size/date/type columns draws the box
  (a plain click there still selects the row)
- Bookmarks: "Add to bookmarks" on folders, "Bookmark this folder" / Ctrl+D, drag folders
  onto the sidebar's "Drop to bookmark" zone or the BOOKMARKS label; right-click a
  bookmark to rename, reorder or remove it. Uses the GTK bookmarks file, so file pickers
  and other file managers see the same list (network bookmarks are left untouched)
- Quick Look (Space): large preview of the selection: full-resolution images, the
  biggest thumbnail for videos/PDFs/songs with their media details alongside, and
  scrollable text. Arrow keys step through files, Enter opens, Space/Esc closes

### 7.1
- Drag bookmarks up and down in the sidebar to reorder them

## Stage 8 — search

- Ctrl+F opens search with a row of options. "This folder" with nothing else set filters
  the current folder as you type (as before). "Subfolders", "File contents", a type
  (Folders, Images, Audio, Video, Documents, Archives, Code), a minimum size or a date
  range turns it into a real search that streams results in from the background
- Several words must all appear in the name; `*` and `?` work as wildcards (`*.jpg`)
- File contents searches text files (binary files are skipped) and shows the matching
  line in the details pane
- List view gets a Folder column; right-click → "Open containing folder"
- Results stay usable: open, rename, copy, trash, Quick Look; F5 reruns the search;
  Esc or closing the search goes back to the folder. Up to 5000 results are shown

### 8.1
- Button left of the back arrow shows / hides the sidebar (F9). It and the back / forward / up
  arrows stay in the same spot whether the sidebar is open or not

## Stage 9 — archives, batch rename

- Right-click archives (zip, tar.*, 7z, rar, iso, …) → "Extract here" or "Extract to folder".
  An archive with one top-level item extracts straight next to it; anything else goes into
  a folder named after the archive, so nothing spills out. If that name is already taken you
  get the same question as when copying: Merge into it (files in both are asked about one by
  one, with "do this for every conflict"), Keep both (a " (2)" name) or Skip
- Password-protected archives ask for the password (and ask again if it's wrong)
- Entries that try to escape the folder (`../` or absolute paths) are kept inside or skipped
- Right-click → "Compress…": zip, tar.zst, tar.gz, tar.xz or 7z; zip can be password
  protected (AES-256). Runs as a job with progress and Cancel, like copies
- Select several items and press F2 (or "Rename N items…"): find & replace (match case,
  regex, include extension), numbering (`#` = number, `###` pads to 001, `*` = old name,
  start number) or change case. Live preview flags clashes; Ctrl+Z undoes the whole batch

## Stage 10 — split view

- F3 (or the toolbar button) splits the current tab into two folders side by side; the new side
  starts on the same folder. Each tab has its own split
- The side you last clicked is active (highlighted header): the path bar, toolbar, search,
  details pane and shortcuts act on it. F6 switches sides
- Shift+F5 / Shift+F6, or right-click → "Copy / Move to other side", copies or moves the selection
  to the other folder; what arrives gets selected there. Dragging between sides works too
- Right-click empty space: "Show on other side", "Swap sides", "Close split view"
- F3 again closes the side you're not using. Splits are remembered with the session

## Stage 11 — wallpaper colours (shell-new)

- Kansio's colours follow the wallpaper shell-new set on the monitor its window is on, and
  change live (a short fade) when you pick another wallpaper in shell-new's switcher
- One colour is picked from the wallpaper (the most vivid hue that covers a fair part of it).
  Accents and surfaces are turned to that hue, keeping Tokyo Night's lightness, so text
  contrast stays the same; red, green, yellow and the other meaning colours only lean
  towards it. A grey wallpaper gives a quiet, nearly colourless theme
- Settings → Colours: Wallpaper or Tokyo Night (remembered)
- Where the wallpaper comes from, first match wins:
  1. `~/.local/state/shell-new/palette.json` — `{"source": "#rrggbb"}` (or
     `{"source": {"DP-1": "#…", "": "#…"}}` per monitor). Lets shell-new hand over the exact
     colour it uses, once it has its own wallpaper theme
  2. `~/.local/state/shell-new/wallpapers` — shell-new's `MONITOR|/path` lines
  3. `hyprctl hyprpaper listactive`
- Video wallpapers work too (one frame through `ffmpeg`). With no wallpaper found it stays
  Tokyo Night

### 11.1 — settings
- Gear button at the right of the toolbar, or Ctrl+, opens Settings. Changes apply at once:
  colours (with the colour picked from the wallpaper), grid or list, icon size, thumbnails,
  hidden files, sort order, sidebar, details pane, and whether last session's tabs come back

### 11.2
- Settings → Files → "Search in": whether a new search starts in this folder or in subfolders too

## Stage 12 — Kansio as the system file picker

When an app asks for a file through xdg-desktop-portal (Flatpaks, Firefox, GTK/Qt apps set up to
use the portal), you get a Kansio window: sidebar, bookmarks, tabs, search, split view, Quick
Look, thumbnails, all of it, plus a bar along the bottom:

- **Open:** pick one file, or several when the app allows it (Ctrl/Shift-click, selection box).
  Double-click or Enter picks; a selected folder is entered instead
- **Save:** a Name field (the name is pre-filled and its stem selected). Clicking a file copies its
  name. An existing name asks before replacing; a folder name goes into that folder
- **Folders:** only folders are shown; "Select" takes the selected folder, or the one you're in
- **File types:** the app's filters (`Images`, `*.png`, `image/*` …) as a chip with a menu; files
  that don't match are hidden
- **App options** (e.g. an encoding, a checkbox) show as chips and are passed back
- Esc (with nothing selected) or closing the window cancels. The next picker starts where the last
  one finished, unless the app asks for a folder
- Picker windows have the app id `kansio-picker`, so a window rule can float and size them

### Setting it up (Hyprland)

1. Install with the `/usr` prefix, so xdg-desktop-portal and D-Bus find the backend:
   ```sh
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
   cmake --build build -j && sudo cmake --install build
   ```
   This adds `/usr/share/xdg-desktop-portal/portals/kansio.portal` and a D-Bus service that
   starts `kansio --portal` on demand.
2. Tell xdg-desktop-portal to use it for file choosing, in
   `~/.config/xdg-desktop-portal/hyprland-portals.conf`:
   ```ini
   [preferred]
   default=hyprland;gtk
   org.freedesktop.impl.portal.FileChooser=kansio
   ```
3. `systemctl --user restart xdg-desktop-portal`
4. Firefox: `about:config` → `widget.use-xdg-desktop-portal.file-picker` = `1`.
   GTK apps: `GTK_USE_PORTAL=1`. Qt apps: `QT_QPA_PLATFORMTHEME=xdgdesktopportal`.
   Flatpaks use the portal already.

To try it without the portal: `kansio --pick open|save|folder [--multiple] [--filename NAME]
[--folder DIR] [--filter 'Images|*.png;image/*']` prints the picked paths.

### 12.2
- Right-click a Places entry: Open, Open in new tab

### 12.3 — more thumbnails
- Kansio now makes these previews itself:
  - documents with a preview saved inside: LibreOffice (odt, ods, odp, odg…), MS Office
    (docx/xlsx/pptx, when saved with a preview), Krita, OpenRaster, 3MF print files
  - EPUB covers, comic books (cbz, cbr, cb7: the first page)
  - Windows programs and libraries (exe, dll): their own icon
  - .desktop launchers: the app's icon from your icon theme
  - fonts (ttf, otf…): an "Aa" sample card
  - Blender files: the preview Blender saved (uncompressed .blend only)
- Without a system thumbnailer installed, videos fall back to `ffmpeg` and PDFs to `pdftoppm`
  (poppler). SVG icons and images need `qt6-svg`
- Every file type except text and source code now asks for a thumbnail, so anything your
  system's thumbnailers (`/usr/share/thumbnailers`) can do shows up too
- Files that failed before are tried again once

### 12.4
- Folder sizes are counted like `du -x`: only the folder's own drive (so `/` no longer adds
  up /proc, /sys or other mounted drives), symlinks not followed, hard-linked files counted once

### 12.5
- Opening files no longer goes through xdg-open / the portal (which could ask for an app even
  with a default set). Kansio reads your defaults (`mimeapps.list`, also what "Always use" in
  Open with… sets) and starts the app itself; several files for one app open in one go.
  Files no app is registered for get the Open with… chooser

### 12.6
- The picker backend now also installs a systemd user service (`kansio-portal.service`), which
  D-Bus starts it through, like the other portal backends: it runs with the session's
  environment, restarts if it crashes, and logs to the journal (`journalctl --user -u kansio-portal`)
- If it's started without `WAYLAND_DISPLAY` (D-Bus activated before Hyprland shared its
  environment), it finds the Wayland socket itself instead of failing to start
- After installing: `systemctl --user daemon-reload && systemctl --user restart xdg-desktop-portal`

### 12.7.2 — faster on phones and network shares
- Folders on phones and shares (GVfs, sshfs, rclone, NFS, SMB) no longer count what's in every
  subfolder before showing (the list view shows "—"), the details pane counts only the top level
  there, thumbnails for them load one at a time on their own queue and skip files over 64 MB
- Thumbnails that scrolled away or belong to a folder you left are dropped before they're read

### 12.7.1
- Android phones and cameras show up (they were mistaken for USB drives and left to UDisks2)

### 12.7 — phones, cameras and network shares
- Android phones (MTP), iPhones/iPads (AFC), cameras (PTP) and network shares mounted through
  GVfs (smb, sftp, ftp, WebDAV… e.g. from Nautilus or `gio mount`) show under Drives, like in
  Nautilus and Thunar. Click to connect and open, ⏏ to disconnect
- They're browsed through GVfs's folder view (`/run/user/UID/gvfs/…`); the path bar and window
  title use the device's name
- Needs `gvfs` plus `gvfs-mtp` (Android), `gvfs-afc` (iPhone), `gvfs-gphoto2` (cameras),
  `gvfs-smb` (Windows shares). Builds without GIO still work, just without these
- Android: unlock the phone and pick "File transfer" in its USB notification. iPhone: unlock it
  and tap "Trust"

### 12.8 — better app suggestions
- A default set for "any file" (`application/octet-stream`, which nearly every type sits under)
  no longer becomes the app for every file without a default of its own
- A parent type's default (text/plain's editor for a script) is only used when that app works
  with this kind of file
- Suggestions are ordered by fit: apps for this exact type first, then apps made for this kind
  of file (editors and IDEs for text and code, viewers for pictures, players for audio and
  video), and apps that only reach the file through some distant parent type last

### 12.9
- Right-click empty space → **New file** (Ctrl+Alt+N): an empty "New file.txt", straight into
  renaming. Files in your Templates folder (`XDG_TEMPLATES_DIR`, usually `~/Templates`) show
  as "New <template>" and are copied in. Ctrl+Z removes a new file while it's unchanged
- Picker: a folder with nothing pickable now says so ("No folders here", "No matching files
  here") instead of pointing at Ctrl+H; that hint only shows when hidden items would help

### 12.10
- Kansio has its own app icon (installed to the hicolor theme as `kansio`, SVG plus PNG sizes)

### 12.11 — memory
- The picker backend (`kansio --portal`) quits after a minute with no picker open, instead of
  keeping a whole Qt Quick + graphics driver setup in memory; D-Bus starts it again on the next
  file dialog
- After a few idle seconds Kansio runs the JavaScript garbage collector, drops unused compiled
  components and returns freed heap memory to the system
- Settings → Window → "Draw without the GPU": software rendering, roughly a third of the memory
  (most of what a Qt Quick app "uses" is the graphics driver), applies at the next start

## Keys

| Key | Action |
|---|---|
| Enter / double-click | Open |
| Backspace, Alt+↑ | Parent folder |
| Alt+← / Alt+→ | Back / forward |
| Alt+Home | Home |
| Ctrl+L | Edit path |
| Ctrl+F | Filter |
| Ctrl+H | Hidden files |
| F5, Ctrl+R | Refresh |
| Esc | Clear filter, then selection |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste |
| F2 | Rename |
| Delete | Move to Trash |
| Shift+Delete | Delete permanently |
| Ctrl+Shift+N | New folder |
| Ctrl+Z | Undo |
| Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0 | Icon size |
| Menu key | Context menu |
| Ctrl+T / Ctrl+W | New tab / close tab |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDn / PgUp | Next / previous tab |
| Alt+1 … Alt+9 | Go to tab (9 = last) |
| Ctrl+I | Details pane |
| Space | Quick Look |
| Ctrl+D | Bookmark current folder |
| Ctrl+, | Settings |
| Ctrl+Alt+N | New file |
| F9 | Show / hide sidebar |
| F3 | Split view on / off |
| F6 | Switch side (split view) |
| Shift+F5 / Shift+F6 | Copy / move to other side |
| F2 with several selected | Batch rename |
| Ctrl+Q | Quit |
