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

/* straight argb with coverage over a premultiplied pixel */
static inline void mix(unsigned int &dst, unsigned int argb, int coverage)
{
    if (coverage == 255 && argb >= 0xff000000U)
        dst = argb; /* opaque: nothing to mix */
    else if (argb >> 24)
        over(dst, premultiply(argb, coverage));
}

void Canvas::blend(int x, int y, unsigned int argb, int coverage)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;

    mix(px[(size_t)y * w + x], argb, coverage);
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
    if (dw <= 0 || dh <= 0 || b.px.empty()) return;

    /* the part of the destination inside the canvas */
    int i0 = std::max(0, -x), i1 = std::min(dw, w - x);
    int j0 = std::max(0, -y), j1 = std::min(dh, h - y);
    if (i0 >= i1 || j0 >= j1) return;

    bool same = dw == b.w && dh == b.h; /* the usual case: no scaling */
    std::vector<int> column;
    if (!same)
    {
        column.resize(i1 - i0);
        for (int i = i0; i < i1; i++)
            column[i - i0] = i * b.w / dw;
    }

    for (int j = j0; j < j1; j++)
    {
        const unsigned int *from = &b.px[(size_t)(same ? j : j * b.h / dh) * b.w];
        unsigned int *to = &px[(size_t)(y + j) * w + x];
        if (same)
            for (int i = i0; i < i1; i++)
                mix(to[i], from[i], opacity);
        else
            for (int i = i0; i < i1; i++)
                mix(to[i], from[column[i - i0]], opacity);
    }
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
/* measuring is cheap, but the same few strings are measured at every redraw */
void TextFont::size(const std::string &text, int &w, int &h)
{
    w = h = 0;
    if (!font || text.empty()) return;

    std::map<std::string, std::pair<int, int> >::iterator found = sizes.find(text);
    if (found == sizes.end())
    {
        if (sizes.size() >= 256) sizes.clear(); /* window titles come and go */
        imlib_context_set_font(font);
        std::pair<int, int> s(0, 0);
        imlib_get_text_size(text.c_str(), &s.first, &s.second);
        found = sizes.insert(std::make_pair(text, s)).first;
    }
    w = found->second.first;
    h = found->second.second;
}

void TextFont::draw(Canvas &c, const std::string &text, int x, int y, unsigned int argb)
{
    const Mask &m = mask(text);
    if (m.coverage.empty() || !(argb >> 24)) return;

    int i0 = std::max(0, -x), i1 = std::min(m.w, c.w - x);
    int j0 = std::max(0, -y), j1 = std::min(m.h, c.h - y);
    for (int j = j0; j < j1; j++)
    {
        const unsigned char *cover = &m.coverage[(size_t)j * m.w];
        unsigned int *to = &c.px[(size_t)(y + j) * c.w + x];
        for (int i = i0; i < i1; i++)
            if (cover[i])
                mix(to[i], argb, cover[i]);
    }
}

/* ---- X output ---- */

static int ignoreXError(Display *, XErrorEvent *) { return 0; } /* windows vanish at any time */

Painter::Painter()
    : display(NULL), screen(0), depth(0), root(None), visual(NULL), colormap(None),
      gc(None), composited(false), wallpaper(NULL), kept(false), wallX(0), wallY(0),
      wallW(0), wallH(0), shownValid(false), shownMixed(false), shownWindow(None),
      shownX(0), shownY(0), shownW(0), shownRows(0)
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
    shownValid = false;
}

void Painter::invalidate()
{
    shownValid = false;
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
    bool blended = !composited || depth != 32;

    /* a window presented often: only what differs from last time is worked
     * on and sent */
    bool same = keep && shownValid && w == shownWindow && c.w == shownW && rows == shownRows
            && screenX == shownX && screenY == shownY && blended == shownMixed;
    int x0 = 0, x1 = c.w, y0 = 0, y1 = rows; /* the part that changed */

    if (blended)
    {
        /* no compositor: fake the transparency over the wallpaper */
        XImage *back = wallpaper;
        if (!keep)
            back = readWallpaper(screenX, screenY, c.w, rows);
        else if (!kept || screenX != wallX || screenY != wallY || c.w != wallW || rows != wallH)
        {
            forgetWallpaper();
            same = false;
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

        /* the panel's own output stays in `mixed` between calls; other windows use a scratch one */
        std::vector<unsigned int> &out = keep ? mixed : scratch;
        out.resize((size_t)c.w * rows);
        if (keep) shown.resize((size_t)c.w * rows);
        if (same) { x0 = c.w; x1 = 0; y0 = rows; y1 = 0; }

        for (int j = 0; j < rows; j++)
        {
            const unsigned int *from = pixels + (size_t)j * c.w;
            unsigned int *to = &out[(size_t)j * c.w];
            unsigned int *before = keep ? &shown[(size_t)j * c.w] : NULL;
            const unsigned int *wall = direct
                    ? (const unsigned int *)(back->data + j * back->bytes_per_line) : NULL;

            for (int i = 0; i < c.w; i++)
            {
                if (same && from[i] == before[i]) continue;

                unsigned int res = (wall ? wall[i] : back ? XGetPixel(back, i, j) : 0x303036)
                        | 0xff000000U;
                unsigned int s = from[i];
                if (s >> 24)
                    over(res, s);
                to[i] = res;
                if (keep) before[i] = s;
                if (same)
                {
                    x0 = std::min(x0, i);
                    x1 = std::max(x1, i + 1);
                    y0 = std::min(y0, j);
                    y1 = j + 1;
                }
            }
        }
        if (!keep && back) XDestroyImage(back);
        pixels = &out[0];
    }
    else if (same)
    {
        /* with a compositor the canvas itself is sent */
        shown.resize((size_t)c.w * rows);
        x0 = c.w; x1 = 0; y0 = rows; y1 = 0;
        for (int j = 0; j < rows; j++)
        {
            const unsigned int *from = pixels + (size_t)j * c.w;
            unsigned int *before = &shown[(size_t)j * c.w];
            for (int i = 0; i < c.w; i++)
                if (from[i] != before[i])
                {
                    before[i] = from[i];
                    x0 = std::min(x0, i);
                    x1 = std::max(x1, i + 1);
                    y0 = std::min(y0, j);
                    y1 = j + 1;
                }
        }
    }
    else if (keep)
        shown.assign(pixels, pixels + (size_t)c.w * rows);

    if (keep)
    {
        shownValid = true;
        shownWindow = w;
        shownW = c.w;
        shownRows = rows;
        shownX = screenX;
        shownY = screenY;
        shownMixed = blended;
    }
    if (x0 >= x1 || y0 >= y1) return; /* nothing changed */

    XImage *img = XCreateImage(display, visual, depth, ZPixmap, 0, (char *)pixels,
            c.w, rows, 32, 0);
    if (!img) return;
    int one = 1;
    img->byte_order = *(char *)&one ? LSBFirst : MSBFirst;
    XPutImage(display, w, gc, img, x0, y0, x0, y0, x1 - x0, y1 - y0);
    img->data = NULL; /* not ours to free */
    XDestroyImage(img);
}
