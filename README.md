<p align="center">
  <img src="data/icons/kansio.svg" width="96" alt="Kansio icon">
</p>

<h1 align="center">Kansio</h1>

<p align="center">
  A file manager for Linux in Tokyo Night colours, or colours taken from your wallpaper,
  with Material&nbsp;3 Expressive shapes and motion.<br>
  Built with C++, Qt&nbsp;6 and QML. <i>Kansio</i> is Finnish for "folder".
</p>

<p align="center">
  <a href="https://github.com/Su0pp/Kansio/actions/workflows/build.yml"><img src="https://github.com/Su0pp/Kansio/actions/workflows/build.yml/badge.svg" alt="Build"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue.svg" alt="License: GPL-3.0"></a>
</p>

<p align="center">
  <img src="docs/main.png" alt="Kansio showing a folder in grid view">
</p>

## Features

### Browsing
- Grid and list views with zoomable icons (48–256 px), sortable list columns, natural number order
- Group by date (Today, Last week, Last month ...) or by type (Images, Documents, Archives ...), in
  both views; click a heading to select everything under it
- Each folder remembers its own layout, icon size, sorting and grouping; one command makes the current view
  the default for all of them
- Recent files page, sharing its list with GTK apps
- Tabs with their own history, selection and scroll position, restored on the next start
- Split view: two folders side by side per tab, with copy / move to the other side
- Compare the sides (Shift+F3): marks what's only on one side, newer, older or different, in all
  the folders below as well, by size and date or by contents. Then copy the differences one way or
  both ways, after looking through the list. Replaced files are kept in the Trash, and all of it can
  be undone in one step
- Breadcrumb path bar you can also type into (`~` works), type-ahead to jump to a name
- Sidebar with places, GTK bookmarks (shared with other apps, drag to reorder) and drives
- Selection box, Ctrl/Shift-click, select all; live updates when files change on disk
- Spring-loaded folders, back / forward / up with history and mouse side buttons

### Files
- Copy, cut, paste and drag and drop, interoperable with Nautilus, Dolphin, Thunar, browsers
  and chat apps
- Instant copies on btrfs, XFS and other drives that can share data between files: a copy on the same
  drive takes no time, and no space until one of the two is changed
- Background jobs with progress, speed, time left, pause and cancel; cancelling never leaves half-written files
- Big copies on the same drive wait for each other, small ones go straight through, and a waiting one
  can be started by hand
- Optional check after copying: every file is read back from the drive and compared, and a move
  between drives only removes the original once its copy matches
- "Already exists" dialog: replace, merge folders, keep both or skip, optionally for all
- Trash that follows the freedesktop.org spec (per-drive trash folders, restore, empty).
  It can delete things for good once they've been there for 7, 30 or 90 days (off by default)
- Inline and batch rename (find & replace with regex, numbering, change case) with a live preview
- New file (with `~/Templates` support) and new folder
- Undo and redo for copy, move, trash, rename, compress, extract, links, new file and new folder
- Permission editor: owner, group and read / write / run for each class, applied to many items
  at once or to everything inside a folder; asks for the administrator password (polkit) only
  for items that need it
- Archives: extract (zip, tar.*, 7z, rar, iso and more, password protected included) and
  compress (zip and 7z with an optional AES-256 password, tar.zst, tar.gz, tar.xz). Password-protected
  7z, including hidden file names, goes through 7-Zip. An archive can go to the Trash once
  everything in it is out. Archives that try to write outside their
  folder are contained

### Custom actions
- Your own commands in the right-click menu and the command palette, for the kinds of files you
  choose, with a keyboard shortcut if you like. They run in the background with progress and
  cancel, as an app, or in a terminal. See [Custom actions](#custom-actions-1)

### Git
- In folders kept in git: the branch, commits to push and pull, and the number of changes in the
  status pill, and marks on changed, new, renamed and conflicting files. Folders show whether
  something inside changed
- Read only, and nothing a repository's own settings name (filters, fsmonitor) is run by looking
  into it. Left out on phones and network shares; can be turned off in Settings

### Previews
- Thumbnails shared with other file managers through the freedesktop.org thumbnail cache
- Built in: images, album art (mp3, flac, opus, ogg, m4a, wav, aiff), LibreOffice and MS Office
  documents, EPUB, FictionBook and Kindle (mobi/azw3) covers, comic books, fonts, Windows program
  icons, AppImage and Android app (apk) icons, `.desktop` launchers, Krita, OpenRaster, 3MF and
  Blender files (compressed ones and Blender 5's format too)
- Anything your system's thumbnailers support (videos, PDFs and more)
- Details pane: big preview, text preview, folder sizes, permissions, and audio/video details
  (codecs, resolution, frame rate, sample rate, tags) via `ffprobe`
- Checksums (SHA-256, SHA-512, SHA-1, MD5) in the details pane, checked automatically against
  a `SHA256SUMS` or `file.sha256` next to the file, or against one you paste in
- Archive contents in the details pane, and as a foldable tree in Quick Look
- Quick Look (Space): a large preview you can step through with the arrow keys; Markdown is shown
  formatted, with its local images (nothing is loaded from the internet)
- Video and audio play in Quick Look, with seeking and volume; starting on its own can be turned off

### Search
- Instant filtering of the current folder
- Full search through subfolders and inside text files, by type, size and date, with results
  streaming in

### Disk usage and duplicates
- Disk usage: what takes up space in a folder or drive, as a list and as a map where every tile is
  as large as its share. Go into folders, open, show or trash things from there. Hard links count
  once and other drives are left out
- Find duplicates: files with the same contents in a folder and below, compared by a hash of
  everything in them. Tick them yourself or all but the oldest, newest or shortest path; one copy
  always stays, and files that changed since the comparison are left alone

### Devices and network
- USB drives, SD cards, other partitions and LUKS-encrypted drives through UDisks2: mount,
  unlock, safely remove
- Android phones (MTP), iPhones and iPads, cameras, and network shares (SMB, SFTP, FTP, WebDAV)
  through GVfs
- Connect to server: Windows shares, SSH, FTP/FTPS, WebDAV (Nextcloud and the like) and NFS, with
  logins (guest access too), saved passwords in your keyring, and a list of recent servers. You
  can also type an address such as `sftp://me@host/` or `smb://nas/files` into the path bar
- Lighter behaviour on phones and network shares, so they stay responsive

### Command palette
- The keys of every command can be changed. See [Keyboard shortcuts](#keyboard-shortcuts)
- Ctrl+Shift+P (or Ctrl+K) finds any action, place, bookmark, drive, recent server or file in the
  current folder by typing a few letters of it (`nwtb` finds "New tab"), with its shortcut shown
- Type a path (`/etc`, `~/Mus`) to jump there, with Tab to complete folder names, or a server
  address to connect
- The commands you used last come first

### Desktop integration
- "Show in folder" in browsers, chat apps and anything else that uses `org.freedesktop.FileManager1`
  can open Kansio with the file selected (Settings → Other apps)
- Default apps from `mimeapps.list`, "Open with" chooser with search and "always use"
- System file picker for other apps through xdg-desktop-portal (open, save, choose folder,
  file type filters), with the full Kansio interface. See [File picker](#file-picker)
- Colours that follow your wallpaper (from shell-new or hyprpaper), or the fixed Tokyo Night
  palette
- Open in terminal, open containing folder, copy path

| | |
|---|---|
| ![Split view](docs/split.png) | ![Details pane](docs/details.png) |
| Split view with the details pane | Audio and video details |

![Quick Look](docs/quicklook.png)

## Dependencies

### Build

| | Arch | Debian / Ubuntu | Fedora |
|---|---|---|---|
| Qt 6.4 or newer (Base, Declarative) | `qt6-base qt6-declarative` | `qt6-base-dev qt6-declarative-dev` | `qt6-qtbase-devel qt6-qtdeclarative-devel` |
| libarchive | `libarchive` | `libarchive-dev` | `libarchive-devel` |
| GLib / GIO (optional, for phones and network shares) | `glib2` | `libglib2.0-dev` | `glib2-devel` |
| CMake 3.21+, a C++20 compiler, pkg-config | `cmake base-devel` | `cmake build-essential pkg-config` | `cmake gcc-c++ pkgconf` |

On Debian and Ubuntu, the Qt Quick modules Kansio needs to run are packages of their own:

```sh
sudo apt install qml6-module-qtquick qml6-module-qtquick-window qml6-module-qtquick-controls \
    qml6-module-qtquick-templates qml6-module-qtqml qml6-module-qtqml-workerscript
```

GVfs support can be switched off with `-DKANSIO_WITH_GIO=OFF`.

### Fonts

- **JetBrainsMono Nerd Font** (required, for icons): `ttf-jetbrains-mono-nerd` on Arch, comes with
  the Nix package
- **Google Sans** for text (`ttf-google-sans` in the AUR); falls back to your default font if it
  isn't installed

Both are set in `qml/Theme.qml`.

### Optional at runtime

| Package (Arch names) | Adds |
|---|---|
| `udisks2` and a polkit agent (e.g. `hyprpolkitagent`) | Mounting, unlocking and ejecting drives; changing permissions of files that aren't yours |
| `gvfs`, `gvfs-mtp`, `gvfs-afc`, `gvfs-gphoto2`, `gvfs-smb` | Android phones, iPhones, cameras, Windows shares |
| `gvfs-nfs`, `gvfs-afp` | NFS and Apple shares |
| `ffmpeg` | Audio and video details, video thumbnails |
| `ffmpegthumbnailer`, `poppler` | Faster video thumbnails, PDF thumbnails |
| `qt6-imageformats`, `kimageformats` | WebP, AVIF, HEIC, JXL and more |
| `qt6-svg` | SVG images and icons |
| `7zip` | Creating and opening password-protected 7z archives |
| `squashfs-tools` | AppImage icons |
| `qt6-multimedia`, `qt6-multimedia-ffmpeg` | Playing video and audio in Quick Look |
| `git` | Git status |
| `xdg-desktop-portal` | Using Kansio as the system file picker |

## Installing

Kansio is built from source. On NixOS, go to [NixOS](#nixos) instead.

```sh
git clone https://github.com/Su0pp/Kansio.git
cd Kansio
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j
./build/kansio            # or: ./build/kansio ~/Downloads
```

Then install system-wide:

```sh
sudo cmake --install build
```

This installs the `kansio` binary, the desktop entry, the app icon, and the file picker files
(the xdg-desktop-portal backend description, a D-Bus service and a systemd user service).
Use the `/usr` prefix shown above: xdg-desktop-portal and D-Bus look for their files under
`/usr/share`.

To update later, pull and run `cmake --build build -j && sudo cmake --install build` again.

### NixOS

Add Kansio to your system's flake. The address is that of the archive, since Nix can't read this
repository's SHA-256 git history, so `github:Su0pp/Kansio` doesn't work:

```nix
{
  inputs.kansio.url = "https://github.com/Su0pp/Kansio/archive/refs/heads/main.tar.gz";

  outputs = { nixpkgs, kansio, ... }: {
    nixosConfigurations.yourhost = nixpkgs.lib.nixosSystem {
      modules = [
        ./configuration.nix
        kansio.nixosModules.default
        {
          programs.kansio.enable = true;
          programs.kansio.filePicker.enable = true; # open and save dialogs of other apps, if you want
        }
      ];
    };
  };
}
```

This installs Kansio with its icon font and the programs from the list above, and turns on UDisks2
(drives), GVfs (phones and network shares) and polkit. You still need a polkit agent, such as
`hyprpolkitagent`, for changing files that aren't yours.

The file picker is set up for Hyprland. For other desktops, name them in lowercase as in
`$XDG_CURRENT_DESKTOP`:

```nix
programs.kansio.filePicker.desktops = [ "hyprland" "niri" ];
```

To open folders with Kansio by default:

```nix
xdg.mime.defaultApplications."inode/directory" = "kansio.desktop";
```

`nix flake update kansio` brings a newer version. Run it too if Nix says the hash of the archive
doesn't match, which happens after the repository has changed.

To try it without installing (drives, phones and the file picker need the module):

```sh
nix run https://github.com/Su0pp/Kansio/archive/refs/heads/main.tar.gz
```

In a folder you cloned, use `nix build path:.`, and `nix develop path:.` for a shell to build it in
with CMake as above.

Google Sans, for text, comes from the `google-fonts` package:

```nix
fonts.packages = [ (pkgs.google-fonts.override { fonts = [ "GoogleSans" ]; }) ];
```

## File picker

Kansio can replace the open / save dialogs of other apps (Flatpaks, Firefox, and GTK and Qt apps
set up to use the portal).

On NixOS, `programs.kansio.filePicker.enable` does steps 1 to 3.

1. Install as above.
2. Point xdg-desktop-portal at Kansio for file choosing. On Hyprland, in
   `~/.config/xdg-desktop-portal/hyprland-portals.conf`:
   ```ini
   [preferred]
   default=hyprland;gtk
   org.freedesktop.impl.portal.FileChooser=kansio
   ```
   (For another desktop, use `<desktop>-portals.conf`, where `<desktop>` is
   `$XDG_CURRENT_DESKTOP` in lowercase.)
3. Reload:
   ```sh
   systemctl --user daemon-reload
   systemctl --user restart xdg-desktop-portal
   ```
4. Firefox: set `widget.use-xdg-desktop-portal.file-picker` to `1` in `about:config`.
   GTK apps: `GTK_USE_PORTAL=1`.
5. Qt apps show Qt's own dialog outside KDE and GNOME unless they are told to use the portal. On
   Hyprland, add this to `hyprland.conf` and log in again:
   ```ini
   env = QT_QPA_PLATFORMTHEME,xdgdesktopportal
   ```
   This takes the place of `qt6ct` if you have that set there.

The backend starts on demand and quits after a minute without a picker open. Picker windows use
the app id `kansio-picker`, so you can give them their own window rules.

**"Show in folder"** is separate from the picker: turn on *Settings → Other apps → "Show in folder"
opens Kansio*. That puts a D-Bus service file in `~/.local/share/dbus-1/services`, which goes before
the ones other file managers install; turning it off removes it again. From a script, use
`kansio --select FILE...`.

Try the picker without the portal: `kansio --pick open|save|folder [--multiple] [--filename NAME]
[--folder DIR] [--filter 'Images|*.png;image/*']` prints the chosen paths.

## Usage

### Keyboard shortcuts

These are the defaults. Change them in *Settings → Keyboard shortcuts* (or "Keyboard shortcuts" in the
command palette), where you can also give keys to commands that have none, such as "Open in terminal",
"Extract here" or "Group by date", and to your custom actions. A command can have several keys, and a
key that's taken can be moved over. Changes are kept in `~/.config/kansio/shortcuts.json`.
Arrow keys, Tab, Esc and the ones in Quick Look are fixed.

| Key | Action |
|---|---|
| Enter / double-click | Open |
| Space | Quick Look |
| K / J / L / M in Quick Look | Play or pause / back 10 s / forward 10 s / mute |
| Shift+arrows in Quick Look | Left/right: 5 s back or forward, up/down: volume |
| Backspace, Alt+↑ | Parent folder |
| Alt+← / Alt+→ | Back / forward |
| Alt+Home | Home |
| Ctrl+Shift+P or Ctrl+K | Command palette: every action, place and file here, by name |
| Ctrl+L | Edit path |
| Ctrl+F | Search |
| Ctrl+H | Show hidden files |
| F5, Ctrl+R | Refresh |
| Esc | Clear search, then selection |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste |
| F2 | Rename (several selected: batch rename) |
| Delete / Shift+Delete | Move to Trash / delete permanently |
| Ctrl+Shift+N / Ctrl+Alt+N | New folder / new file |
| Ctrl+Z / Ctrl+Shift+Z or Ctrl+Y | Undo / redo |
| Ctrl+A | Select all |
| Ctrl+1 / Ctrl+2 | Grid / list view |
| Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0 | Icon size |
| Ctrl+T / Ctrl+W / Ctrl+Shift+T | New tab / close tab / reopen closed tab |
| Ctrl+Tab, Ctrl+PgDn / Ctrl+Shift+Tab, Ctrl+PgUp | Next / previous tab |
| Alt+1 … Alt+9 | Go to tab (9 = last) |
| F3 / F6 | Split view / switch side |
| Shift+F3 | Compare the sides of split view |
| Shift+F5 / Shift+F6 | Copy / move to the other side |
| F9 | Sidebar |
| Ctrl+I | Details pane |
| Ctrl+D | Bookmark current folder |
| Ctrl+, | Settings |
| Menu key | Context menu |
| Ctrl+Q | Quit |

Middle-click a folder or sidebar entry to open it in a new tab. While dragging, hold Ctrl to
copy, Shift to move, or Ctrl+Shift to create links.

### Settings

Settings (Ctrl+, or the gear button) covers colours, layout, icon size, thumbnails, hidden files,
sort order, the default search scope, git status, keyboard shortcuts, custom actions, queueing and checking copies, the sidebar and details pane, reopening tabs, and drawing
without the GPU (uses much less memory, slightly less smooth). Everything is stored in
`~/.config/kansio/kansio.conf`.

### Custom actions

Add them in *Settings → Custom actions*, or with "New custom action…" in the command palette. The
command is run by `sh`, with these filled in:

| | |
|---|---|
| `{file}` | The file with its folder |
| `{name}`, `{stem}`, `{ext}` | `song.mp3`, `song`, `mp3` |
| `{folder}` | The folder the file is in (or the one you're in, if the command names no file) |
| `{files}` | All selected files at once |

With `{file}`, `{name}`, `{stem}` or `{ext}` the command runs once for each selected file, otherwise
once. No quotes are needed around them: spaces and special characters in file names are safe either
way. For example, to convert music to Opus:

```sh
ffmpeg -n -i {file} -map 0:a -c:a libopus -b:a 160k {folder}/{stem}.opus
```

Actions are kept in `~/.config/kansio/actions.json`.

### Wallpaper colours

With colours set to "Wallpaper", Kansio picks a source colour from your wallpaper and turns the
Tokyo Night palette towards it, keeping its contrast. It changes live when the wallpaper does. The
wallpaper is found through, in order:

1. `~/.local/state/shell-new/palette.json` (`{"source": "#rrggbb"}`)
2. `~/.local/state/shell-new/wallpapers` (`MONITOR|/path` lines)
3. `hyprctl hyprpaper listactive`

### Window rules (Hyprland)

The main window's class is `kansio`, file pickers are `kansio-picker`.

## Troubleshooting

- **Icons show as boxes:** install a Nerd Font (JetBrainsMono Nerd Font).
- **An old version keeps starting after installing:** check `which -a kansio`. An earlier install
  to `/usr/local` comes first in `PATH`; remove `/usr/local/bin/kansio` and the matching files in
  `/usr/local/share`.
- **The file picker doesn't appear:** check `journalctl --user -b -u kansio-portal` and
  `journalctl --user -b -u xdg-desktop-portal`. A leftover
  `/usr/local/share/dbus-1/services/org.freedesktop.impl.portal.desktop.kansio.service` from an
  older install takes priority and must be removed.
- **A phone doesn't show up:** unlock it and pick "File transfer" (Android) or tap "Trust"
  (iPhone). `KANSIO_DEBUG_GVFS=1 kansio` lists every device Kansio sees.
- **Scrolling feels off:** `KANSIO_DEBUG_WHEEL=1 kansio` prints what your mouse sends. The speed is
  `speed` under `[scroll]` in the config file.

## Project layout

| Path | Contents |
|---|---|
| `src/main.cpp` | Startup, `--portal` and `--pick` modes |
| `src/filemodel.*` | Folder listing, sorting, selection, history, search |
| `src/fileops.*` | Copy, move, trash, rename, archives, queue, undo and redo |
| `src/thumbnails.*`, `src/thumbextra.*`, `src/coverart.*` | Thumbnails and previews |
| `src/fileinfo.*` | Details pane data (sizes, media info, text preview) |
| `src/drives.*`, `src/drives_gio.cpp` | UDisks2 drives; phones and shares through GVfs |
| `src/apps.*` | Desktop entries, default apps, launching |
| `src/actions.*` | Custom actions |
| `src/shortcuts.*` | Which key does what |
| `src/outside.*` | Starting other programs with a clean environment |
| `src/git.*` | Git status |
| `src/diskscan.*` | Disk usage and duplicate finder |
| `src/compare.*` | Comparing two folders |
| `src/portal.*` | xdg-desktop-portal FileChooser backend |
| `src/colorscheme.*` | Wallpaper colours |
| `src/fshelper.*` | Places, bookmarks, paths, settings |
| `flake.nix`, `nix/` | Nix package and NixOS module |
| `qml/` | The interface; `Theme.qml` holds colours, shapes, fonts and motion |
| `tests/` | Automatic tests |
| `shaders/` | Colour correction for video, with the compiled version next to it |
| `data/` | Desktop entry, icon, portal and service files |

## Contributing

Bug reports and pull requests are welcome. Every push and pull request is built on Arch Linux
(latest Qt) and Ubuntu 24.04 (Qt 6.4, the oldest supported) by GitHub Actions, which also run the
automatic tests. `kansio --version`
shows the version you're running; please include it in bug reports.

To run the tests yourself (they need Qt's Test module, which Arch has in `qt6-base`):

```sh
cmake -B build-tests -DKANSIO_TESTS=ON
cmake --build build-tests -j$(nproc)
ctest --test-dir build-tests --output-on-failure
```

They work in temporary folders and don't touch your files, Trash or settings. Set `KANSIO_TEST_COW`
to a folder on btrfs or XFS to include instant copies if your temporary folder is on something else.

## License

Kansio is free software, released under the [GNU General Public License v3.0](LICENSE) or
(at your option) any later version.
