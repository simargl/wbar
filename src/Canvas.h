#ifndef _CANVAS_H_
#define _CANVAS_H_

#include <map>
#include <utility>
#include <string>
#include <vector>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <Imlib2.h>

/* an image, ARGB with straight alpha */
struct Bitmap
{
    int w, h;
    std::vector<unsigned int> px;

    Bitmap() : w(0), h(0) {}
    bool empty() const { return px.empty(); }
};

/* source over destination, both premultiplied: no channel above its alpha.
 * Works on two channels at once; (v + 1 + (v >> 8)) >> 8 is v / 255. */
static inline void over(unsigned int &dst, unsigned int src)
{
    unsigned int keep = 255 - (src >> 24);
    if (!keep) { dst = src; return; }
    if (keep == 255) return; /* nothing there */

    unsigned int rb = (dst & 0x00ff00ffU) * keep;
    unsigned int ag = ((dst >> 8) & 0x00ff00ffU) * keep;
    rb = ((rb + 0x00010001U + ((rb >> 8) & 0x00ff00ffU)) >> 8) & 0x00ff00ffU;
    ag = (ag + 0x00010001U + ((ag >> 8) & 0x00ff00ffU)) & 0xff00ff00U;
    dst = src + (rb | ag);
}

/* ARGB pixel buffer with premultiplied alpha */
struct Canvas
{
    int w, h;
    std::vector<unsigned int> px;

    void reset(int width, int height);
    void blend(int x, int y, unsigned int argb, int coverage = 255);
    void rect(int x, int y, int rw, int rh, unsigned int argb, int radius = 0);
    void image(const Bitmap &bitmap, int x, int y, int dw, int dh, int opacity);
};

/* an Imlib2 font which renders each string only once */
class TextFont
{
public:
    TextFont() : font(NULL) {}
    ~TextFont();

    bool load(const std::string &name); /* "path/size" without .ttf */
    bool loaded() const { return font != NULL; }
    void size(const std::string &text, int &w, int &h);
    void draw(Canvas &c, const std::string &text, int x, int y, unsigned int argb);

private:
    struct Mask
    {
        int w, h;
        std::vector<unsigned char> coverage;
    };

    Imlib_Font font;
    std::map<std::string, Mask> masks;
    std::map<std::string, std::pair<int, int> > sizes;

    const Mask &mask(const std::string &text);
    TextFont(const TextFont &);
    TextFont &operator=(const TextFont &);
};

/* puts canvases on windows, translucent with or without a compositor */
class Painter
{
public:
    Painter();
    ~Painter();

    Display *display;
    int screen, depth;
    Window root;
    Visual *visual;
    Colormap colormap;
    GC gc;
    bool composited;

    void open(); /* throws if there is no display */
    /* an unmapped window of the visual above */
    Window createWindow(int w, int h, bool overrideRedirect);

    /* rows of the canvas from sy on; screenX/Y: where they appear */
    /* keep: remember the wallpaper there, for a window presented often */
    void present(Window w, const Canvas &c, int sy, int rows, int screenX, int screenY,
            bool keep = false);
    void checkCompositor();
    void forgetWallpaper();
    void invalidate(); /* the window lost its contents: send everything next time */

private:

    XImage *wallpaper; /* the part last kept, may be NULL */
    bool kept;
    std::vector<unsigned int> mixed; /* reused: canvas over wallpaper */
    std::vector<unsigned int> scratch; /* the same for windows not kept */
    int wallX, wallY, wallW, wallH;
    /* what keep presented last, to send only the difference */
    std::vector<unsigned int> shown;
    bool shownValid, shownMixed;
    Window shownWindow;
    int shownX, shownY, shownW, shownRows;

    XImage *readWallpaper(int x, int y, int w, int h);
    Painter(const Painter &);
    Painter &operator=(const Painter &);
};

#endif
