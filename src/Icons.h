#ifndef _ICONS_H_
#define _ICONS_H_

#include <string>
#include <vector>
#include <X11/Xlib.h>
#include "Canvas.h"

/* All bitmaps come out with their longer side equal to size, so drawing
 * them needs no scaling and they stay sharp. */

/* an image file; prefers a theme icon drawn for exactly that size */
Bitmap loadIcon(const std::string &path, int size);

/* the path of an icon in the hicolor theme or pixmaps, or "" */
std::string themeIcon(const std::string &name, int size);

/* a window's icon, names being those of its application: the one of its
 * desktop entry, else its own, or from the theme if its own is too small */
Bitmap windowIcon(Display *dpy, Window w, const std::vector<std::string> &names, int size);

bool saveIcon(const Bitmap &bitmap, const std::string &path);

#endif
