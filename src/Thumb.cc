/* pictures of windows, for the previews */
#include <algorithm>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include "Thumb.h"

static bool failed;

static int catchError(Display *, XErrorEvent *)
{
    failed = true;
    return 0;
}

/* the window below the root that holds w: the window manager's frame */
static Window topLevel(Display *dpy, Window w, Window root)
{
    for (int i = 0; i < 16; i++)
    {
        Window r, parent, *kids = NULL;
        unsigned int n;
        if (!XQueryTree(dpy, w, &r, &parent, &kids, &n)) return w;
        if (kids) XFree(kids);
        if (!parent || parent == root) return w;
        w = parent;
    }
    return w;
}

/* the contents as the compositor has them, or NULL */
static XImage *fromCompositor(Display *dpy, Window w, Window root, const XWindowAttributes &a)
{
    static int available = -1;
    if (available < 0)
    {
        int event, error;
        available = XCompositeQueryExtension(dpy, &event, &error) ? 1 : 0;
    }
    if (!available) return NULL;

    Window top = topLevel(dpy, w, root), child;
    XWindowAttributes ta;
    int x = 0, y = 0;
    if (!XGetWindowAttributes(dpy, top, &ta)) return NULL;
    if (top != w && !XTranslateCoordinates(dpy, w, top, 0, 0, &x, &y, &child)) return NULL;
    x += ta.border_width; /* the pixmap includes the border */
    y += ta.border_width;

    failed = false;
    Pixmap pixmap = XCompositeNameWindowPixmap(dpy, top);
    XSync(dpy, False);
    if (failed || !pixmap) return NULL;

    XImage *img = NULL;
    int pw = ta.width + 2 * ta.border_width, ph = ta.height + 2 * ta.border_width;
    int cw = std::min(a.width, pw - x), ch = std::min(a.height, ph - y);
    if (x >= 0 && y >= 0 && cw > 0 && ch > 0)
        img = XGetImage(dpy, pixmap, x, y, cw, ch, AllPlanes, ZPixmap);
    XFreePixmap(dpy, pixmap);
    XSync(dpy, False);
    if (failed && img)
    {
        XDestroyImage(img);
        img = NULL;
    }
    return img;
}

/* read from the screen: right only if nothing is above the window */
static XImage *fromScreen(Display *dpy, Window w, Window root, const XWindowAttributes &a)
{
    int x = 0, y = 0;
    Window child;
    int screen = DefaultScreen(dpy);
    if (!XTranslateCoordinates(dpy, w, root, 0, 0, &x, &y, &child)) return NULL;
    if (x < 0 || y < 0 || x + a.width > DisplayWidth(dpy, screen)
            || y + a.height > DisplayHeight(dpy, screen))
        return NULL;

    failed = false;
    XImage *img = XGetImage(dpy, w, 0, 0, a.width, a.height, AllPlanes, ZPixmap);
    XSync(dpy, False);
    if (failed && img)
    {
        XDestroyImage(img);
        img = NULL;
    }
    return img;
}

bool captureWindow(Display *dpy, Window w, Window root, bool direct, int maxW, int maxH,
        Bitmap &out)
{
    XErrorHandler old = XSetErrorHandler(catchError);
    failed = false;

    XWindowAttributes a;
    XImage *img = NULL;
    if (XGetWindowAttributes(dpy, w, &a) && !failed && a.map_state == IsViewable
            && a.width > 0 && a.height > 0)
    {
        img = fromCompositor(dpy, w, root, a);
        if (!img && direct)
            img = fromScreen(dpy, w, root, a);
    }
    XSetErrorHandler(old);
    if (!img) return false;

    /* ordinary 24 or 32 bit colors only */
    bool masked = img->red_mask || img->green_mask || img->blue_mask; /* pixmaps have none */
    if ((masked && (img->red_mask != 0xff0000 || img->green_mask != 0xff00
                || img->blue_mask != 0xff))
            || (img->bits_per_pixel != 32 && img->bits_per_pixel != 24))
    {
        XDestroyImage(img);
        return false;
    }

    int cw = img->width, ch = img->height;
    long scale = std::min(1000L, std::min(maxW * 1000L / cw, maxH * 1000L / ch));
    int ow = std::max(1L, cw * scale / 1000), oh = std::max(1L, ch * scale / 1000);

    int one = 1;
    bool direct32 = img->bits_per_pixel == 32 && img->byte_order == (*(char *)&one ? LSBFirst : MSBFirst);

    out.w = ow;
    out.h = oh;
    out.px.assign((size_t)ow * oh, 0);
    for (int j = 0; j < oh; j++)
    {
        int y0 = j * ch / oh, y1 = std::max((j + 1) * ch / oh, y0 + 1);
        for (int i = 0; i < ow; i++)
        {
            int x0 = i * cw / ow, x1 = std::max((i + 1) * cw / ow, x0 + 1);
            unsigned long r = 0, g = 0, b = 0;
            /* three by three samples inside the block of source pixels */
            for (int sy = 0; sy < 3; sy++)
                for (int sx = 0; sx < 3; sx++)
                {
                    int x = x0 + (x1 - x0) * (2 * sx + 1) / 6, y = y0 + (y1 - y0) * (2 * sy + 1) / 6;
                    unsigned long p = direct32
                        ? ((const unsigned int *)(img->data + (size_t)y * img->bytes_per_line))[x]
                        : XGetPixel(img, x, y);
                    r += p >> 16 & 0xff;
                    g += p >> 8 & 0xff;
                    b += p & 0xff;
                }
            out.px[(size_t)j * ow + i] = 0xff000000U | (unsigned int)(r / 9) << 16
                    | (unsigned int)(g / 9) << 8 | (unsigned int)(b / 9);
        }
    }
    XDestroyImage(img);
    return true;
}
