# Kansio

A Linux file manager in the Tokyo Night + Material 3 Expressive style. C++ / Qt 6 / QML.

## Build (Arch)

```sh
sudo pacman -S --needed qt6-base qt6-declarative cmake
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
| Ctrl+W, Ctrl+Q | Close |
