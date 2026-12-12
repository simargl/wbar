/* the panel window: setup, layout, events and the main loop */
#include <algorithm>
#include <unistd.h>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <X11/Xatom.h>
#include "Panel.h"
#include "Layout.h"
#include "XUtil.h"

#define HIDE_DELAY_MS 600

static std::string clockNow()
{
    char text[16] = "";
    time_t now = time(NULL);
    strftime(text, sizeof(text), "%H:%M", localtime(&now));
    return text;
}

/* the first of some common fonts that is installed, as a path without .ttf */
static std::string fallbackFont()
{
    static const char *const names[] = {
        "dejavu/DejaVuSans", "TTF/DejaVuSans", "truetype/dejavu/DejaVuSans",
        "liberation/LiberationSans-Regular", "truetype/liberation/LiberationSans-Regular",
        "liberation-sans/LiberationSans-Regular", "TTF/LiberationSans-Regular",
        "noto/NotoSans-Regular", "truetype/noto/NotoSans-Regular", "google-noto/NotoSans-Regular",
        "ubuntu/Ubuntu-R", "truetype/ubuntu/Ubuntu-R", "freefont/FreeSans",
        "truetype/freefont/FreeSans", "cantarell/Cantarell-Regular", "droid/DroidSans",
        "truetype/droid/DroidSans" };
    static const char *const roots[] = { "/usr/share/fonts/", "/usr/local/share/fonts/" };
    for (size_t r = 0; r < sizeof(roots) / sizeof(roots[0]); r++)
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        {
            std::string path = std::string(roots[r]) + names[i];
            if (access((path + ".ttf").c_str(), R_OK) == 0)
                return path;
        }
    return "";
}

/* the label font, and a smaller one for the secondary text */
void Panel::loadFonts(const std::string &path, int pt)
{
    char size[16];
    snprintf(size, sizeof(size), "/%d", pt);
    font.load(path + size);
    snprintf(size, sizeof(size), "/%d", std::max(pt - 2, 6));
    smallFont.load(path + size);
}

Panel::Panel(const Options &options, char **argv)
    : opt(options), restartArgv(argv), display(NULL), root(None), window(None), tip(None),
      menu(painter, font), tray(NULL), deskX(0), deskW(0), trayX(0),
      clockX(0), clockW(0), active(0), desktops(1), desktop(0), stale(true), dirty(true),
      hover(-1), pressedDesk(-1), pressX(0), pressedLauncher(-1), dragging(false), pointerInside(false),
      wantShown(true), quit(false), hideAt(0), notifierX(0), announceAt(0), announced(0), flashing(false), wasFlashing(false),
      flashPhase(0), flashEnd(0), usedCounter(0), tipOpen(false), previewOpen(false),
      tipAt(0), tipHideAt(0), cardHover(-1), tipX(0), tipY(0), tipW(0), tipH(0), closeHover(false)
{
    opt.iconSize = std::min(std::max(opt.iconSize, 8), 256);
    opt.pad = std::min(std::max(opt.pad, 2), 64);
    opt.spacing = std::min(std::max(opt.spacing, 0), 64);
    opt.widthPercent = std::min(std::max(opt.widthPercent, 20), 100);

    painter.open();
    display = painter.display;
    root = painter.root;
    height = visible = opt.iconSize + 2 * opt.pad;
    screenW = DisplayWidth(display, painter.screen);
    screenH = DisplayHeight(display, painter.screen);
    setGeometry();

    /* label font from the config, "path/size"; a common one if that can't be loaded */
    int pt = 10;
    size_t slash = opt.font.rfind('/');
    if (slash != std::string::npos)
    {
        if (getenv("HOME")) imlib_add_path_to_font_path(getenv("HOME"));
        pt = atoi(opt.font.c_str() + slash + 1);
        if (pt < 6) pt = 10;
        loadFonts(opt.font.substr(0, slash), pt);
    }
    if (!font.loaded())
    {
        std::cout << "Problem load font file. " << opt.font << std::endl;
        std::string other = fallbackFont();
        if (!other.empty())
        {
            loadFonts(other, pt);
            if (font.loaded())
                std::cout << "Using " << other << ".ttf instead" << std::endl;
        }
    }

    createWindow();
    loadLaunchers();

    if (opt.tray)
    {
        tray = new Tray(display, painter.screen);
        int size = std::min(std::max(opt.iconSize * 2 / 3, 16), height - 8);
        if (!tray->start(window, painter.visual, painter.depth, painter.colormap,
                opt.background & 0xffffff, size, opt.notifier))
        {
            delete tray;
            tray = NULL;
        }
    }

    XSelectInput(display, root, PropertyChangeMask | StructureNotifyMask);
    std::vector<long> a = property(display, root, "_NET_ACTIVE_WINDOW", 1);
    active = a.empty() ? 0 : (Window)a[0];
    if (active) used[active] = ++usedCounter;
    order = property(display, root, "_WBAR_TASK_ORDER", 4096); /* before a reload */
    rebuild();
    updateStrut();
    place();
    XMapRaised(display, window);
    if (tray) announceAt = nowMs() + 700;

    if (opt.autohide)
        hideAt = nowMs() + 2000; /* show where it is before hiding */
}

Panel::~Panel()
{
    delete tray; /* before the windows it lives in are destroyed */
    menu.destroy();
    if (tip) XDestroyWindow(display, tip);
    if (window) XDestroyWindow(display, window);
}

void Panel::createWindow()
{
    window = painter.createWindow(width, height, false);
    tip = painter.createWindow(1, 1, true);
    XSelectInput(display, tip, ExposureMask | PointerMotionMask | ButtonPressMask
            | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask);
    menu.create();

    XClassHint cls = { (char *)PACKAGE_NAME, (char *)PACKAGE_NAME };
    XSetClassHint(display, window, &cls);
    XStoreName(display, window, PACKAGE_NAME);

    /* never take the keyboard focus, so the active window stays known */
    XWMHints wm;
    wm.flags = InputHint;
    wm.input = False;
    XSetWMHints(display, window, &wm);

    XSizeHints size;
    size.flags = PPosition | PSize;
    XSetWMNormalHints(display, window, &size);

    Atom type = atom(display, "_NET_WM_WINDOW_TYPE_DOCK");
    XChangeProperty(display, window, atom(display, "_NET_WM_WINDOW_TYPE"), XA_ATOM, 32,
            PropModeReplace, (unsigned char *)&type, 1);

    Atom state[4] = { atom(display, "_NET_WM_STATE_ABOVE"),
        atom(display, "_NET_WM_STATE_STICKY"), atom(display, "_NET_WM_STATE_SKIP_TASKBAR"),
        atom(display, "_NET_WM_STATE_SKIP_PAGER") };
    XChangeProperty(display, window, atom(display, "_NET_WM_STATE"), XA_ATOM, 32,
            PropModeReplace, (unsigned char *)state, 4);

    long all = 0xFFFFFFFF;
    XChangeProperty(display, window, atom(display, "_NET_WM_DESKTOP"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)&all, 1);

    XSelectInput(display, window, ExposureMask | PointerMotionMask | ButtonPressMask
            | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask);
}

void Panel::setGeometry()
{
    width = screenW * opt.widthPercent / 100;
    panelX = (screenW - width) / 2;
}

/* keep maximized windows off the panel; an autohiding panel reserves nothing */
void Panel::updateStrut()
{
    long strut[12] = { 0 };
    if (!opt.autohide)
    {
        int edge = opt.top ? 2 : 3;
        strut[edge] = height;
        strut[4 + 2 * edge] = panelX;
        strut[5 + 2 * edge] = panelX + width - 1;
    }
    XChangeProperty(display, window, atom(display, "_NET_WM_STRUT_PARTIAL"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)strut, 12);
    XChangeProperty(display, window, atom(display, "_NET_WM_STRUT"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)strut, 4);
}

void Panel::place()
{
    int y = opt.top ? 0 : screenH - visible;
    XMoveResizeWindow(display, window, panelX, y, width, visible);
    placeTray();
}

/* a sliding top panel shows its lower rows, so the tray moves with them */
void Panel::placeTray()
{
    if (tray)
        tray->place(trayX, 4 - (opt.top ? height - visible : 0), height - 8);
}

/* left to right: launchers, tasks ... desktops, tray, clock */
void Panel::layout()
{
    clockW = 0;
    if (opt.clock && font.loaded())
    {
        int tw = 0, th = 0, dw = 0, dh = 0;
        font.size(clockNow(), tw, th);
        char day[64] = "";
        time_t now = time(NULL);
        strftime(day, sizeof(day), "%a %d %b", localtime(&now));
        (smallFont.loaded() ? smallFont : font).size(day, dw, dh);
        clockW = std::max(tw, dw) + 20;
    }
    clockX = width - clockW;

    int trayW = tray ? tray->width() : 0;
    trayX = clockX - trayW - (clockW ? 0 : opt.pad);
    deskW = opt.desktops && desktops > 1
        ? desktops * (DESK_CELL + DESK_GAP) - DESK_GAP + 2 * DESK_MARGIN : 0;
    deskX = (trayW || clockW ? trayX : width - opt.pad) - deskW;
    int right = deskW ? deskX : trayW ? trayX : clockX; /* where tasks have to stop */

    /* the buttons, pinned ones first: in the middle of the panel unless that
     * would run into what is on the right */
    int count = items.size(), slot = opt.iconSize + BUTTON_ROOM;
    int spacing = opt.spacing, w = slot;
    int room = right - 2 * EDGE;
    if (count && count * (slot + spacing) - spacing > room)
    {
        /* too many: narrow them */
        spacing = 0;
        w = std::max(1, std::min(slot, room / count));
    }
    int total = count ? count * (w + spacing) - spacing : 0;
    int x = EDGE;
    if (opt.centered)
        x = std::max(EDGE, std::min((width - total) / 2, right - EDGE - total));
    for (int i = 0; i < count; i++, x += w + spacing)
    {
        items[i].x = x;
        items[i].w = w;
    }

    placeTray();
    dirty = true;
}

int Panel::itemAt(int x) const
{
    for (size_t i = 0; i < items.size(); i++)
        if (x >= items[i].x && x < items[i].x + items[i].w)
            return i;
    return -1;
}

int Panel::deskAt(int x) const
{
    if (!deskW || x < deskX + DESK_MARGIN) return -1;

    int number = (x - deskX - DESK_MARGIN) / (DESK_CELL + DESK_GAP);
    return number < desktops ? number : -1;
}

/* ---- events ---- */

void Panel::propertyChanged(XPropertyEvent &ev)
{
    if (ev.window == root)
    {
        if (ev.atom == atom(display, "_NET_ACTIVE_WINDOW"))
        {
            std::vector<long> a = property(display, root, "_NET_ACTIVE_WINDOW", 1);
            Window now = a.empty() ? 0 : (Window)a[0];
            if (now != active) dirty = true;
            active = now;
            if (now)
            {
                used[now] = ++usedCounter;
                if (clients.count(now) && clients[now].attention())
                {
                    acked.insert(now);
                    stale = true;
                }
            }
        }
        else if (ev.atom == atom(display, "_NET_CLIENT_LIST")
                || ev.atom == atom(display, "_NET_CURRENT_DESKTOP")
                || ev.atom == atom(display, "_NET_NUMBER_OF_DESKTOPS"))
            stale = true;
        else if (ev.atom == atom(display, "_XROOTPMAP_ID"))
        {
            painter.forgetWallpaper();
            dirty = true;
        }
        return;
    }

    std::map<Window, Client>::iterator c = clients.find(ev.window);
    if (c == clients.end()) return;

    switch (updateClient(display, ev.window, ev.atom, c->second))
    {
    case CONTENTS: stale = true; break;
    case TITLE: /* only the tooltip and preview show it */
        if (tipOpen)
            showTip(false);
        break;
    case NOTHING: break;
    }
}

void Panel::motion(XMotionEvent &ev)
{
    if (pressed.valid() && (ev.state & Button1Mask))
    {
        if (!dragging && abs(ev.x - pressX) > 8)
        {
            dragging = true;
            dirty = true;
            hideTip();
        }
        if (dragging)
        {
            dragTo(ev.x);
            return;
        }
    }

    int over = itemAt(ev.x);
    if (over != hover)
    {
        hover = over;
        dirty = true;
        scheduleTip();
    }
}

/* a tooltip comes after a short wait, but at once if one is already showing */
void Panel::scheduleTip()
{
    if (previewOpen)
    {
        /* A preview stays while the pointer wanders over the panel on its way to it,
           which is rarely a straight line. Another button takes it over only after
           the pointer has rested there for a moment. */
        if (hover >= 0 && !items[hover].same(tipItem))
        {
            tipAt = nowMs() + TIP_SWITCH_MS;
            tipHideAt = 0;
        }
        else
        {
            tipAt = 0;
            tipHideAt = hover < 0 ? nowMs() + TIP_GRACE_MS : 0;
        }
        return;
    }
    if (hover < 0)
    {
        hideTip();
        return;
    }
    tipItem = items[hover];
    tipHideAt = 0;
    if (tipOpen)
        showTip(true);
    else
        tipAt = nowMs() + TIP_DELAY_MS;
}

/* the pointer is on the preview: it stays while the pointer is on it */
void Panel::handleTip(XEvent &ev)
{
    if (!previewOpen) return;

    switch (ev.type)
    {
    case Expose:
        drawPreview();
        break;

    case EnterNotify:
        pointerInside = true;
        wantShown = true;
        hideAt = 0;
        tipHideAt = 0;
        break;

    case LeaveNotify:
        if (ev.xcrossing.mode != NotifyNormal) break;
        pointerInside = false;
        tipHideAt = nowMs() + TIP_GRACE_MS; /* time to reach the panel again */
        if (opt.autohide && !menu.isOpen())
            hideAt = nowMs() + HIDE_DELAY_MS;
        cardHover = -1;
        closeHover = false;
        drawPreview();
        break;

    case MotionNotify:
    {
        int c = cardAt(ev.xmotion.x, ev.xmotion.y);
        bool x = onClose(c, ev.xmotion.x, ev.xmotion.y);
        if (c != cardHover || x != closeHover)
        {
            /* pointing at a window brings it forward */
            if (c >= 0 && c != cardHover && cards[c].win != active)
                activate(cards[c].win);
            cardHover = c;
            closeHover = x;
            drawPreview();
        }
        break;
    }

    case ButtonRelease:
    {
        int c = cardAt(ev.xbutton.x, ev.xbutton.y);
        if (c < 0) break;

        Window w = cards[c].win;
        if (ev.xbutton.button == 3)
        {
            openWindowMenu(w, ev.xbutton.x_root);
            break;
        }
        if (ev.xbutton.button == 1 && onClose(c, ev.xbutton.x, ev.xbutton.y))
            request(w, "_NET_CLOSE_WINDOW", CurrentTime, 2);
        else if (ev.xbutton.button == 1)
        {
            hideTip();
            pointerInside = false;
            if (opt.autohide) hideAt = nowMs() + HIDE_DELAY_MS;
            activate(w);
        }
        else if (ev.xbutton.button == 2)
            request(w, "_NET_CLOSE_WINDOW", CurrentTime, 2);
        break;
    }
    }
}

void Panel::leave()
{
    pointerInside = false;
    hover = -1;
    dirty = true;
    if (previewOpen)
        tipHideAt = nowMs() + TIP_GRACE_MS; /* the pointer may be on its way to the preview */
    else
        hideTip();
    if (opt.autohide && !menu.isOpen())
        hideAt = nowMs() + HIDE_DELAY_MS;
}

void Panel::notifierClick(XButtonEvent &ev, int icon)
{
    Sni *sni = tray->notifier();
    notifierX = ev.x;
    hideTip();
    if (ev.button == 1) sni->primary(icon, ev.x_root, ev.y_root);
    else if (ev.button == 2) sni->secondary(icon, ev.x_root, ev.y_root);
    else if (ev.button == 3) sni->context(icon, ev.x_root, ev.y_root);
}

/* what programs sent over D-Bus: icons coming and going, a menu to show */
void Panel::pollNotifier()
{
    if (!tray || !tray->notifier()) return;
    if (tray->notifierHandle())
    {
        layout();
        dirty = true;
    }
    std::string key;
    MenuNode root;
    if (tray->notifier()->takeMenu(key, root))
    {
        notifierKey = key;
        notifierTree = root;
        notifierPath.clear();
        showNotifierMenu();
    }
}

void Panel::showNotifierMenu()
{
    menu.close();
    hideTip();
    if (!font.loaded()) return;

    const MenuNode *node = &notifierTree;
    for (size_t i = 0; i < notifierPath.size(); i++)
        node = &node->children[notifierPath[i]];
    if (!notifierPath.empty())
    {
        menu.add("<  Back", SNI_MENU + 999);
        menu.separator();
    }
    for (size_t i = 0; i < node->children.size(); i++)
    {
        const MenuNode &c = node->children[i];
        if (c.separator)
        {
            menu.separator();
            continue;
        }
        std::string text = c.checkable ? (c.radio ? (c.checked ? "(o)  " : "( )  ")
                                                  : (c.checked ? "[x]  " : "[  ]  ")) : "";
        text += c.label;
        if (c.submenu) text += "   >";
        menu.add(text.c_str(), SNI_MENU + (c.enabled ? (int)i : 2000));
    }
    menu.show(panelX + notifierX, opt.top ? height + 6 : screenH - height - 6, opt.top, screenW);
}

void Panel::notifierChoose(int n)
{
    if (n == 999 && !notifierPath.empty())
    {
        notifierPath.pop_back();
        showNotifierMenu();
        return;
    }
    const MenuNode *node = &notifierTree;
    for (size_t i = 0; i < notifierPath.size(); i++)
        node = &node->children[notifierPath[i]];
    if (n < 0 || n >= (int)node->children.size()) return;

    const MenuNode &c = node->children[n];
    if (c.submenu && !c.children.empty())
    {
        notifierPath.push_back(n);
        showNotifierMenu();
    }
    else if (tray && tray->notifier())
        tray->notifier()->chooseMenu(notifierKey, c.id);
}

void Panel::release(XButtonEvent &ev)
{
    int icon = tray && ev.y >= 0 && ev.y < height ? tray->notifierAt(ev.x) : -1;
    if (icon >= 0 && ev.button <= 3)
    {
        notifierClick(ev, icon);
        return;
    }

    if (ev.button == 3)
    {
        if (!dragging)
            openMenu(itemAt(ev.x), ev.x);
        return;
    }
    if (ev.button != 1) return; /* the middle button does nothing */

    bool inside = ev.y >= 0 && ev.y < height;
    if (dragging)
    {
        if (pressed.launcher >= 0)
            saveLaunchers();
        else
            saveOrder();
        if (!inside) leave(); /* dropped away from the panel */
    }
    else if (pressedDesk >= 0)
    {
        if (inside && deskAt(ev.x) == pressedDesk)
            switchDesktop(pressedDesk);
    }
    else
    {
        /* releasing elsewhere cancels the click */
        int at = itemAt(ev.x);
        if (inside && at >= 0 && pressed.same(items[at]))
            click(items[at]);
    }

    pressed = Item();
    pressedDesk = -1;
    dragging = false;
    dirty = true;
}

void Panel::handle(XEvent &ev)
{
    if (ev.xany.window == menu.window())
    {
        int action = menu.handle(ev);
        if (action == Menu::NOTHING) return;

        /* the pointer may have left the panel while the menu had it */
        Window r, child;
        int rx, ry, wx, wy;
        unsigned int mask;
        if (!XQueryPointer(display, window, &r, &child, &rx, &ry, &wx, &wy, &mask)
                || wx < 0 || wy < 0 || wx >= width || wy >= visible)
            leave();
        else
            pointerInside = true;

        if (action != Menu::CLOSED)
            choose(action);
        return;
    }

    if (ev.xany.window == tip)
    {
        handleTip(ev);
        return;
    }

    bool changed = false, redraw = false;
    if (tray && tray->handle(ev, changed, redraw))
    {
        if (changed) layout();
        if (redraw) dirty = true;
        return;
    }

    /* input refers to the buttons as they are now */
    if (stale && (ev.type == ButtonPress || ev.type == ButtonRelease || ev.type == MotionNotify))
        rebuild();

    switch (ev.type)
    {
    case Expose:
        if (ev.xexpose.window == window)
        {
            painter.invalidate(); /* what was there is gone */
            dirty = true;
        }
        break;

    case EnterNotify:
        pointerInside = true;
        wantShown = true;
        hideAt = 0;
        tipHideAt = 0;
        break;

    case LeaveNotify:
        /* NotifyInferior: only moved onto a tray icon */
        if (ev.xcrossing.mode == NotifyNormal && ev.xcrossing.detail != NotifyInferior
                && !dragging)
            leave();
        break;

    case MotionNotify:
        motion(ev.xmotion);
        break;

    case ButtonPress:
        if ((ev.xbutton.button == 4 || ev.xbutton.button == 5) && tray && ev.xbutton.y >= 0
                && ev.xbutton.y < height && tray->notifierAt(ev.xbutton.x) >= 0)
        {
            tray->notifier()->scroll(tray->notifierAt(ev.xbutton.x), ev.xbutton.button == 4 ? 120 : -120);
            break;
        }

        /* the wheel over the switcher steps through the desktops */
        if ((ev.xbutton.button == 4 || ev.xbutton.button == 5) && deskAt(ev.xbutton.x) >= 0)
            switchDesktop(desktop + (ev.xbutton.button == 4 ? -1 : 1));

        if (ev.xbutton.button == 1)
        {
            int at = itemAt(ev.xbutton.x);
            pressed = at >= 0 ? items[at] : Item();
            pressedDesk = deskAt(ev.xbutton.x);
            pressX = ev.xbutton.x;
            pressedLauncher = pressed.launcher;
            dragging = false;
            dirty = true;
            hideTip();
        }
        break;

    case ButtonRelease:
        release(ev.xbutton);
        break;

    case ConfigureNotify: /* screen resolution changed */
        if (ev.xconfigure.window == root
                && (ev.xconfigure.width != screenW || ev.xconfigure.height != screenH))
        {
            screenW = ev.xconfigure.width;
            screenH = ev.xconfigure.height;
            menu.close();
            painter.forgetWallpaper();
            setGeometry();
            layout();
            updateStrut();
            place();
        }
        break;

    case PropertyNotify:
        propertyChanged(ev.xproperty);
        break;
    }
}

void Panel::run()
{
    while (!quit)
    {
        /* take every waiting event, then rebuild and draw once */
        while (!quit && XPending(display))
        {
            XEvent ev;
            XNextEvent(display, &ev);
            handle(ev);
        }

        pollNotifier();

        long long now = nowMs();
        if (hideAt && now >= hideAt)
        {
            hideAt = 0;
            if (!pointerInside) wantShown = false;
        }

        if (announceAt && now >= announceAt)
        {
            /* a program started just before the panel may have missed the first one */
            if (tray) tray->announce();
            static const int later[] = { 2000, 5000, 0 };
            announceAt = later[announced] ? now + later[announced] : 0;
            announced++;
        }

        if (tray && tray->wake() && now >= tray->wake() && tray->tick(now))
            dirty = true;

        /* autohide animation */
        int target = wantShown ? height : HIDDEN_ROWS;
        if (visible != target)
        {
            int step = std::max(height / 8, 1);
            visible = visible < target ? std::min(visible + step, target)
                                       : std::max(visible - step, target);
            if (!wantShown) hideTip();
            place();
            dirty = true;
        }

        if (stale)
            rebuild();

        if (tipAt && now >= tipAt)
        {
            tipAt = 0;
            if (hover >= 0)
            {
                tipItem = items[hover];
                showTip(true);
            }
        }
        if (tipHideAt && now >= tipHideAt)
        {
            tipHideAt = 0;
            if (!pointerInside || hover < 0) hideTip();
        }

        /* a window asking for attention flashes its button for a few seconds */
        int phase = (int)((now / 400) & 1);
        wasFlashing = flashing;
        flashing = flashEnd > now;
        if ((flashing && phase != flashPhase) || (wasFlashing && !flashing))
            dirty = true;
        flashPhase = phase;

        if (opt.clock && wantShown && clockText != clockNow())
            layout();
        if (dirty)
            draw();
        XFlush(display);

        if (XPending(display)) continue;

        long wait = visible != target ? 15 : 1000;
        if (hideAt)
            wait = std::min(wait, std::max(1L, (long)(hideAt - now)));
        if (announceAt)
            wait = std::min(wait, std::max(1L, (long)(announceAt - now)));
        if (tray && tray->wake())
            wait = std::min(wait, std::max(1L, (long)(tray->wake() - now)));
        if (tipAt)
            wait = std::min(wait, std::max(1L, (long)(tipAt - now)));
        if (tipHideAt)
            wait = std::min(wait, std::max(1L, (long)(tipHideAt - now)));
        if (flashing)
            wait = std::min(wait, 400L - (long)(now % 400) + 5);

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(ConnectionNumber(display), &fds);
        int highest = ConnectionNumber(display), bus = tray ? tray->notifierSocket() : -1;
        if (bus >= 0)
        {
            FD_SET(bus, &fds);
            highest = std::max(highest, bus);
        }
        struct timeval tv = { wait / 1000, (wait % 1000) * 1000 };
        /* with nothing to wake up for, sleep until something happens */
        bool idle = visible == target && !hideAt && !(opt.clock && wantShown) && !tipAt
                && !tipHideAt && !flashing && !announceAt && !(tray && tray->wake());
        select(highest + 1, &fds, NULL, NULL, idle ? NULL : &tv);
    }
}
