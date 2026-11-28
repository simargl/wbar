#include <sys/select.h>
#include <stdlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <string.h>
#include "XWin.h"
#include "i18n.h"

using namespace std;

unsigned char* repack64(unsigned char *repack_data, long repack_sz);

XWin::XWin(int xx, int yy, int ww, int hh) :
    eventMask(NoEventMask), x(xx), y(yy), w(ww), h(hh)
{

    /* if(threads) XInitThreads() */
    int defScreen;
    XSetWindowAttributes attr;
    attr.bit_gravity = StaticGravity;
    attr.backing_store = Always;
    
    if (!(display = XOpenDisplay(NULL)))
        throw _("Couldn't open display");

    defScreen = DefaultScreen(display);
    if (!(visual = DefaultVisual(display, defScreen)))
        throw _("Couldn't get visual");
    if (!(colormap = DefaultColormap(display, defScreen)))
        throw _("Couln't get colormap");
    if (!(depth = DefaultDepth(display, defScreen)))
        throw _("Couldn't get depth");
    if (!(window = XCreateSimpleWindow(display,
            DefaultRootWindow(display), x, y, w, h, 0, 0, 0)))
        throw _("Couldn't create window");

    /* prepare for delete window */
    delWindow = XInternAtom(display, "WM_DELETE_WINDOW", false);
    /* Set WM Protocols to report window delete event */
    XSetWMProtocols(display, window, &delWindow, 1);

    XClassHint ch = {(char *)PACKAGE_NAME, (char *)PACKAGE_NAME};
    XSetClassHint(display, window, &ch);
    XChangeWindowAttributes(display, window, CWBitGravity|CWBackingStore, &attr);
}

XWin::~XWin()
{
    XDestroyWindow(display, window);
    XCloseDisplay(display);
}

void XWin::selectInput(int ev_mask, int taskbar_set)
{
    eventMask = ev_mask;
    XSelectInput(display, window, ev_mask);
    if (taskbar_set) {
	XSelectInput(display, XDefaultRootWindow(display), PropertyChangeMask);
	eventMask = ev_mask|PropertyChangeMask;
    }
}

void XWin::lowerWindow()
{
    XLowerWindow(display, window);
}

void XWin::raiseWindow()
{
    XRaiseWindow(display, window);
}

void XWin::mapWindow()
{
    XMapWindow(display, window);
}

void XWin::unMapWindow()
{
    XUnmapWindow(display, window);
}

bool XWin::nextEvent(XEvent *ev, int timeout_ms)
{
    while (true)
    {
        while (!XPending(display))
        {
            int fd = ConnectionNumber(display);
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(fd, &fds);

            struct timeval tv;
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;

            /* a signal (a finished child) also ends a timed wait */
            if (select(fd + 1, &fds, NULL, NULL, timeout_ms < 0 ? NULL : &tv) <= 0
                    && timeout_ms >= 0)
                return false;
        }

        XNextEvent(display, ev);

        if (ev->type == ClientMessage)
        {
            if ((Atom)ev->xclient.data.l[0] == delWindow)
                exit (0);
            continue;
        }

        /* only the newest of a run of pointer motions matters; nothing else
         * is dropped, or the taskbar would miss window changes */
        if (ev->type == MotionNotify && XPending(display))
        {
            XEvent next;
            XPeekEvent(display, &next);
            if (next.type == MotionNotify)
                continue;
        }
        return true;
    }
}

void XWin::setAbove()
{
    Atom a = XInternAtom(display, "_NET_WM_STATE", False);
    Atom prop = XInternAtom(display, "_NET_WM_STATE_ABOVE", False);
    XChangeProperty(display, window, a, XA_ATOM, 32, PropModeAppend, (unsigned char *) &prop, 1);
}

/* ask the window manager to keep other windows out of the panel's strip */
void XWin::setStrut(int edge, int size, int start, int end)
{
    long strut[12] = { 0 };
    strut[edge] = size;
    strut[4 + 2*edge] = start;
    strut[5 + 2*edge] = end;

    XChangeProperty(display, window, XInternAtom(display, "_NET_WM_STRUT_PARTIAL", False),
            XA_CARDINAL, 32, PropModeReplace, (unsigned char *) strut, 12);
    XChangeProperty(display, window, XInternAtom(display, "_NET_WM_STRUT", False),
            XA_CARDINAL, 32, PropModeReplace, (unsigned char *) strut, 4);
}

void XWin::setName(char *name)
{
    XTextProperty windowName;
    XStringListToTextProperty(&name, 1, &windowName);

    XSetWMName(display, window, &windowName);
}

void XWin::moveNresize(int x, int y, int w, int h)
{
    XMoveResizeWindow(display, window, x, y, w, h);
}

int XWin::screenWidth() const
{
    return WidthOfScreen(DefaultScreenOfDisplay(display));
}

int XWin::screenHeight()const
{
    return HeightOfScreen(DefaultScreenOfDisplay(display));
}

Display *XWin::getDisplay() { return display; }
Visual *XWin::getVisual() { return visual; }
Colormap XWin::getColormap() { return colormap; }
Drawable XWin::getDrawable() { return window; }

/* Dont allow window manager to decorate / restack / remap / ... */
void XWin::setOverrideRedirection(Bool ovr)
{
    XSetWindowAttributes attr;

    attr.override_redirect = ovr;
    attr.background_pixmap = None; //Copy from back;

    XChangeWindowAttributes(display, window, CWOverrideRedirect | CWBackPixmap  , &attr);
}

void XWin::setDockWindow()
{
    Atom a = XInternAtom(display, "_NET_WM_WINDOW_TYPE", True);

    if (a != None)
    {
        //Atom prop = XInternAtom(display, "_NET_WM_WINDOW_TYPE_DESKTOP", True);
        //Atom prop = XInternAtom(display, "_NET_WM_WINDOW_TYPE_NORMAL", True);
        Atom prop = XInternAtom(display, "_NET_WM_WINDOW_TYPE_DOCK", True);
        XChangeProperty(display, window, a, XA_ATOM, 32, PropModeReplace, (unsigned char *) &prop, 1);
    }
}

void XWin::noDecorations()
{
    Atom a = XInternAtom(display, "_MOTIF_WM_HINTS", True);

    if (a != None)
    {
        long prop[5] = { 2, 0, 0, 0, 0 };
        XChangeProperty(display, window, a, a, 32, PropModeReplace, (unsigned char *) prop, 5);
    }
}

void XWin::setSticky()
{
    Atom a = XInternAtom(display, "_NET_WM_DESKTOP", True);

    if (a != None)
    {
        long prop = 0xFFFFFFFF;
        XChangeProperty(display, window, a, XA_CARDINAL, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }

    a = XInternAtom(display, "_NET_WM_STATE", True);
    if (a != None)
    {
        Atom prop = XInternAtom(display, "_NET_WM_STATE_STICKY", True);
        XChangeProperty(display, window, a, XA_ATOM, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }
}

void XWin::skipTaskNPager()
{

    Atom a = XInternAtom(display, "_NET_WM_STATE", True);
    if (a != None)
    {
        Atom prop = XInternAtom(display, "_NET_WM_STATE_SKIP_TASKBAR", True);
        XChangeProperty(display, window, a, XA_ATOM, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }

    a = XInternAtom(display, "_NET_WM_STATE", True);
    if (a != None)
    {
        Atom prop = XInternAtom(display, "_NET_WM_STATE_SKIP_PAGER", True);
        XChangeProperty(display, window, a, XA_ATOM, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }
}

void XWin::bottomLayer()
{
    Atom a = XInternAtom(display, "_WIN_LAYER", True);
    if (a != None)
    {
        long prop = 0; // 6 is above && _NET_WM_STATE_ABOVE in STATE
        XChangeProperty(display, window, a, XA_CARDINAL, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }

    a = XInternAtom(display, "_NET_WM_STATE", True);
    if (a != None)
    {
        Atom prop = XInternAtom(display, "_NET_WM_STATE_BELOW", True);
        XChangeProperty(display, window, a, XA_ATOM, 32, PropModeAppend, (unsigned char *) &prop, 1);
    }
}

char * XWin::atomName(Atom atomname)
{
    return XGetAtomName(display, atomname);
}

unsigned char * XWin::windowProp(Window *targetWin, const char *reqProp, unsigned long *len){
    Atom a = XInternAtom(display, reqProp, True), actual_type;
    Window tWin;
    Atom proptype;
    const char *workAreaProp = "_NET_WORKAREA";
    const char *viewportProp = "_NET_DESKTOP_VIEWPORT";
    //the following switch would better be organized in some "protos.h" later
    if (targetWin == NULL) {
		tWin = XDefaultRootWindow(display);
	if ((reqProp == workAreaProp) || (reqProp == viewportProp))
		proptype=XA_CARDINAL;
	else
		proptype=XA_WINDOW;
    } else {
		tWin = *targetWin;
		proptype=XA_STRING;
    }

    *len = 0;
    if (a != None) {
    	int form;
    	unsigned long remain;
    	unsigned char * list = NULL;
    	if (XGetWindowProperty(display, tWin, a, 0, 1024, False, proptype, 
			&actual_type, &form, len, &remain, &list) != Success) {
		    	return 0;
		}
    	return list;
    }
    return 0;
}

/* read up to count 32 bit values; returns how many were read */
long XWin::windowCardinals(Window targetWin, const char *reqProp, long *out, long count){
    Atom a = XInternAtom(display, reqProp, True), actual_type;
    int form;
    unsigned long len = 0, remain;
    unsigned char *list = NULL;

    if (a == None || XGetWindowProperty(display, targetWin, a, 0, count, False,
            AnyPropertyType, &actual_type, &form, &len, &remain, &list) != Success)
        return 0;

    long n = (form == 32) ? (long)len : 0;
    for (long k = 0; k < n; k++)
        out[k] = ((long*)list)[k];
    if (list) XFree(list);
    return n;
}

bool XWin::issetHint(Window targetWin, const char *reqProp, const char *reqHint){
    Atom hint = XInternAtom(display, reqHint, True);
    long array[64];
    long n = windowCardinals(targetWin, reqProp, array, 64);

    for (long k = 0; k < n; k++)
        if (hint != None && (Atom) array[k] == hint)
            return true;
    return false;
}

bool XWin::haveAtom(Window targetWin, const char *reqProp){
    long value;
    return windowCardinals(targetWin, reqProp, &value, 1) > 0;
}

/* UTF-8 title if the window has one, else the classic WM_NAME */
std::string XWin::windowTitle(Window targetWin){
    Atom name = XInternAtom(display, "_NET_WM_NAME", False), actual_type;
    Atom utf8 = XInternAtom(display, "UTF8_STRING", False);
    int form;
    unsigned long len = 0, remain;
    unsigned char *prop = NULL;
    std::string title;

    if (XGetWindowProperty(display, targetWin, name, 0, 1024, False, utf8,
            &actual_type, &form, &len, &remain, &prop) == Success && prop) {
        title.assign((char*)prop, len);
        XFree(prop);
    }

    char *plain = NULL;
    if (title.empty() && XFetchName(display, targetWin, &plain) && plain) {
        title = plain;
        XFree(plain);
    }
    return title;
}

// get icon parameters and data, based on xgeticon by Bertrand Mesot
// returns a malloc'ed buffer the caller must free, or NULL
unsigned char *XWin::windowIcon(Window targetWin, int *iw, int *ih){
    Atom a = XInternAtom(display, "_NET_WM_ICON", True), actual_type;
    if (a == None) return NULL;

    int form;
    unsigned long len = 0, remain;
    unsigned char *list = NULL;

//	If not disabled, XErrorHandler will interrupt wbar. Otherwise, remember
//	to handle the returned NULL
    if (XGetWindowProperty(display, targetWin, a, 0, 2, False, XA_CARDINAL,
            &actual_type, &form, &len, &remain, &list) != Success || !list)
        return NULL;

    long width = 0, height = 0;
    if (form == 32 && len == 2) {
        width = ((long*)list)[0];
        height = ((long*)list)[1];
    }
    XFree(list);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024)
        return NULL;

    list = NULL;
    if (XGetWindowProperty(display, targetWin, a, 2, width*height, False,
            XA_CARDINAL, &actual_type, &form, &len, &remain, &list) != Success || !list)
        return NULL;

    unsigned char *data = NULL;
    /* a truncated property must not be read past its end */
    if (form == 32 && len == (unsigned long)(width*height))
        data = repack64(list, width*height);
    XFree(list);

    if (data) {
        *iw = (int)width;
        *ih = (int)height;
    }
    return data;
}

void XWin::windowAction(unsigned long winid){
    XEvent ev;
    long desktop;

    /* switch to the window's desktop first */
    if (windowCardinals((Window) winid, "_NET_WM_DESKTOP", &desktop, 1) == 1
            && (unsigned long)desktop != 0xFFFFFFFFUL) {
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = XDefaultRootWindow(display);
        ev.xclient.message_type = XInternAtom(display, "_NET_CURRENT_DESKTOP", False);
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = desktop;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(display, XDefaultRootWindow(display), False,
                (SubstructureNotifyMask | SubstructureRedirectMask), &ev);
    }

    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = (Window) winid;
    ev.xclient.message_type = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2; /* request comes from a pager/dock */
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(display, XDefaultRootWindow(display), False,
            (SubstructureNotifyMask | SubstructureRedirectMask), &ev);
    //KWin needs explicit raise event
    XRaiseWindow (display,(Window) winid);
}

void XWin::windowIconify(unsigned long winid){
	if (!XWin::issetHint((Window) winid,"_NET_WM_STATE","_NET_WM_STATE_HIDDEN")) 
		XIconifyWindow(display, (Window) winid, DefaultScreen(display));
}

int XWin::windowFocused(){
	int revert;
	Window win_return;
	XGetInputFocus(display,&win_return,&revert);
	if (win_return == window)
		return 1;
	return 0;
}

void XWin::selectWindowInput(unsigned long winid)
{
//    eventMask = ev_mask|PropertyChangeMask;
    XSelectInput(display, (Window) winid, PropertyChangeMask);
}

/* drop repeated leave notifications only */
void XWin::flushAll()
{
    XEvent ev;
    XSync(display, False);
    while (XCheckTypedWindowEvent(display, window, LeaveNotify, &ev));
}

unsigned char *repack64 (unsigned char* repack_data, long repack_sz) {
    unsigned char *repack;
    long repack_alloc;
    long orig_idx, repack_idx;
    /*
    * Check if we are dealing with 64-bit arch. *
    * There, a 64 bit long is returned for CARDINAL32 in XGetWindowProperty
    * with its last four bytes padded with zeroes. We need to remove that
    * padding to pass consistent data to imlib2 
    */    
    if (sizeof(long) == 8) {
	repack_alloc = repack_sz*8;
	if (!(repack = (unsigned char *) malloc(repack_alloc)))
	    return NULL;
	/* 
	* seems somewhat bulky, but doing it in a cycle instead of byte-shift
	* doesn't suffer from endianness incompatibility and doesn't
	* cause potential slowdowns on SMP machines
	*/
	for (orig_idx=repack_idx=0; orig_idx<repack_alloc;) {
	    repack[repack_idx] = repack_data[orig_idx];
	    repack_idx++;orig_idx++;
	    repack[repack_idx] = repack_data[orig_idx];
	    repack_idx++;orig_idx++;
	    repack[repack_idx] = repack_data[orig_idx];
	    repack_idx++;orig_idx++;
	    repack[repack_idx] = repack_data[orig_idx];
	    repack_idx++;orig_idx++;
	    /* skip four padding zeroes */
	    orig_idx+=4;
	}
    } else { /* 32 bit is native for CARDINAL32, return the same data */
	repack_alloc = repack_sz*4;
	if (!(repack = (unsigned char*) malloc(repack_alloc)))
	    return NULL;
	memmove (repack,repack_data,repack_alloc);
    }
    return repack;
}

Pixmap GetRootPixmap (Display *display) {
	Pixmap currentRootPixmap = None;
	Atom act_type;
	Atom _XROOTPMAP_ID = XInternAtom(display, "_XROOTPMAP_ID", False);
	Atom _XSETROOT_ID = XInternAtom(display, "_XSETROOT_ID", False);
	int act_format;
	unsigned long nitems, bytes_after;
	unsigned char *prop = NULL;

	if (XGetWindowProperty ( display,
	DefaultRootWindow(display), _XROOTPMAP_ID, 0, 1,
	False, XA_PIXMAP, &act_type, &act_format, &nitems, &bytes_after,
        &prop) == Success)
        {
//        puts("GetProp succeeded");
                if (prop)
                {
//                puts("prop exists");
                currentRootPixmap = *((Pixmap *) prop);
                XFree (prop);
                }
	}

	if (currentRootPixmap==None && XGetWindowProperty ( display,
	DefaultRootWindow(display), _XSETROOT_ID, 0, 1,
	False, XA_PIXMAP, &act_type, &act_format, &nitems, &bytes_after,
        &prop) == Success)
        {
//        puts("GetProp2 succeeded");
                if (prop)
                {
//                puts("prop2 exists");
                currentRootPixmap = *((Pixmap *) prop);
                XFree (prop);
                }
	}
	return currentRootPixmap;
}
