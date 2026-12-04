#ifndef _WINDOWS_H_
#define _WINDOWS_H_

#include <string>
#include <vector>
#include <X11/Xlib.h>
#include "Canvas.h"

/* What the panel knows about a window. It is read once and then only the
 * part named by a PropertyNotify is read again. */
struct Client
{
    std::string title;
    std::vector<std::string> apps; /* lower case names of its application */
    Bitmap icon;                   /* empty until first shown */
    bool listed;                   /* belongs on a taskbar */
    bool minimized, maximized;
    long desktop;                  /* -1: all desktops */
    bool demands, urgent;          /* asks for attention: window state, WM_HINTS */
    Bitmap thumb;                  /* last picture of its contents, for previews */

    Client() : listed(false), minimized(false), maximized(false), desktop(-1),
        demands(false), urgent(false) {}
    bool attention() const { return demands || urgent; }
};

/* start watching a window and read it */
Client watchClient(Display *dpy, Window w);

enum Change { NOTHING, TITLE, CONTENTS };
/* a property of the window changed; CONTENTS: the taskbar needs rebuilding */
Change updateClient(Display *dpy, Window w, Atom what, Client &client);

/* the process behind a window, 0 if unknown */
long windowPid(Display *dpy, Window w);

#endif
