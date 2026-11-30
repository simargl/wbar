/* the buttons: which windows there are, and what can be done with them */
#include <algorithm>
#include <iostream>
#include <set>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include "Panel.h"
#include "Apps.h"
#include "Icons.h"
#include "XUtil.h"

enum Action { OPEN, RESTORE, MINIMIZE, MAXIMIZE, UNMAXIMIZE, CLOSE, PIN, UNPIN,
    SETTINGS, SHOW_DESKTOP, RELOAD, EXIT };

static bool contains(const std::vector<std::string> &list, const std::string &item)
{
    return std::find(list.begin(), list.end(), item) != list.end();
}

void Panel::loadLaunchers()
{
    std::vector<Entry> entries = readConfig(opt.configFile);
    launchers.clear();
    for (size_t i = 1; i < entries.size(); i++) /* the first one is the panel's own */
    {
        Launcher l;
        l.entry = entries[i];
        l.entry.wmclass = lower(l.entry.wmclass);
        l.icon = loadIcon(l.entry.icon, opt.iconSize);
        l.win = 0;
        launchers.push_back(l);
    }
}

/* bring the buttons up to date with the windows */
void Panel::rebuild()
{
    stale = false;

    std::vector<long> count = property(display, root, "_NET_NUMBER_OF_DESKTOPS", 1);
    std::vector<long> current = property(display, root, "_NET_CURRENT_DESKTOP", 1);
    desktops = count.empty() ? 1 : (int)std::min(std::max(count[0], 1L), 32L);
    desktop = current.empty() ? -1 : (int)current[0]; /* -1: show every window */

    std::vector<long> list;
    if (opt.taskbar)
        list = property(display, root, "_NET_CLIENT_LIST", 4096);
    std::set<long> present(list.begin(), list.end());

    /* forget closed windows; those already placed keep their order */
    for (std::map<Window, Client>::iterator c = clients.begin(); c != clients.end(); )
        if (present.count(c->first))
            ++c;
        else
            clients.erase(c++);

    std::vector<long> sorted;
    std::set<long> placed;
    for (size_t i = 0; i < order.size(); i++)
        if (present.count(order[i]) && placed.insert(order[i]).second)
            sorted.push_back(order[i]);
    for (size_t i = 0; i < list.size(); i++)
        if (placed.insert(list[i]).second)
            sorted.push_back(list[i]);
    order = sorted;

    /* read new windows, and pick those of this desktop */
    std::vector<Window> shown;
    for (size_t i = 0; i < order.size(); i++)
    {
        Window w = order[i];
        if (w == window) continue;
        std::map<Window, Client>::iterator c = clients.find(w);
        if (c == clients.end())
            c = clients.insert(std::make_pair(w, watchClient(display, w))).first;
        if (c->second.listed && (desktop < 0 || c->second.desktop < 0
                || c->second.desktop == desktop))
            shown.push_back(w);
    }

    /* a pinned app that is running uses its own button, not a new one */
    std::vector<Item> next;
    std::set<Window> taken;
    for (size_t l = 0; l < launchers.size(); l++)
    {
        const std::string &wmclass = launchers[l].entry.wmclass;
        Window found = 0;
        for (size_t i = 0; i < shown.size() && !wmclass.empty(); i++)
            if (contains(clients[shown[i]].apps, wmclass)
                    && (!found || shown[i] == launchers[l].win)) /* stay with the same one */
                found = shown[i];
        launchers[l].win = found;
        if (found) taken.insert(found);

        Item it;
        it.launcher = l;
        it.win = found;
        next.push_back(it);
    }
    for (size_t i = 0; i < shown.size(); i++)
        if (!taken.count(shown[i]))
        {
            Item it;
            it.win = shown[i];
            next.push_back(it);
        }

    for (size_t i = 0; i < next.size(); i++)
        if (next[i].launcher < 0)
        {
            Client &c = clients[next[i].win];
            if (c.icon.empty())
                c.icon = windowIcon(display, next[i].win, c.apps, opt.iconSize);
        }

    Item hovered = hover >= 0 ? items[hover] : Item();
    items.swap(next);
    layout();

    if (hover >= 0)
    {
        if (hover >= (int)items.size() || !hovered.same(items[hover]))
        {
            hover = -1;
            hideTip();
        }
    }

    /* drop what refers to a window that is gone */
    if (pressed.valid() && pressed.launcher < 0 && !clients.count(pressed.win))
    {
        pressed = Item();
        dragging = false;
    }
    if (menu.isOpen() && menuItem.win && !clients.count(menuItem.win))
        menu.close();
}

/* move one element, those between shifting to make room */
template <class T> static void moveTo(T from, T to)
{
    if (from < to)
        std::rotate(from, from + 1, to + 1);
    else
        std::rotate(to, from, from + 1);
}

/* move the dragged button to the place of the one under the pointer; pinned
 * buttons and tasks each stay on their side of the separator */
void Panel::dragTo(int x)
{
    int at = itemAt(x);
    if (at < 0 || items[at].same(pressed)
            || (items[at].launcher >= 0) != (pressed.launcher >= 0))
        return;

    if (pressed.launcher >= 0)
    {
        moveTo(launchers.begin() + pressed.launcher, launchers.begin() + items[at].launcher);
        pressed.launcher = items[at].launcher;
        rebuild();
        return;
    }

    std::vector<long>::iterator from = std::find(order.begin(), order.end(), (long)pressed.win);
    std::vector<long>::iterator to = std::find(order.begin(), order.end(), (long)items[at].win);
    if (from == order.end() || to == order.end()) return;

    /* rotating keeps the windows of other desktops where they are */
    moveTo(from, to);
    rebuild();
}

/* kept on the root window, for a reload */
void Panel::saveOrder()
{
    long none = 0;
    XChangeProperty(display, root, atom(display, "_WBAR_TASK_ORDER"), XA_WINDOW, 32,
            PropModeReplace, (unsigned char *)(order.empty() ? &none : &order[0]),
            order.size());
}

/* pinned buttons keep their order in the config file */
void Panel::saveLaunchers()
{
    if (pressed.launcher == pressedLauncher
            || moveLauncher(opt.configFile, pressedLauncher, pressed.launcher))
        return;

    std::cout << "Error save config in " << opt.configFile << std::endl;
    loadLaunchers();
    stale = true;
}

/* ---- actions ---- */

void Panel::spawn(const std::string &command, const std::string &argument)
{
    if (fork() == 0)
    {
        /* the argument is passed as $0, so it needs no quoting */
        execlp("sh", "sh", "-c", command.c_str(),
                argument.empty() ? "sh" : argument.c_str(), (char *)NULL);
        _exit(127);
    }
}

/* ask the window manager to act */
void Panel::request(Window w, const char *message, long a, long b, long c)
{
    sendMessage(display, root, SubstructureNotifyMask | SubstructureRedirectMask,
            w, atom(display, message), a, b, c);
}

void Panel::switchDesktop(int number)
{
    if (number >= 0 && number < desktops && number != desktop)
        request(root, "_NET_CURRENT_DESKTOP", number, CurrentTime);
}

void Panel::activate(Window w)
{
    std::map<Window, Client>::iterator c = clients.find(w);
    if (c != clients.end() && c->second.desktop >= 0)
        request(root, "_NET_CURRENT_DESKTOP", c->second.desktop);

    XMapRaised(display, w);
    request(w, "_NET_ACTIVE_WINDOW", 2); /* 2: from a pager or panel */
}

/* launch; or bring a window up, or minimize it if it is already active */
void Panel::click(const Item &it)
{
    if (!it.win)
        spawn(launchers[it.launcher].entry.command);
    else if (it.win == active && clients.count(it.win) && !clients[it.win].minimized)
        XIconifyWindow(display, it.win, painter.screen);
    else
        activate(it.win);
}

/* ---- pinning ---- */

bool Panel::isPinned(const std::vector<std::string> &apps) const
{
    for (size_t l = 0; l < launchers.size(); l++)
        if (!launchers[l].entry.wmclass.empty() && contains(apps, launchers[l].entry.wmclass))
            return true;
    return false;
}

/* how to start the app behind a window; false if that cannot be known */
bool Panel::describe(Window w, Entry &entry)
{
    std::map<Window, Client>::iterator c = clients.find(w);
    if (c == clients.end()) return false;

    const std::vector<std::string> &apps = c->second.apps;
    if (apps.empty() || apps[0].empty() || isPinned(apps))
        return false;

    if (!findDesktopEntry(apps, entry))
    {
        long pid = windowPid(display, w);
        if (pid)
            entry.command = processCommand(pid);
        entry.title = apps[0];
    }
    entry.wmclass = apps[0];
    return !entry.command.empty() && !entry.title.empty();
}

void Panel::pin(Window w)
{
    Entry entry;
    if (!describe(w, entry)) return;

    /* an icon file: from the desktop entry, the theme, or else the window's own */
    std::string icon = !entry.icon.empty() && entry.icon[0] == '/'
            ? entry.icon : themeIcon(entry.icon, opt.iconSize);
    if (icon.empty())
        icon = themeIcon(entry.wmclass, opt.iconSize);

    if (icon.empty() && entry.wmclass.find('/') == std::string::npos)
    {
        const char *home = getenv("HOME");
        std::string dir = std::string(home ? home : ".") + "/.wbar-icons";
        mkdir(dir.c_str(), 0755);
        std::string path = dir + "/" + entry.wmclass + ".png";
        Bitmap own = clients[w].icon;
        if (own.empty())
            own = windowIcon(display, w, clients[w].apps, opt.iconSize);
        if (saveIcon(own, path)) icon = path;
    }
    if (icon.empty())
        icon = std::string(PIXMAPDIR) + "/" + PACKAGE_NAME + "/questionmark.png";
    entry.icon = icon;

    if (!addLauncher(opt.configFile, entry))
    {
        std::cout << "Error save config in " << opt.configFile << std::endl;
        return;
    }
    loadLaunchers();
    hover = -1;
    rebuild();
}

void Panel::unpin(int launcher)
{
    if (!removeLauncher(opt.configFile, launcher))
    {
        std::cout << "Error save config in " << opt.configFile << std::endl;
        return;
    }
    loadLaunchers();
    hover = -1;
    rebuild();
}

/* ---- right click menu ---- */

void Panel::openMenu(int index, int x)
{
    menu.close();
    hideTip();
    if (!font.loaded()) /* nothing to write a menu with: just reload */
    {
        if (opt.reload) choose(RELOAD);
        return;
    }

    menuItem = index >= 0 ? items[index] : Item();
    Window w = menuItem.win;

    Entry unused;
    if (menuItem.launcher >= 0)
    {
        menu.add(w ? "Open new window" : "Open", OPEN);
        menu.add("Unpin from taskbar", UNPIN);
    }
    else if (w && describe(w, unused))
        menu.add("Pin to taskbar", PIN);

    if (w)
    {
        const Client &c = clients[w];
        menu.separator();
        menu.add(c.minimized ? "Restore" : "Minimize", c.minimized ? RESTORE : MINIMIZE);
        menu.add(c.maximized ? "Unmaximize" : "Maximize", c.maximized ? UNMAXIMIZE : MAXIMIZE);
        menu.separator();
        menu.add("Close window", CLOSE);
    }
    else if (!menuItem.valid())
    {
        menu.add("Show desktop", SHOW_DESKTOP);
        menu.add("Taskbar settings", SETTINGS);
        menu.separator();
        if (opt.reload)
            menu.add("Reload panel", RELOAD);
        menu.add("Exit panel", EXIT);
    }

    menu.show(panelX + x, opt.top ? height + 6 : screenH - height - 6, opt.top, screenW);
}

void Panel::choose(int action)
{
    Window w = menuItem.win;

    switch (action)
    {
    case OPEN: spawn(launchers[menuItem.launcher].entry.command); break;
    case PIN: pin(w); break;
    case UNPIN: unpin(menuItem.launcher); break;
    case RESTORE: activate(w); break;
    case MINIMIZE: XIconifyWindow(display, w, painter.screen); break;
    case MAXIMIZE:
    case UNMAXIMIZE:
        if (action == MAXIMIZE) activate(w);
        request(w, "_NET_WM_STATE", action == MAXIMIZE ? 1 : 0,
                atom(display, "_NET_WM_STATE_MAXIMIZED_VERT"),
                atom(display, "_NET_WM_STATE_MAXIMIZED_HORZ"));
        break;
    case CLOSE: request(w, "_NET_CLOSE_WINDOW", CurrentTime, 2); break;
    case SHOW_DESKTOP:
    {
        std::vector<long> shown = property(display, root, "_NET_SHOWING_DESKTOP", 1);
        request(root, "_NET_SHOWING_DESKTOP", shown.empty() || !shown[0] ? 1 : 0);
        break;
    }
    case SETTINGS:
        spawn("command -v system-text-editor >/dev/null && exec system-text-editor \"$0\"; "
              "exec xdg-open \"$0\"", opt.configFile);
        break;
    case RELOAD:
        saveOrder();
        if (tray) tray->release(); /* they dock again with the new panel */
        XSync(display, False);
        execvp(restartArgv[0], restartArgv);
        std::cout << "Error run program: " << restartArgv[0] << std::endl;
        break;
    case EXIT: quit = true; break;
    }
}
