#ifndef _THUMB_H_
#define _THUMB_H_

#include <X11/Xlib.h>
#include "Canvas.h"

/* A picture of a window's contents, scaled down to fit maxW x maxH (never
 * enlarged). It comes from the compositor's copy of the window when there is
 * one. Without a compositor only a window on top can be read from the screen,
 * so that is tried when direct is true. Returns false if there is no picture. */
bool captureWindow(Display *dpy, Window w, Window root, bool direct, int maxW, int maxH,
        Bitmap &out);

#endif
