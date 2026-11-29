# wbar

A light, fast launch bar for X11. It runs as a panel with a taskbar and clock, or as a dock with zooming icons.

This is a trimmed and fixed version of [wbar](http://code.google.com/p/wbar/): only the bar itself, built with a plain Makefile. There is no GTK dependency and no autotools.

## Changes from the original

- Removed the GTK configuration tool (`wbar-config`)
- Replaced autotools with a single Makefile
- Added a glass-style dock: blurred wallpaper behind a rounded panel whose ends don't stretch
- Added a panel mode with taskbar, clock, drag reordering, right-click menus and optional autohide
- Fixed crashes, memory errors and taskbar bugs

## Requirements

A C++ compiler, make, pkg-config, libX11, libXcomposite, libXdamage and Imlib2.

| Distribution | Install |
|---|---|
| Debian, Ubuntu | `sudo apt install g++ make pkg-config libx11-dev libxcomposite-dev libxdamage-dev libimlib2-dev` |
| Arch | `sudo pacman -S --needed base-devel libx11 libxcomposite libxdamage imlib2` |
| Fedora | `sudo dnf install gcc-c++ make pkgconf-pkg-config libX11-devel libXcomposite-devel libXdamage-devel imlib2-devel` |

## Build and install

```sh
make
sudo make install
wbar
```

| File | Installed to |
|---|---|
| `wbar` | `/usr/bin/` |
| `data/wbar.cfg` | `/etc/wbar/` (replaced on every install) |
| `data/dock-glass.png`, `data/questionmark.png` | `/usr/share/pixmaps/wbar/` |

`PREFIX`, `BINDIR`, `CONFIGDIR`, `PIXMAPDIR` and `DESTDIR` can be overridden. Run `make clean` before building with different paths. To remove the installed files, run `sudo make uninstall` with the same settings.

## Configuration

`wbar` reads `~/.wbar`. If that file doesn't exist, the default one is copied there on first run.

Each entry has three lines, none of them empty. Every line starts with `i:`, `c:` or `t:`.

The **first entry** sets up the bar:

```
i: /usr/share/pixmaps/wbar/dock-glass.png
c: wbar --panel --width 60 --taskbar --desktops --tray --clock --isize 36 --pad 8 --idist 6
t: /usr/share/fonts/TTF/Inter/Inter-Medium/10
```

- `i:` background image of the bar
- `c:` the `wbar` command with its options
- `t:` label font: path to a `.ttf` file **without** the extension, then `/` and the size

**Each following entry** is a launcher:

```
i: /usr/share/icons/hicolor/48x48/apps/terminal-tango.png
c: system-terminal-emulator
t: Terminal
```

- `i:` icon image
- `c:` command to run
- `t:` label

The default config uses paths and commands that may not exist on your system, including `dlauncher`, the Inter font and the `system-*` launchers. Edit them to match.

## Options

| Option | Meaning | Default |
|---|---|---|
| `--pos P` | `top`, `bottom`, `left`, `right`, `center`, `top-left`, `top-right`, `bot-left`, `bot-right` | `right` |
| `--isize N` | Icon size in pixels | 32 |
| `--idist N` | Space between icons | 1 |
| `--zoomf F` | Zoom factor on hover | 1.8 |
| `--jumpf F` | Jump factor on hover | 1.0 |
| `--nanim N` | Number of animated icons (use an odd number) | 5 |
| `--offset N` | Distance from the screen edge | 0 |
| `--vbar` | Vertical bar | |
| `--grow` | Invert the direction icons grow | |
| `--above-desk` | Run above a desktop application such as xfdesktop | |
| `--taskbar` | Show open windows after the launchers | |
| `--bpress` | Press effect on click | |
| `--dblclk MS` | Require a double click within MS milliseconds | single click |
| `--noreload` | Disable reload on right click | |
| `--nofont` | Hide labels | |
| `--balfa N` | Bar opacity (0-100) | |
| `--falfa N` | Opacity when unfocused (0-100) | |
| `--rsize N` | Icon reflection size, percent (0-100) | 0 |
| `--filter N` | Color filter: 0 none, 1 hovered, 2 others, 3 all | 0 |
| `--fc 0xAARRGGBB` | Filter color | `0xff00c800` |
| `--config FILE` | Use another config file | `~/.wbar` |
| `--help`, `--version` | Show help or version | |

## Panel mode

`--panel` turns `wbar` into a panel: launchers on the left, open windows next, clock on the right. The default config uses it.

| Option | Meaning | Default |
|---|---|---|
| `--panel` | Panel instead of the dock | |
| `--width N` | Width in percent of the screen (20-100), centered | 100 |
| `--taskbar` | List open windows | |
| `--desktops` | Desktop switcher, shown when there is more than one desktop | |
| `--tray` | System tray left of the clock | |
| `--clock` | Clock at the right end | |
| `--autohide` | Slide away until the pointer touches the screen edge; reserves no space | |
| `--pos top` | Put the panel at the top | bottom |
| `--isize N` | Icon size | 36 |
| `--pad N` | Room above and below the icons | 8 |
| `--idist N` | Extra space between icons | 6 |
| `--zoomf F` | Zoom of the hovered icon, within the panel height | 1.0 (none) |
| `--bg 0xAARRGGBB` | Panel color and opacity | `0xb41e1e24` |

The panel uses only `--noreload` from the other dock options, and ignores the `i:` image of the first entry.

Real transparency needs a compositor, for example `picom`. Without one the panel blends itself over the wallpaper only.

A running window has a short mark at the screen edge; the active window has a longer blue mark and a highlight. Left click activates a window, or minimizes it if it is already active. Middle click does nothing. Drag a window's icon sideways to reorder it; the order lasts until you log out.

Right click opens a menu:

| Right click on | Menu |
|---|---|
| A window | Pin to taskbar, Minimize or Restore, Maximize or Unmaximize, Close window |
| A pinned app | Open (or Open new window), Unpin from taskbar, plus the window actions while it runs |
| Empty space | Show desktop, Taskbar settings (opens the config file), Reload panel, Exit panel |

A click elsewhere or Escape closes the menu.

### Desktops

The taskbar lists only the windows of the current desktop, plus windows set to show on all desktops. With `--desktops`, numbered buttons switch desktops: click one, or turn the mouse wheel over them. A pinned app counts as running only while it has a window on the current desktop, so clicking it elsewhere starts it again. How many desktops there are is set in your window manager.

### System tray

The tray uses the X11 (XEmbed) system tray protocol. Apps that only offer a StatusNotifierItem or AppIndicator icon over D-Bus don't appear in it. The icons are drawn on the panel itself, so they share its background; this needs the X server's Composite and Damage extensions, which Xorg normally has. Old icons that can't draw transparency may show a faint dark edge. Only one tray can run at a time.

### Pinned apps

FLTK programs that don't set their own window class all report `FLTK`. `wbar` tells them apart by the name of the running program. Programs that don't report their process ID, such as those built with FLTK before 1.3.4, are looked up through the X server's X-Resource extension.

Pins are the launcher entries in `~/.wbar`. Pinning adds an entry and unpinning removes it. A pinned entry has a fourth line, `w:`, with the window class; while a window of that class is open, it uses the pinned button.

The command and icon come from the app's `.desktop` file when one matches, otherwise from the running process. "Pin to taskbar" is not offered if neither is available. Check the new `c:` line if a pinned app opens the wrong thing. Window icons with no theme file are saved in `~/.wbar-icons/`.

Options given on the command line replace the whole `c:` line of the first entry. With `--config`, options come from that file's `c:` line.

## Mouse

| Button | Action |
|---|---|
| Left | Launch. On a window: activate or minimize in the panel, focus in the dock |
| Middle | Dock mode only: minimize a taskbar window |
| Right | Panel: open a menu. Dock: reload the config |

## Known limitations

- The panel needs a window manager with EWMH support.
- The panel is horizontal only and covers one screen as a whole; multiple monitors are not handled.
- Window managers that use viewports instead of separate desktops show a single desktop.
- The tray handles XEmbed icons only.
- In dock mode, labels are drawn over the icons and the blur covers the wallpaper only.

## Project layout

```
Makefile
src/    source code
data/   default config and dock image
```

## Credits and license

Original wbar authors: Rodolfo Granata, Yadickson Soto and Ivan Fitenko. Released under the GNU GPL.
