#include <iostream>
#include <stdio.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include "Tray.h"
#include "i18n.h"

#define GAP 4
#define MARGIN 4
#define REQUEST_DOCK 0
#define XEMBED_EMBEDDED_NOTIFY 0
#define XEMBED_MAPPED 1

Tray::Tray(Display *d, int s)
    : display(d), screen(s), size(0), panel(None), visual(NULL), colormap(None), depth(0),
      damageEvent(0), color(0), x(0), y(0), height(0)
{
}

Tray::~Tray()
{
    release();
}

Atom Tray::atom(const char *name)
{
    return XInternAtom(display, name, False);
}

bool Tray::start(Window owner, Visual *panelVisual, int panelDepth,
        Colormap panelColormap, unsigned long panelColor, int iconSize)
{
    Window root = RootWindow(display, screen);
    char name[32];
    snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", screen);
    Atom selection = atom(name);

    if (XGetSelectionOwner(display, selection) != None)
    {
        std::cout << _("Another system tray is already running.") << std::endl;
        return false;
    }

    int event, error, major = 0, minor = 2;
    if (!XCompositeQueryExtension(display, &event, &error)
            || !XCompositeQueryVersion(display, &major, &minor)
            || (major == 0 && minor < 2)
            || !XDamageQueryExtension(display, &damageEvent, &error)
            || !XDamageQueryVersion(display, &major, &minor))
    {
        std::cout << _("No system tray: the X server lacks Composite or Damage.") << std::endl;
        return false;
    }

    panel = owner;
    visual = panelVisual;
    depth = panelDepth;
    colormap = panelColormap;
    color = panelColor;
    size = iconSize;

    long horizontal = 0;
    XChangeProperty(display, panel, atom("_NET_SYSTEM_TRAY_ORIENTATION"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)&horizontal, 1);
    long id = XVisualIDFromVisual(visual);
    XChangeProperty(display, panel, atom("_NET_SYSTEM_TRAY_VISUAL"), XA_VISUALID, 32,
            PropModeReplace, (unsigned char *)&id, 1);

    XSetSelectionOwner(display, selection, panel, CurrentTime);
    if (XGetSelectionOwner(display, selection) != panel)
        return false;

    /* programs waiting for a tray listen for this */
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = root;
    ev.xclient.message_type = atom("MANAGER");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = CurrentTime;
    ev.xclient.data.l[1] = selection;
    ev.xclient.data.l[2] = panel;
    XSendEvent(display, root, False, StructureNotifyMask, &ev);
    return true;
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
    Atom info = atom("_XEMBED_INFO"), type;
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
    icons.push_back(icon);

    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atom("_XEMBED");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = CurrentTime;
    ev.xclient.data.l[1] = XEMBED_EMBEDDED_NOTIFY;
    ev.xclient.data.l[3] = icon.socket;
    XSendEvent(display, w, False, NoEventMask, &ev);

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
        redraw = true;
        return true;
    }

    switch (ev.type)
    {
    case ClientMessage:
        if (ev.xclient.message_type != atom("_NET_SYSTEM_TRAY_OPCODE")) return false;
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

void Tray::paint(unsigned int *pixels, int w, int h, int dy)
{
    int at = x + MARGIN, top = y + (height - size) / 2;
    for (size_t i = 0; i < icons.size(); i++)
    {
        Icon &icon = icons[i];
        if (!icon.mapped) continue;

        XImage *img = XGetImage(display, icon.socket, 0, 0, size, size, AllPlanes, ZPixmap);
        if (img)
        {
            icon.pixels.resize((size_t)size * size);
            for (int j = 0; j < size; j++)
                for (int k = 0; k < size; k++)
                {
                    unsigned int p = XGetPixel(img, k, j);
                    if (!icon.argb) /* the socket's own color means "see through" */
                        p = (p & 0xffffff) == color ? 0 : p | 0xff000000U;
                    icon.pixels[(size_t)j * size + k] = p;
                }
            XDestroyImage(img);
        }

        for (int j = 0; j < size && !icon.pixels.empty(); j++)
            for (int k = 0; k < size; k++)
            {
                int px = at + k, py = top + j + dy;
                if (px < 0 || py < 0 || px >= w || py >= h) continue;

                /* both sides have premultiplied alpha */
                unsigned int s = icon.pixels[(size_t)j * size + k];
                unsigned int &d = pixels[(size_t)py * w + px];
                unsigned int keep = 255 - (s >> 24), res = 0;
                for (int sh = 0; sh < 32; sh += 8)
                {
                    unsigned int c = ((s >> sh) & 0xff) + ((d >> sh) & 0xff) * keep / 255;
                    res |= (c > 255 ? 255 : c) << sh;
                }
                d = res;
            }
        at += size + GAP;
    }
}

int Tray::width() const
{
    int shown = 0;
    for (size_t i = 0; i < icons.size(); i++)
        shown += icons[i].mapped;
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
    XSetSelectionOwner(display, atom(name), None, CurrentTime);
    panel = None;
    XSync(display, False);
}
