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
| `data/wbar.conf` | `/etc/wbar/` (default settings, replaced on every install) |
| `data/launchers` | `/etc/wbar/` (default pinned apps, replaced on every install) |
| `data/questionmark.png` | `/usr/share/pixmaps/wbar/` |

`PREFIX`, `BINDIR`, `CONFIGDIR`, `PIXMAPDIR` and `DESTDIR` can be overridden. Run `make clean` before building with different paths. To remove the installed files, run `sudo make uninstall` with the same settings.

## Configuration

Everything lives in one folder, `~/.config/wbar/` (or `$XDG_CONFIG_HOME/wbar/`):

| Path | Holds |
|---|---|
| `wbar.conf` | Settings |
| `launchers` | Pinned apps |
| `icons/` | Icons saved for pinned windows |

On first run the missing files are copied from `/etc/wbar/`. Your own files are never overwritten. `wbar --config FOLDER` uses another folder. The old `~/.wbar` file is not read.

### wbar.conf

One `key = value` per line. `#` starts a comment. Unknown keys and bad values are reported on the terminal and skipped. Changes apply after "Reload panel" in the menu or a restart.

| Key | Meaning | Default |
|---|---|---|
| `position` | `top` or `bottom` | `bottom` |
| `width` | Width in percent of the screen (20-100), centered | `50` |
| `align` | `left` or `center` for the buttons | `left` |
| `icon_size` | Icon size in pixels | `34` |
| `padding` | Room above and below the icons | `7` |
| `spacing` | Space between buttons | `4` |
| `background` | Panel color and opacity, `0xAARRGGBB` | `0xe6202020` |
| `taskbar` | List open windows | `no` |
| `group_windows` | One button for all windows of an app | `yes` |
| `desktops` | Desktop switcher, shown when there is more than one desktop | `no` |
| `tray` | System tray | `no` |
| `notifier` | StatusNotifier icons in the tray (see System tray); `no` leaves those programs to the XEmbed tray | `yes` |
| `clock` | Clock at the right end | `no` |
| `autohide` | Slide away until the pointer touches the screen edge; reserves no space | `no` |
| `reload_menu` | "Reload panel" in the menu | `yes` |
| `font` | Path to a `.ttf` file **without** the extension, then `/` and the size | `/usr/share/fonts/TTF/Inter/Inter-Medium/10` |

If the font can't be loaded, wbar says so and uses DejaVu Sans, Liberation Sans, Noto Sans or another common font it finds under `/usr/share/fonts`.

The installed `wbar.conf` turns on the taskbar, desktops, tray and clock. Yes/no values also accept true/false, on/off and 1/0.

### launchers

Each pinned app has three lines, `i:` icon image, `c:` command and `t:` label:

```
i: /usr/share/icons/hicolor/48x48/apps/terminal-tango.png
c: system-terminal-emulator
t: Terminal
```

Entries are separated by an empty line; `#` lines are comments and are kept. Pinning, unpinning and dragging pinned apps edit this file. The default entry starts [wlaunch](../wlaunch), which toggles itself, so the same click opens and closes it.

## Using the panel

Real transparency needs a compositor, for example `picom`. Without one the panel blends itself over the wallpaper only.

The style follows the dark Windows 11 taskbar: 48 pixels high, with 34 pixel icons. The panel takes 50% of the screen width and the buttons start at its left. A running window has a small grey pill under it; the active window has a wider blue one and a highlight. Left click activates a window, or minimizes it if it is already active. Middle click does nothing. Drag a window's icon sideways to reorder it; the order lasts until you log out. Pinned apps can be dragged among themselves too, and their order is saved in `launchers`.

Right click opens a menu:

| Right click on | Menu |
|---|---|
| A window | Pin to taskbar, Minimize or Restore, Maximize or Unmaximize, Close window |
| A group of windows | Pin to taskbar, Minimize all windows or Restore all windows, Close all windows |
| A pinned app | Open (or Open new window), Unpin from taskbar, plus the window or group actions while it runs |
| A picture in the preview | Minimize or Restore, Maximize or Unmaximize, Close window, for that window only |
| Empty space | Show desktop, Taskbar settings (opens `wbar.conf`), Reload panel, Exit panel |

A click elsewhere or Escape closes the menu.

### Previews and groups

Windows of the same application share one button, with two thin lines at its right edge. Left click brings up the window used last, or the next one if one of them is already active. `group_windows = no` gives every window its own button. A pinned app's button holds all windows of that app.

Pointing at a button for half a second opens a preview of its windows: a picture, an icon and the title for each. Pointing at a picture brings that window to the front and gives it focus. Click a picture to hide the preview and keep that window. Point at one and an x appears at its top right; click it, or middle click the picture, to close that window. Moving between buttons changes the preview at once. An idle pinned app shows its name instead.

The pictures come from the compositor, so with one running every window has a live-looking picture, taken when the preview opens. Without a compositor only the active window can be read from the screen; the others show their icon. Minimized windows keep their last picture.

A window asking for attention (the `demands attention` state or the urgency hint) makes its button orange and pulse for three seconds, then stay orange until you switch to it.

### Desktops

The taskbar lists only the windows of the current desktop, plus windows set to show on all desktops. With `desktops = yes`, numbered buttons switch desktops: click one, or turn the mouse wheel over them. A pinned app counts as running only while it has a window on the current desktop, so clicking it elsewhere starts it again. How many desktops there are is set in your window manager.

### System tray

The tray handles both kinds of icon programs use: the X11 (XEmbed) system tray protocol, and StatusNotifierItem, which Qt, KDE, Electron and libappindicator programs (transmission-gtk, for example) use over D-Bus. wbar talks to the session bus by itself, with no libdbus or other library needed. It becomes the "StatusNotifierWatcher" programs register with, or, if a desktop already runs one, joins it. Without a session bus only XEmbed icons work. XEmbed icons come first, then StatusNotifier ones. With `notifier = no` wbar stays out of D-Bus: libappindicator programs such as transmission-gtk then fall back to XEmbed and show their own GTK menu, at the price of the programs that only speak StatusNotifier.

StatusNotifier icons are drawn by wbar. Left click activates the program, or opens its menu if it only has a menu. Middle click is its secondary action and the wheel scrolls (volume programs use this). Right click opens its menu, drawn in wbar's own style; submenus replace the menu with a Back entry. A program that offers no menu is asked to show its own. Icons given by name are looked up as png files in the program's own theme folder, then in your icon theme (from the GTK settings), hicolor and the other themes; a program that only has an svg icon, which wbar can't draw, gets a grey dot. XEmbed icons are drawn on the panel itself, so they share its background; this needs the X server's Composite and Damage extensions, which Xorg normally has. Old icons that can't draw transparency may show a faint dark edge. Only one tray can run at a time. Right after start-up the panel announces the tray again a few times, so programs that started at about the same time find it. A new icon is also asked to paint itself again a few times in its first seconds, because some programs (transmission-gtk, for one) ignore the first request and would otherwise leave an empty space. With `WBAR_TRAY_DEBUG=1` in the environment, wbar prints what it finds when an icon docks and what it reads from it.

### Pinned apps

FLTK programs that don't set their own window class all report `FLTK`. `wbar` tells them apart by the name of the running program. Programs that don't report their process ID, such as those built with FLTK before 1.3.4, are looked up through the X server's X-Resource extension.

Pins are the entries in `launchers`. Pinning adds an entry and unpinning removes it. A pinned entry has a fourth line, `w:`, with the window class; while a window of that class is open, it uses the pinned button.

The command and icon come from the app's `.desktop` file when one matches, otherwise from the running process. "Pin to taskbar" is not offered if neither is available. Check the new `c:` line if a pinned app opens the wrong thing. Window icons with no theme file are saved in `~/.config/wbar/icons/`.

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
- StatusNotifier menus show text, check marks and submenus; icons inside menus are not shown. Tooltips of tray icons are not shown.

## Project layout

```
Makefile
data/          default config and the placeholder icon
src/Main.cc    startup and --config
src/Panel.cc   panel window, layout, events
src/Draw.cc    drawing the panel and tooltips
src/Tasks.cc   taskbar, launching, pinning, menu actions
src/Menu.cc    popup menu
src/Tray.cc    system tray (XEmbed)
src/Sni.cc     StatusNotifier tray and menus
src/DBus.cc    a small D-Bus client
src/Windows.cc what is known about each window
src/Apps.cc    desktop files and processes
src/Config.cc  config folder and launchers file
src/Settings.cc wbar.conf
src/Icons.cc   loading and scaling icons
src/Canvas.cc  pixels, text and putting them on screen
src/Thumb.cc   pictures of windows for the previews
src/XUtil.cc, src/ClientPid.cc  X11 helpers
```

## Credits and license

Original wbar authors: Rodolfo Granata, Yadickson Soto and Ivan Fitenko. Released under the GNU GPL.
