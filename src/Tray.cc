#include <algorithm>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include "Tray.h"
#include "Sni.h"
#include "XUtil.h"

#define GAP 4
#define MARGIN 4
#define REQUEST_DOCK 0
#define XEMBED_EMBEDDED_NOTIFY 0
#define XEMBED_MAPPED 1

Tray::Tray(Display *d, int s)
    : display(d), screen(s), size(0), panel(None), visual(NULL), colormap(None), depth(0),
      damageEvent(0), color(0), x(0), y(0), height(0), sni(NULL)
{
}

Tray::~Tray()
{
    delete sni;
    release();
}

bool Tray::start(Window owner, Visual *panelVisual, int panelDepth,
        Colormap panelColormap, unsigned long panelColor, int iconSize, bool notifier)
{
    char name[32];
    snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", screen);
    Atom selection = atom(display, name);

    if (XGetSelectionOwner(display, selection) != None)
    {
        std::cout << "Another system tray is already running." << std::endl;
        return false;
    }

    int event, error, major = 0, minor = 2;
    if (!XCompositeQueryExtension(display, &event, &error)
            || !XCompositeQueryVersion(display, &major, &minor)
            || (major == 0 && minor < 2)
            || !XDamageQueryExtension(display, &damageEvent, &error)
            || !XDamageQueryVersion(display, &major, &minor))
    {
        std::cout << "No system tray: the X server lacks Composite or Damage." << std::endl;
        return false;
    }

    panel = owner;
    visual = panelVisual;
    depth = panelDepth;
    colormap = panelColormap;
    color = panelColor;
    size = iconSize;

    long horizontal = 0;
    XChangeProperty(display, panel, atom(display, "_NET_SYSTEM_TRAY_ORIENTATION"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)&horizontal, 1);
    long id = XVisualIDFromVisual(visual);
    XChangeProperty(display, panel, atom(display, "_NET_SYSTEM_TRAY_VISUAL"), XA_VISUALID, 32,
            PropModeReplace, (unsigned char *)&id, 1);

    XSetSelectionOwner(display, selection, panel, CurrentTime);
    if (XGetSelectionOwner(display, selection) != panel)
        return false;

    announce();

    if (!notifier) return true;
    sni = new Sni;
    if (sni->start())
        sni->setSize(size);
    else
    {
        delete sni;
        sni = NULL;
    }
    return true;
}

int Tray::embedded() const
{
    int shown = 0;
    for (size_t i = 0; i < icons.size(); i++)
        shown += icons[i].mapped;
    return shown;
}

int Tray::notifierSocket() const
{
    return sni && sni->active() ? sni->socket() : -1;
}

bool Tray::notifierHandle()
{
    if (!sni) return false;
    return sni->handle();
}

int Tray::notifierAt(int px) const
{
    if (!sni) return -1;
    int first = x + MARGIN + embedded() * (size + GAP);
    if (px < first) return -1;
    int k = (px - first) / (size + GAP);
    return k < sni->count() && (px - first) % (size + GAP) < size ? k : -1;
}

/* programs waiting for a tray listen for this */
void Tray::announce()
{
    if (!panel) return;
    char name[32];
    snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", screen);
    sendMessage(display, RootWindow(display, screen), StructureNotifyMask,
            RootWindow(display, screen), atom(display, "MANAGER"), CurrentTime,
            atom(display, name), panel);
}

int Tray::find(Window w) const
{
    for (size_t i = 0; i < icons.size(); i++)
        if (icons[i].win == w)
            return i;
    return -1;
}

/* clients can ask to stay hidden through _XEMBED_INFO */
bool Tray::wantsMap(Window w)
{
    Atom info = atom(display, "_XEMBED_INFO"), type;
    int format;
    unsigned long n = 0, rest;
    unsigned char *data = NULL;
    bool mapped = true;

    if (XGetWindowProperty(display, w, info, 0, 2, False, info, &type, &format,
            &n, &rest, &data) == Success && data)
    {
        if (format == 32 && n == 2)
            mapped = ((long *)data)[1] & XEMBED_MAPPED;
        XFree(data);
    }
    return mapped;
}

void Tray::dock(Window w)
{
    XWindowAttributes client;
    if (!w || find(w) >= 0 || !XGetWindowAttributes(display, w, &client)) return;

    Icon icon;
    icon.win = w;
    icon.argb = client.depth == 32;
    icon.colormap = None;

    /* the socket matches the icon's visual, so ParentRelative icons work too */
    XSetWindowAttributes attr;
    if (client.visual == visual)
        attr.colormap = colormap;
    else if (client.visual == DefaultVisual(display, screen))
        attr.colormap = DefaultColormap(display, screen);
    else
        attr.colormap = icon.colormap = XCreateColormap(display,
                RootWindow(display, screen), client.visual, AllocNone);
    attr.background_pixel = icon.argb ? 0 : color;
    attr.border_pixel = 0;
    icon.socket = XCreateWindow(display, panel, 0, 0, size, size, 0, client.depth,
            InputOutput, client.visual,
            CWColormap | CWBackPixel | CWBorderPixel, &attr);
    XSelectInput(display, icon.socket, SubstructureNotifyMask | SubstructureRedirectMask);
    XCompositeRedirectWindow(display, icon.socket, CompositeRedirectManual);
    icon.damage = XDamageCreate(display, icon.socket, XDamageReportNonEmpty);

    XSelectInput(display, w, StructureNotifyMask | PropertyChangeMask);
    XAddToSaveSet(display, w); /* the icon survives if the panel dies */
    XReparentWindow(display, w, icon.socket, 0, 0);
    XResizeWindow(display, w, size, size);

    icon.mapped = wantsMap(w);
    if (getenv("WBAR_TRAY_DEBUG"))
    {
        XClassHint hint = { NULL, NULL };
        XGetClassHint(display, w, &hint);
        std::cout << "tray: docked " << (hint.res_class ? hint.res_class : "?") << " window "
                << w << " depth " << client.depth << " own visual " << (client.visual == visual)
                << " size " << client.width << "x" << client.height << " mapped " << icon.mapped
                << std::endl;
        if (hint.res_name) XFree(hint.res_name);
        if (hint.res_class) XFree(hint.res_class);
    }
    icon.stale = true;
    icon.refreshes = 0;
    icon.bumped = false;
    icon.refreshAt = nowMs() + 300;
    icons.push_back(icon);

    sendMessage(display, w, NoEventMask, w, atom(display, "_XEMBED"),
            CurrentTime, XEMBED_EMBEDDED_NOTIFY, 0, icon.socket);

    if (icon.mapped)
        XMapRaised(display, w);
}

/* the icon window must already be gone from its socket */
void Tray::remove(int i)
{
    XDamageDestroy(display, icons[i].damage);
    XDestroyWindow(display, icons[i].socket);
    if (icons[i].colormap) XFreeColormap(display, icons[i].colormap);
    icons.erase(icons.begin() + i);
}

bool Tray::handle(XEvent &ev, bool &changed, bool &redraw)
{
    changed = redraw = false;
    if (!panel) return false;

    if (ev.type == damageEvent + XDamageNotify)
    {
        XDamageNotifyEvent *damaged = (XDamageNotifyEvent *)&ev;
        XDamageSubtract(display, damaged->damage, None, None);
        for (size_t i = 0; i < icons.size(); i++)
            if (icons[i].damage == damaged->damage)
                icons[i].stale = true;
        redraw = true;
        return true;
    }

    switch (ev.type)
    {
    case ClientMessage:
        if (ev.xclient.message_type != atom(display, "_NET_SYSTEM_TRAY_OPCODE")) return false;
        if (ev.xclient.data.l[1] == REQUEST_DOCK)
        {
            dock(ev.xclient.data.l[2]);
            changed = true;
        }
        return true;

    case DestroyNotify:
    case ReparentNotify:
    {
        Window w = ev.type == DestroyNotify ? ev.xdestroywindow.window : ev.xreparent.window;
        int i = find(w);
        if (i >= 0 && (ev.type == DestroyNotify || ev.xreparent.parent != icons[i].socket))
        {
            remove(i);
            changed = true;
        }
        return i >= 0;
    }

    case PropertyNotify:
    {
        int i = find(ev.xproperty.window);
        if (i < 0) return false;
        bool mapped = wantsMap(icons[i].win);
        if (mapped != icons[i].mapped)
        {
            icons[i].mapped = mapped;
            if (mapped) XMapRaised(display, icons[i].win);
            else XUnmapWindow(display, icons[i].win);
            changed = true;
        }
        return true;
    }

    case MapRequest:
        if (find(ev.xmaprequest.window) < 0) return false;
        XMapRaised(display, ev.xmaprequest.window);
        return true;

    case ConfigureRequest: /* icons get the size we give them */
        if (find(ev.xconfigurerequest.window) < 0) return false;
        XResizeWindow(display, ev.xconfigurerequest.window, size, size);
        return true;
    }
    return false;
}

void Tray::paint(Canvas &canvas)
{
    int at = x + MARGIN, top = y + (height - size) / 2;
    for (size_t i = 0; i < icons.size(); i++)
    {
        Icon &icon = icons[i];
        if (!icon.mapped) continue;

        /* reading from the server is slow, so only after the icon painted */
        XImage *img = !icon.stale && !icon.pixels.empty() ? NULL
                : XGetImage(display, icon.socket, 0, 0, size, size, AllPlanes, ZPixmap);
        if (img)
        {
            icon.pixels.resize((size_t)size * size);
            for (int j = 0; j < size; j++)
                for (int k = 0; k < size; k++)
                {
                    unsigned int p = XGetPixel(img, k, j);
                    if (!icon.argb) /* the socket's own color means "see through" */
                        p = (p & 0xffffff) == color ? 0 : p | 0xff000000U;
                    /* a client may not premultiply: keep colors within alpha */
                    unsigned int alpha = p >> 24, fixed = alpha << 24;
                    for (int sh = 0; sh < 24; sh += 8)
                        fixed |= std::min((p >> sh) & 0xff, alpha) << sh;
                    icon.pixels[(size_t)j * size + k] = fixed;
                }
            if (getenv("WBAR_TRAY_DEBUG"))
            {
                int seen = 0;
                for (size_t k = 0; k < icon.pixels.size(); k++)
                    seen += (icon.pixels[k] >> 24) != 0;
                std::cout << "tray: read window " << icon.win << ": " << seen << " of "
                        << icon.pixels.size() << " pixels visible" << std::endl;
            }
            XDestroyImage(img);
            icon.stale = false;
        }

        for (int j = 0; j < size && !icon.pixels.empty(); j++)
            for (int k = 0; k < size; k++)
            {
                int px = at + k, py = top + j;
                if (px < 0 || py < 0 || px >= canvas.w || py >= canvas.h) continue;

                over(canvas.px[(size_t)py * canvas.w + px], icon.pixels[(size_t)j * size + k]);
            }
        at += size + GAP;
    }

    for (int k = 0; sni && k < sni->count(); k++, at += size + GAP)
    {
        const Bitmap &b = sni->icon(k);
        canvas.image(b, at + (size - b.w) / 2, top + (size - b.h) / 2, b.w, b.h, 255);
    }
}

long long Tray::wake() const
{
    long long first = 0;
    for (size_t i = 0; i < icons.size(); i++)
        if (icons[i].refreshAt && (!first || icons[i].refreshAt < first))
            first = icons[i].refreshAt;
    return first;
}

/* true if the panel should be painted again */
bool Tray::tick(long long now)
{
    static const int after[] = { 700, 1500, 3000, 0 };
    bool redraw = false;
    for (size_t i = 0; i < icons.size(); i++)
    {
        Icon &icon = icons[i];
        if (!icon.refreshAt || now < icon.refreshAt) continue;

        /* one that shows something is left alone */
        bool shows = false;
        for (size_t k = 0; k < icon.pixels.size() && !shows; k++)
            shows = (icon.pixels[k] >> 24) != 0;
        int next = after[icon.refreshes++];
        if (shows || !icon.mapped || !next)
        {
            if (icon.bumped) XResizeWindow(display, icon.win, size, size);
            icon.bumped = false;
            icon.refreshAt = shows || !next ? 0 : now + next;
            icon.stale = redraw = true;
            continue;
        }

        /* a blank one: a different size makes a program lay itself out and draw again,
         * and an Expose makes it paint */
        icon.bumped = !icon.bumped;
        int bump = icon.bumped ? 2 : 0;
        XResizeWindow(display, icon.win, size + bump, size + bump);
        XClearArea(display, icon.win, 0, 0, 0, 0, True);
        icon.stale = true;
        redraw = true;
        icon.refreshAt = now + next;
    }
    return redraw;
}

int Tray::width() const
{
    int shown = embedded() + (sni ? sni->count() : 0);
    return shown ? shown * (size + GAP) - GAP + 2 * MARGIN : 0;
}

void Tray::place(int px, int py, int h)
{
    x = px;
    y = py;
    height = h;
    arrange();
}

void Tray::arrange()
{
    int at = x + MARGIN;
    for (size_t i = 0; i < icons.size(); i++)
    {
        if (!icons[i].mapped)
        {
            XUnmapWindow(display, icons[i].socket);
            continue;
        }
        XMoveResizeWindow(display, icons[i].socket, at, y + (height - size) / 2, size, size);
        XMapWindow(display, icons[i].socket);
        at += size + GAP;
    }
}

void Tray::release()
{
    if (!panel) return;

    while (!icons.empty())
    {
        Window w = icons.back().win;
        XSelectInput(display, w, NoEventMask);
        XUnmapWindow(display, w);
        XReparentWindow(display, w, RootWindow(display, screen), 0, 0);
        XRemoveFromSaveSet(display, w);
        remove(icons.size() - 1);
    }

    char name[32];
    snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", screen);
    XSetSelectionOwner(display, atom(display, name), None, CurrentTime);
    panel = None;
    XSync(display, False);
}
