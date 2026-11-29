#ifndef _TRAY_H_
#define _TRAY_H_

#include <vector>
#include <X11/Xlib.h>
#include <X11/extensions/Xdamage.h>

/* The freedesktop system tray (XEmbed): other programs hand us their icon
 * windows. Each one sits in its own socket window inside the panel. The sockets
 * are redirected off screen, and the panel paints their contents itself, so the
 * icons share its translucent background. */
class Tray
{
public:
    Tray(Display *display, int screen);
    ~Tray();

    /* become the system tray; false if another program already is */
    bool start(Window panel, Visual *visual, int depth, Colormap colormap,
            unsigned long color, int iconSize);

    /* true if the event was about the tray; changed: icons came or went,
     * redraw: an icon painted itself */
    bool handle(XEvent &ev, bool &changed, bool &redraw);

    /* blend the icons into premultiplied ARGB pixels of the whole panel;
     * dy turns window rows into buffer rows */
    void paint(unsigned int *pixels, int w, int h, int dy);

    /* room needed in the panel, 0 without icons */
    int width() const;
    void place(int x, int y, int height);

    /* give the icons back, so they can move to another tray */
    void release();

private:
    struct Icon
    {
        Window win, socket;
        Damage damage;
        Colormap colormap;              /* None unless made for this socket */
        bool argb, mapped;
        std::vector<unsigned int> pixels; /* last picture read */
    };

    Display *display;
    int screen, size;
    Window panel;
    Visual *visual;             /* of the panel, offered to the icons */
    Colormap colormap;
    int depth, damageEvent;
    unsigned long color;        /* panel color, background of opaque icons */
    int x, y, height;
    std::vector<Icon> icons;

    Atom atom(const char *name);
    int find(Window w) const;
    bool wantsMap(Window w);
    void dock(Window w);
    void remove(int i);
    void arrange();
};

#endif
