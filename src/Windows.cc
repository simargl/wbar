#include <algorithm>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include "Windows.h"
#include "Apps.h"
#include "ClientPid.h"
#include "XUtil.h"

long windowPid(Display *dpy, Window w)
{
    std::vector<long> pid = property(dpy, w, "_NET_WM_PID", 1);
    return pid.empty() ? clientPid(dpy, w) : pid[0];
}

/* Class and instance names. FLTK programs that set none are all called
 * "fltk", so those are named after their program. */
static std::vector<std::string> appNames(Display *dpy, Window w)
{
    std::vector<std::string> names;
    XClassHint hint = { NULL, NULL };
    if (XGetClassHint(dpy, w, &hint))
    {
        if (hint.res_class) names.push_back(lower(hint.res_class));
        if (hint.res_name) names.push_back(lower(hint.res_name));
        if (hint.res_name) XFree(hint.res_name);
        if (hint.res_class) XFree(hint.res_class);
    }

    if (!names.empty() && std::count(names.begin(), names.end(), "fltk") == (long)names.size())
    {
        names.clear();
        long pid = windowPid(dpy, w);
        std::string program = pid ? processName(pid) : "";
        if (!program.empty())
            names.push_back(program);
    }
    return names;
}

static void readState(Display *dpy, Window w, Client &c)
{
    std::vector<long> state = property(dpy, w, "_NET_WM_STATE");
    bool skip = false;
    c.minimized = c.maximized = c.demands = false;
    for (size_t i = 0; i < state.size(); i++)
    {
        Atom a = state[i];
        skip = skip || a == atom(dpy, "_NET_WM_STATE_SKIP_TASKBAR");
        c.minimized = c.minimized || a == atom(dpy, "_NET_WM_STATE_HIDDEN");
        c.maximized = c.maximized || a == atom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT");
        c.demands = c.demands || a == atom(dpy, "_NET_WM_STATE_DEMANDS_ATTENTION");
    }

    std::vector<long> type = property(dpy, w, "_NET_WM_WINDOW_TYPE");
    c.listed = !skip && (type.empty()
            || type[0] == (long)atom(dpy, "_NET_WM_WINDOW_TYPE_NORMAL")
            || type[0] == (long)atom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG"));
}

static void readUrgent(Display *dpy, Window w, Client &c)
{
    XWMHints *hints = XGetWMHints(dpy, w);
    c.urgent = hints && (hints->flags & XUrgencyHint);
    if (hints) XFree(hints);
}

static void readDesktop(Display *dpy, Window w, Client &c)
{
    std::vector<long> v = property(dpy, w, "_NET_WM_DESKTOP", 1);
    c.desktop = v.empty() || (v[0] & 0xFFFFFFFFUL) == 0xFFFFFFFFUL ? -1 : v[0];
}

Client watchClient(Display *dpy, Window w)
{
    XSelectInput(dpy, w, PropertyChangeMask);

    Client c;
    c.title = windowTitle(dpy, w);
    c.apps = appNames(dpy, w);
    readState(dpy, w, c);
    readDesktop(dpy, w, c);
    readUrgent(dpy, w, c);
    return c;
}

Change updateClient(Display *dpy, Window w, Atom what, Client &c)
{
    if (what == XA_WM_NAME || what == atom(dpy, "_NET_WM_NAME"))
    {
        c.title = windowTitle(dpy, w);
        return TITLE;
    }

    if (what == atom(dpy, "_NET_WM_STATE") || what == atom(dpy, "_NET_WM_WINDOW_TYPE")
            || what == atom(dpy, "_NET_WM_DESKTOP"))
    {
        /* window managers set many states which the panel doesn't show */
        bool listed = c.listed, minimized = c.minimized, maximized = c.maximized;
        long desktop = c.desktop;
        bool attention = c.attention();
        readState(dpy, w, c);
        readDesktop(dpy, w, c);
        if (listed == c.listed && minimized == c.minimized && maximized == c.maximized
                && desktop == c.desktop && attention == c.attention())
            return NOTHING;
    }
    else if (what == XA_WM_HINTS)
    {
        bool attention = c.attention();
        readUrgent(dpy, w, c);
        if (attention == c.attention()) return NOTHING;
    }
    else if (what == XA_WM_CLASS || what == atom(dpy, "_NET_WM_PID"))
    {
        c.apps = appNames(dpy, w);
        c.icon = Bitmap();
    }
    else if (what == atom(dpy, "_NET_WM_ICON"))
        c.icon = Bitmap();
    else
        return NOTHING;
    return CONTENTS;
}
