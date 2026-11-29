#ifndef _TRAY_H_
#define _TRAY_H_

#include <vector>
#include <X11/Xlib.h>
#include <X11/extensions/Xdamage.h>
#include "Canvas.h"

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

    /* blend the icons into the canvas of the whole panel */
    void paint(Canvas &canvas);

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
        bool stale;                     /* painted since it was last read */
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

    int find(Window w) const;
    bool wantsMap(Window w);
    void dock(Window w);
    void remove(int i);
    void arrange();
};

#endif
