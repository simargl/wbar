# wbar

A light, fast panel for X11: launchers, a taskbar, a desktop switcher, a system tray and a clock.

It started from [wbar](http://code.google.com/p/wbar/), a launch bar with zooming icons. The dock is gone and the code is written around the panel. It is built with a plain Makefile, with no GTK and no autotools.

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
| `data/questionmark.png` | `/usr/share/pixmaps/wbar/` |

`PREFIX`, `BINDIR`, `CONFIGDIR`, `PIXMAPDIR` and `DESTDIR` can be overridden. Run `make clean` before building with different paths. To remove the installed files, run `sudo make uninstall` with the same settings.

## Configuration

`wbar` reads `~/.wbar`. If that file doesn't exist, the default one is copied there on first run.

Each entry has three lines, none of them empty. Every line starts with `i:`, `c:` or `t:`.

The **first entry** sets up the panel:

```
i: unused
c: wbar --taskbar --desktops --tray --clock
t: /usr/share/fonts/TTF/Inter/Inter-Medium/10
```

- `i:` not used, but the line must be there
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

The default config uses paths and commands that may not exist on your system, including `dlauncher` and the Inter font. Edit them to match.

## Options

| Option | Meaning | Default |
|---|---|---|
| `--taskbar` | List open windows | |
| `--desktops` | Desktop switcher, shown when there is more than one desktop | |
| `--tray` | System tray | |
| `--clock` | Clock at the right end | |
| `--autohide` | Slide away until the pointer touches the screen edge; reserves no space | |
| `--pos top` | Put the panel at the top | bottom |
| `--align center` | Put the buttons in the middle instead of at the left | left |
| `--width N` | Width in percent of the screen (20-100), centered | 60 |
| `--isize N` | Icon size | 34 |
| `--pad N` | Room above and below the icons | 7 |
| `--idist N` | Space between buttons | 4 |
| `--bg 0xAARRGGBB` | Panel color and opacity | `0xe6202020` |
| `--noreload` | No "Reload panel" in the menu | |
| `--config FILE` | Use another config file | `~/.wbar` |
| `--help`, `--version` | Show help or version | |

Options given on the command line replace the whole `c:` line of the first entry. With `--config`, options come from that file's `c:` line. Unknown options, such as those of the old dock, are ignored.

## Using the panel

Real transparency needs a compositor, for example `picom`. Without one the panel blends itself over the wallpaper only.

The style follows the dark Windows 11 taskbar: 48 pixels high, with 34 pixel icons. The panel takes 60% of the screen width and the buttons start at its left. A running window has a small grey pill under it; the active window has a wider blue one and a highlight. Left click activates a window, or minimizes it if it is already active. Middle click does nothing. Drag a window's icon sideways to reorder it; the order lasts until you log out. Pinned apps can be dragged among themselves too, and their order is saved in `~/.wbar`.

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

### Icons

A window gets the icon named by its application's `.desktop` file, the same one a pinned button shows. Windows without a matching file use the icon they provide themselves.

## Hover effect

The button under the pointer gets a faint rounded highlight, and its icon shrinks slightly while pressed.

## Mouse

| Button | Action |
|---|---|
| Left | Launch; activate a window, or minimize the active one; switch desktop |
| Middle | Nothing |
| Right | Open the menu |
| Wheel | Over the desktop switcher: previous or next desktop |

## Known limitations

- A window manager with EWMH support is needed.
- The panel is horizontal only and covers one screen as a whole; multiple monitors are not handled.
- Window managers that use viewports instead of separate desktops show a single desktop.
- The tray handles XEmbed icons only.

## Project layout

```
Makefile
data/          default config and the placeholder icon
src/Main.cc    command line and startup
src/Panel.cc   panel window, layout, events
src/Draw.cc    drawing the panel and tooltips
src/Tasks.cc   taskbar, launching, pinning, menu actions
src/Menu.cc    popup menu
src/Tray.cc    system tray
src/Windows.cc what is known about each window
src/Apps.cc    desktop files and processes
src/Config.cc  the config file
src/Icons.cc   loading and scaling icons
src/Canvas.cc  pixels, text and putting them on screen
src/XUtil.cc, src/ClientPid.cc  X11 helpers
```

## Credits and license

Original wbar authors: Rodolfo Granata, Yadickson Soto and Ivan Fitenko. Released under the GNU GPL.
