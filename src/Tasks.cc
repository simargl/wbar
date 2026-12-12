/* the buttons: which windows there are, and what can be done with them */
#include <algorithm>
#include <iostream>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include "Panel.h"
#include "Apps.h"
#include "Icons.h"
#include "XUtil.h"

enum Action { OPEN, RESTORE, MINIMIZE, MAXIMIZE, UNMAXIMIZE, CLOSE, PIN, UNPIN,
    SETTINGS, SHOW_DESKTOP, RELOAD, EXIT, CLOSE_ALL, MINIMIZE_ALL, RESTORE_ALL };

static bool contains(const std::vector<std::string> &list, const std::string &item)
{
    return std::find(list.begin(), list.end(), item) != list.end();
}

void Panel::loadLaunchers()
{
    std::vector<Entry> entries = readConfig(opt.launchersFile());
    launchers.clear();
    for (size_t i = 0; i < entries.size(); i++)
    {
        Launcher l;
        l.entry = entries[i];
        l.entry.wmclass = lower(l.entry.wmclass);
        l.icon = loadIcon(l.entry.icon, opt.iconSize);
        l.win = 0;
        launchers.push_back(l);
    }
}

/* the window of a button a click goes to: the active one, else the one used last */
Window Panel::representative(const std::vector<Window> &wins) const
{
    Window best = wins[0];
    long stamp = -1;
    for (size_t i = 0; i < wins.size(); i++)
    {
        if (wins[i] == active) return wins[i];
        std::map<Window, long>::const_iterator u = used.find(wins[i]);
        if (u != used.end() && u->second > stamp)
        {
            best = wins[i];
            stamp = u->second;
        }
    }
    return best;
}

bool Panel::needsAttention(const Item &it) const
{
    for (size_t i = 0; i < it.wins.size(); i++)
        if (it.wins[i] != active && attention.count(it.wins[i]))
            return true;
    return false;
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

    for (std::map<Window, long>::iterator u = used.begin(); u != used.end(); )
        if (present.count(u->first))
            ++u;
        else
            used.erase(u++);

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

    /* windows asking for attention; the button flashes when a new one starts */
    std::set<Window> asking;
    bool fresh = false;
    for (std::map<Window, Client>::iterator c = clients.begin(); c != clients.end(); ++c)
    {
        if (!c->second.attention())
            acked.erase(c->first);
        else if (c->first == active)
            acked.insert(c->first); /* seen, so it won't ask again by itself */
        else if (!acked.count(c->first))
        {
            asking.insert(c->first);
            if (!attention.count(c->first)) fresh = true;
        }
    }
    for (std::set<Window>::iterator a = acked.begin(); a != acked.end(); )
        if (clients.count(*a))
            ++a;
        else
            acked.erase(a++);
    attention = asking;
    if (fresh) flashEnd = nowMs() + 3000;

    /* a pinned app that is running uses its own button; other windows are
     * grouped by application */
    std::vector<Item> next;
    std::set<Window> taken;
    for (size_t l = 0; l < launchers.size(); l++)
    {
        const std::string &wmclass = launchers[l].entry.wmclass;
        Item it;
        it.launcher = l;
        for (size_t i = 0; i < shown.size() && !wmclass.empty(); i++)
            if (contains(clients[shown[i]].apps, wmclass))
                it.wins.push_back(shown[i]);
        if (!it.wins.empty())
        {
            it.win = representative(it.wins);
            if (!opt.group) it.wins.assign(1, it.win);
            taken.insert(it.wins.begin(), it.wins.end());
        }
        launchers[l].win = it.win;
        next.push_back(it);
    }

    std::map<std::string, size_t> groups;
    for (size_t i = 0; i < shown.size(); i++)
    {
        if (taken.count(shown[i])) continue;

        const Client &c = clients[shown[i]];
        char own[32];
        snprintf(own, sizeof(own), "w:%lu", (unsigned long)shown[i]);
        std::string key = opt.group && !c.apps.empty() && !c.apps[0].empty()
                ? "a:" + c.apps[0] : own;

        std::map<std::string, size_t>::iterator g = groups.find(key);
        if (g == groups.end())
        {
            Item it;
            it.key = key;
            groups[key] = next.size();
            next.push_back(it);
            g = groups.find(key);
        }
        next[g->second].wins.push_back(shown[i]);
    }
    for (size_t i = 0; i < next.size(); i++)
        if (next[i].launcher < 0)
            next[i].win = representative(next[i].wins);

    /* every window's icon: a button shows one, the preview shows all */
    for (size_t i = 0; i < next.size(); i++)
        for (size_t k = 0; k < next[i].wins.size(); k++)
        {
            Client &c = clients[next[i].wins[k]];
            if (c.icon.empty())
                c.icon = windowIcon(display, next[i].wins[k], c.apps, opt.iconSize);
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
    if (tipOpen)
        showTip(false); /* the windows of its button may have changed */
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

    /* all windows of the group move together, to before or after the target's */
    int from = -1;
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].same(pressed)) from = i;
    if (from < 0) return;

    const std::vector<Window> &a = items[from].wins, &b = items[at].wins;
    std::vector<long> rest, moved;
    for (size_t i = 0; i < order.size(); i++)
        (std::find(a.begin(), a.end(), (Window)order[i]) != a.end() ? moved : rest).push_back(order[i]);

    size_t first = rest.size(), last = 0;
    for (size_t i = 0; i < rest.size(); i++)
        if (std::find(b.begin(), b.end(), (Window)rest[i]) != b.end())
        {
            first = std::min(first, i);
            last = i;
        }
    if (first == rest.size()) return;

    rest.insert(rest.begin() + (from < at ? last + 1 : first), moved.begin(), moved.end());
    order = rest; /* other desktops' windows keep their places in it */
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
            || moveLauncher(opt.launchersFile(), pressedLauncher, pressed.launcher))
        return;

    std::cout << "Error save config in " << opt.launchersFile() << std::endl;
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

/* launch; or bring a window up, or minimize it if it is already active;
 * with several windows, the next one */
void Panel::click(const Item &it)
{
    if (!it.win)
        spawn(launchers[it.launcher].entry.command);
    else if (it.wins.size() > 1)
    {
        std::vector<Window>::const_iterator a = std::find(it.wins.begin(), it.wins.end(), active);
        if (a == it.wins.end() || (clients.count(*a) && clients[*a].minimized))
            activate(it.win);
        else
            activate(*(a + 1 == it.wins.end() ? it.wins.begin() : a + 1));
    }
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
        std::string dir = opt.iconsDir();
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

    if (!addLauncher(opt.launchersFile(), entry))
    {
        std::cout << "Error save config in " << opt.launchersFile() << std::endl;
        return;
    }
    loadLaunchers();
    hover = -1;
    rebuild();
}

void Panel::unpin(int launcher)
{
    if (!removeLauncher(opt.launchersFile(), launcher))
    {
        std::cout << "Error save config in " << opt.launchersFile() << std::endl;
        return;
    }
    loadLaunchers();
    hover = -1;
    rebuild();
}

/* ---- right click menu ---- */

void Panel::addWindowActions(Window w)
{
    const Client &c = clients[w];
    menu.add(c.minimized ? "Restore" : "Minimize", c.minimized ? RESTORE : MINIMIZE);
    menu.add(c.maximized ? "Unmaximize" : "Maximize", c.maximized ? UNMAXIMIZE : MAXIMIZE);
    menu.separator();
    menu.add("Close window", CLOSE);
}

/* right click on a window's picture in the preview: the menu of that one window */
void Panel::openWindowMenu(Window w, int screenX)
{
    menu.close();
    hideTip();
    if (!font.loaded() || clients.find(w) == clients.end()) return;

    menuItem = Item();
    menuItem.win = w;
    menuItem.wins.push_back(w);
    addWindowActions(w);
    menu.show(screenX, opt.top ? height + 6 : screenH - height - 6, opt.top, screenW);
}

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
        menu.separator();
        if (menuItem.wins.size() > 1)
        {
            /* a group: what is done to the button is done to all its windows */
            bool allMinimized = true;
            for (size_t i = 0; i < menuItem.wins.size(); i++)
                if (!clients[menuItem.wins[i]].minimized)
                    allMinimized = false;
            menu.add(allMinimized ? "Restore all windows" : "Minimize all windows",
                    allMinimized ? RESTORE_ALL : MINIMIZE_ALL);
            menu.separator();
            menu.add("Close all windows", CLOSE_ALL);
        }
        else
            addWindowActions(w);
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
    if (action >= SNI_MENU)
    {
        notifierChoose(action - SNI_MENU);
        return;
    }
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
    case MINIMIZE_ALL:
        for (size_t i = 0; i < menuItem.wins.size(); i++)
            XIconifyWindow(display, menuItem.wins[i], painter.screen);
        break;
    case RESTORE_ALL:
        for (size_t i = 0; i < menuItem.wins.size(); i++)
            if (menuItem.wins[i] != w)
                activate(menuItem.wins[i]);
        activate(w); /* the one used last ends up on top */
        break;
    case CLOSE: request(w, "_NET_CLOSE_WINDOW", CurrentTime, 2); break;
    case CLOSE_ALL:
        for (size_t i = 0; i < menuItem.wins.size(); i++)
            request(menuItem.wins[i], "_NET_CLOSE_WINDOW", CurrentTime, 2);
        break;
    case SHOW_DESKTOP:
    {
        std::vector<long> shown = property(display, root, "_NET_SHOWING_DESKTOP", 1);
        request(root, "_NET_SHOWING_DESKTOP", shown.empty() || !shown[0] ? 1 : 0);
        break;
    }
    case SETTINGS:
        spawn("command -v system-text-editor >/dev/null && exec system-text-editor \"$0\"; "
              "exec xdg-open \"$0\"", opt.settingsFile());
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
