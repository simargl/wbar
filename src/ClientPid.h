#ifndef _CLIENTPID_H_
#define _CLIENTPID_H_

#include <X11/Xlib.h>

/* The process of the program that owns a window, asked from the X server
 * (X-Resource 1.2). For programs that don't set _NET_WM_PID, such as FLTK
 * before 1.3.4. 0 if unknown, as for programs on another machine. */
long clientPid(Display *dpy, Window w);

#endif
