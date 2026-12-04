#include <sys/time.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include "XUtil.h"

Atom atom(Display *dpy, const char *name)
{
    return XInternAtom(dpy, name, False);
}

std::vector<long> property(Display *dpy, Window w, const char *name, long max)
{
    Atom type;
    int format = 0;
    unsigned long n = 0, rest;
    unsigned char *data = NULL;
    std::vector<long> values;

    if (XGetWindowProperty(dpy, w, atom(dpy, name), 0, max, False, AnyPropertyType,
            &type, &format, &n, &rest, &data) == Success && data)
    {
        if (format == 32)
            values.assign((long *)data, (long *)data + n);
        XFree(data);
    }
    return values;
}

std::string windowTitle(Display *dpy, Window w)
{
    Atom type;
    int format;
    unsigned long n = 0, rest;
    unsigned char *data = NULL;
    std::string text;

    if (XGetWindowProperty(dpy, w, atom(dpy, "_NET_WM_NAME"), 0, 256, False,
            atom(dpy, "UTF8_STRING"), &type, &format, &n, &rest, &data) == Success && data)
    {
        text.assign((char *)data, n);
        XFree(data);
    }

    char *plain = NULL;
    if (text.empty() && XFetchName(dpy, w, &plain) && plain)
    {
        text = plain;
        XFree(plain);
    }
    return text;
}

void sendMessage(Display *dpy, Window target, long mask, Window w, Atom type,
        long a, long b, long c, long d)
{
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = type;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = a;
    ev.xclient.data.l[1] = b;
    ev.xclient.data.l[2] = c;
    ev.xclient.data.l[3] = d;
    XSendEvent(dpy, target, False, mask, &ev);
}

long long nowMs()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
