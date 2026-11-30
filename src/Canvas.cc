#include <algorithm>
#include <stdio.h>
#include "Canvas.h"
#include "XUtil.h"

/* ---- canvas ---- */

void Canvas::reset(int width, int height)
{
    w = width;
    h = height;
    px.assign((size_t)w * h, 0);
}

static inline unsigned int premultiply(unsigned int argb, int coverage)
{
    unsigned int a = (argb >> 24) * coverage / 255, res = a << 24;
    for (int sh = 0; sh < 24; sh += 8)
        res |= (((argb >> sh) & 0xff) * a / 255) << sh;
    return res;
}

void Canvas::blend(int x, int y, unsigned int argb, int coverage)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;

    unsigned int &dst = px[(size_t)y * w + x];
    if (coverage == 255 && argb >= 0xff000000U)
        dst = argb; /* opaque: nothing to mix */
    else if (argb >> 24)
        over(dst, premultiply(argb, coverage));
}

void Canvas::rect(int x, int y, int rw, int rh, unsigned int argb, int radius)
{
    unsigned int src = premultiply(argb, 255);

    for (int j = std::max(0, -y); j < rh && y + j < h; j++)
    {
        /* rows within the corners start further in */
        int cy = std::max(std::max(radius - j, j - (rh - 1 - radius)), 0), inset = 0;
        while (cy && inset < radius
                && (radius - inset) * (radius - inset) + cy * cy > radius * radius)
            inset++;

        int from = std::max(x + inset, 0), to = std::min(x + rw - inset, w);
        if (from >= to) continue;

        /* neighbors are mostly alike, so one mixing serves a whole run */
        unsigned int *p = &px[(size_t)(y + j) * w + from], *end = p + (to - from);
        unsigned int before = *p, after = before;
        over(after, src);
        for (; p < end; p++)
        {
            if (*p != before)
            {
                before = after = *p;
                over(after, src);
            }
            *p = after;
        }
    }
}

void Canvas::image(const Bitmap &b, int x, int y, int dw, int dh, int opacity)
{
    for (int j = 0; j < dh; j++)
        for (int i = 0; i < dw; i++)
            blend(x + i, y + j, b.px[(size_t)(j * b.h / dh) * b.w + i * b.w / dw], opacity);
}

/* ---- text ---- */

TextFont::~TextFont()
{
    if (!font) return;
    imlib_context_set_font(font);
    imlib_free_font();
}

bool TextFont::load(const std::string &name)
{
    font = imlib_load_font(name.c_str());
    return font != NULL;
}

/* render white on black and use the brightness as coverage */
const TextFont::Mask &TextFont::mask(const std::string &text)
{
    std::map<std::string, Mask>::iterator found = masks.find(text);
    if (found != masks.end()) return found->second;

    if (masks.size() >= 64) masks.clear(); /* window titles come and go */
    Mask &m = masks[text];
    m.w = m.h = 0;
    if (!font || text.empty()) return m;

    int w = 0, h = 0;
    imlib_context_set_font(font);
    imlib_get_text_size(text.c_str(), &w, &h);
    if (w <= 0 || h <= 0 || w > 4096) return m;
    m.w = w;
    m.h = h;

    Imlib_Image img = imlib_create_image(w, h);
    imlib_context_set_image(img);
    imlib_context_set_blend(1);
    imlib_context_set_color(0, 0, 0, 255);
    imlib_image_fill_rectangle(0, 0, w, h);
    imlib_context_set_color(255, 255, 255, 255);
    imlib_text_draw(0, 0, text.c_str());

    DATA32 *data = imlib_image_get_data_for_reading_only();
    m.coverage.resize((size_t)w * h);
    for (size_t i = 0; i < m.coverage.size(); i++)
        m.coverage[i] = (data[i] >> 16) & 0xff;
    imlib_free_image();
    return m;
}

/* measuring is cheap, so it renders nothing */
void TextFont::size(const std::string &text, int &w, int &h)
{
    w = h = 0;
    if (!font || text.empty()) return;
    imlib_context_set_font(font);
    imlib_get_text_size(text.c_str(), &w, &h);
}

void TextFont::draw(Canvas &c, const std::string &text, int x, int y, unsigned int argb)
{
    const Mask &m = mask(text);
    if (m.coverage.empty()) return;

    for (int j = 0; j < m.h; j++)
        for (int i = 0; i < m.w; i++)
            if (m.coverage[(size_t)j * m.w + i])
                c.blend(x + i, y + j, argb, m.coverage[(size_t)j * m.w + i]);
}

/* ---- X output ---- */

static int ignoreXError(Display *, XErrorEvent *) { return 0; } /* windows vanish at any time */

Painter::Painter()
    : display(NULL), screen(0), depth(0), root(None), visual(NULL), colormap(None),
      gc(None), composited(false), wallpaper(NULL), kept(false), wallX(0), wallY(0),
      wallW(0), wallH(0)
{
}

Painter::~Painter()
{
    forgetWallpaper();
    if (!display) return;
    if (gc) XFreeGC(display, gc);
    XCloseDisplay(display);
}

void Painter::open()
{
    if (!(display = XOpenDisplay(NULL)))
        throw "Couldn't open display";
    XSetErrorHandler(ignoreXError);

    screen = DefaultScreen(display);
    root = RootWindow(display, screen);

    /* a 32 bit visual gives real transparency when a compositor runs */
    XVisualInfo info;
    if (XMatchVisualInfo(display, screen, 32, TrueColor, &info))
    {
        visual = info.visual;
        depth = 32;
    }
    else
    {
        visual = DefaultVisual(display, screen);
        depth = DefaultDepth(display, screen);
    }
    colormap = XCreateColormap(display, root, visual, AllocNone);
}

Window Painter::createWindow(int w, int h, bool overrideRedirect)
{
    XSetWindowAttributes attr;
    attr.colormap = colormap;
    attr.border_pixel = 0;
    attr.background_pixmap = None;
    attr.override_redirect = overrideRedirect;

    Window win = XCreateWindow(display, root, 0, 0, w, h, 0, depth, InputOutput, visual,
            CWColormap | CWBorderPixel | CWBackPixmap | CWOverrideRedirect, &attr);
    if (!gc)
        gc = XCreateGC(display, win, 0, NULL);
    return win;
}

void Painter::checkCompositor()
{
    char selection[32];
    snprintf(selection, sizeof(selection), "_NET_WM_CM_S%d", screen);
    composited = XGetSelectionOwner(display, atom(display, selection)) != None;
}

void Painter::forgetWallpaper()
{
    if (wallpaper) XDestroyImage(wallpaper);
    wallpaper = NULL;
    kept = false;
}

/* the wallpaper behind a rectangle of the screen, NULL if it can't be read */
XImage *Painter::readWallpaper(int x, int y, int w, int h)
{
    std::vector<long> pixmap = property(display, root, "_XROOTPMAP_ID", 1);
    if (pixmap.empty()) return NULL;

    Window r;
    int px, py;
    unsigned int pw, ph, border, d;
    if (!XGetGeometry(display, pixmap[0], &r, &px, &py, &pw, &ph, &border, &d)
            || x < 0 || y < 0 || x + w > (int)pw || y + h > (int)ph)
        return NULL;
    return XGetImage(display, pixmap[0], x, y, w, h, AllPlanes, ZPixmap);
}

void Painter::present(Window w, const Canvas &c, int sy, int rows, int screenX, int screenY,
        bool keep)
{
    if (rows <= 0) return;
    const unsigned int *pixels = &c.px[(size_t)sy * c.w];

    if (!composited || depth != 32)
    {
        /* no compositor: fake the transparency over the wallpaper */
        XImage *back = wallpaper;
        if (!keep)
            back = readWallpaper(screenX, screenY, c.w, rows);
        else if (!kept || screenX != wallX || screenY != wallY || c.w != wallW || rows != wallH)
        {
            forgetWallpaper();
            back = wallpaper = readWallpaper(screenX, screenY, c.w, rows);
            kept = true;
            wallX = screenX;
            wallY = screenY;
            wallW = c.w;
            wallH = rows;
        }

        /* XGetPixel is slow; the usual 32 bit image can be read directly */
        int one = 1;
        bool direct = back && back->bits_per_pixel == 32
                && back->byte_order == (*(char *)&one ? LSBFirst : MSBFirst);

        mixed.resize((size_t)c.w * rows);
        for (int j = 0; j < rows; j++)
        {
            const unsigned int *from = pixels + (size_t)j * c.w;
            unsigned int *to = &mixed[(size_t)j * c.w];
            if (direct)
            {
                const unsigned int *wall = (const unsigned int *)(back->data
                        + j * back->bytes_per_line);
                for (int i = 0; i < c.w; i++)
                {
                    unsigned int res = wall[i] | 0xff000000U;
                    over(res, from[i]);
                    to[i] = res;
                }
                continue;
            }
            for (int i = 0; i < c.w; i++)
            {
                unsigned int res = (back ? XGetPixel(back, i, j) : 0x303036) | 0xff000000U;
                over(res, from[i]);
                to[i] = res;
            }
        }
        if (!keep && back) XDestroyImage(back);
        pixels = &mixed[0];
    }

    XImage *img = XCreateImage(display, visual, depth, ZPixmap, 0, (char *)pixels,
            c.w, rows, 32, 0);
    if (!img) return;
    int one = 1;
    img->byte_order = *(char *)&one ? LSBFirst : MSBFirst;
    XPutImage(display, w, gc, img, 0, 0, 0, 0, c.w, rows);
    img->data = NULL; /* not ours to free */
    XDestroyImage(img);
}
