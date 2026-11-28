# wbar

A light, fast launch bar for X11 with zooming icons, here with a glass-style dock theme.

This is a trimmed and fixed version of [wbar](http://code.google.com/p/wbar/): only the bar itself, built with a plain Makefile. There is no GTK dependency and no autotools.

## Changes from the original

- Removed the GTK configuration tool (`wbar-config`)
- Replaced autotools with a single Makefile
- Added a glass-style dock: blurred wallpaper behind a rounded panel whose ends don't stretch
- Added a panel mode and a clock
- Fixed crashes, memory errors and taskbar bugs

## Requirements

A C++ compiler, make, pkg-config, libX11 and Imlib2.

| Distribution | Install |
|---|---|
| Debian, Ubuntu | `sudo apt install g++ make pkg-config libx11-dev libimlib2-dev` |
| Arch | `sudo pacman -S --needed base-devel libx11 imlib2` |
| Fedora | `sudo dnf install gcc-c++ make pkgconf-pkg-config libX11-devel imlib2-devel` |

## Build and install

```sh
make
sudo make install
wbar
```

| File | Installed to |
|---|---|
| `wbar` | `/usr/local/bin/` |
| `data/wbar.cfg` | `/usr/local/share/wbar/` |
| `data/dock-glass.png`, `data/questionmark.png` | `/usr/share/pixmaps/wbar/` |

`PREFIX`, `BINDIR`, `CONFIGDIR`, `PIXMAPDIR` and `DESTDIR` can be overridden. Run `make clean` before building with different paths. To remove the installed files, run `sudo make uninstall` with the same settings.

## Configuration

`wbar` reads `~/.wbar`. If that file doesn't exist, the default one is copied there on first run.

Each entry has three lines, none of them empty. Every line starts with `i:`, `c:` or `t:`.

The **first entry** sets up the bar:

```
i: /usr/share/pixmaps/wbar/dock-glass.png
c: wbar --panel --taskbar --clock --grow --pos top --isize 48 --idist 3 --nanim 3 --zoomf 1.5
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

The default config uses paths and commands that may not exist on your system, including the Inter font and the `system-*` launchers. Edit them to match.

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
| `--panel` | Stay above other windows and reserve screen space | |
| `--clock` | Show a clock as the last item | |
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

Options given on the command line replace the whole `c:` line of the first entry. With `--config`, options come from that file's `c:` line.

## Mouse

| Button | Action |
|---|---|
| Left | Launch, or focus a window in the taskbar |
| Middle | Minimize a taskbar window |
| Right | Reload the config |

## Known limitations

- Labels are drawn over the icons, not above them.
- The blur applies to the wallpaper only, not to windows behind the bar.
- If the wallpaper can't be read, the background may look wrong.
- `--taskbar` and `--panel` need a window manager that supports EWMH.
- The bar does not shrink when many windows are open, so it can grow wider than the screen.
- `--panel` assumes a single monitor. On a top panel, add `--grow` so icons zoom downward.
- `--clock` needs a label font in the first `t:` line.

## Project layout

```
Makefile
src/    source code
data/   default config and dock image
```

## Credits and license

Original wbar authors: Rodolfo Granata, Yadickson Soto and Ivan Fitenko. Released under the GNU GPL.
