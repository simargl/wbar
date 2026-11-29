#include <algorithm>
#include <ctype.h>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include "Panel.h"
#include "ClientPid.h"
#include "i18n.h"

#define HIDDEN_ROWS 2        /* strip left at the edge by autohide */
#define HIDE_DELAY_MS 600
#define SEPARATOR 14
#define ACCENT 0xff4c9bffU
#define DESK_CELL 22
#define DESK_GAP 4
#define DESK_MARGIN 6

static int ignoreXError(Display *, XErrorEvent *) { return 0; } /* windows vanish at any time */

static long long nowMs()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static std::string timeText(const char *format)
{
    char text[64] = "";
    time_t now = time(NULL);
    strftime(text, sizeof(text), format, localtime(&now));
    return text;
}

static void freeImage(Imlib_Image img)
{
    if (img) FREE_IMAGE(img);
}

/* ---- canvas ---- */

void Canvas::reset(int width, int heigth)
{
    w = width;
    h = heigth;
    px.assign((size_t)w * h, 0);
}

void Canvas::blend(int x, int y, unsigned int argb, int coverage)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;

    unsigned int a = (argb >> 24) * coverage / 255;
    if (!a) return;

    unsigned int &d = px[(size_t)y * w + x];
    unsigned int res = (a + (d >> 24) * (255 - a) / 255) << 24;
    for (int sh = 0; sh < 24; sh += 8)
        res |= ((((argb >> sh) & 0xff) * a + ((d >> sh) & 0xff) * (255 - a)) / 255) << sh;
    d = res;
}

void Canvas::rect(int x, int y, int rw, int rh, unsigned int argb, int radius)
{
    for (int j = 0; j < rh; j++)
        for (int i = 0; i < rw; i++)
        {
            int cx = std::max(std::max(radius - i, i - (rw - 1 - radius)), 0);
            int cy = std::max(std::max(radius - j, j - (rh - 1 - radius)), 0);
            if (cx * cx + cy * cy <= radius * radius)
                blend(x + i, y + j, argb);
        }
}

/* ---- X helpers ---- */

Atom Panel::atom(const char *name)
{
    return XInternAtom(display, name, False);
}

std::vector<long> Panel::property(Window w, const char *name, long max)
{
    Atom type;
    int format = 0;
    unsigned long n = 0, rest;
    unsigned char *data = NULL;
    std::vector<long> values;

    if (XGetWindowProperty(display, w, atom(name), 0, max, False, AnyPropertyType,
            &type, &format, &n, &rest, &data) == Success && data)
    {
        if (format == 32)
            values.assign((long *)data, (long *)data + n);
        XFree(data);
    }
    return values;
}

std::string Panel::title(Window w)
{
    Atom type;
    int format;
    unsigned long n = 0, rest;
    unsigned char *data = NULL;
    std::string text;

    if (XGetWindowProperty(display, w, atom("_NET_WM_NAME"), 0, 256, False,
            atom("UTF8_STRING"), &type, &format, &n, &rest, &data) == Success && data)
    {
        text.assign((char *)data, n);
        XFree(data);
    }

    char *plain = NULL;
    if (text.empty() && XFetchName(display, w, &plain) && plain)
    {
        text = plain;
        XFree(plain);
    }
    return text;
}

bool Panel::hasState(Window w, const char *state)
{
    std::vector<long> v = property(w, "_NET_WM_STATE");
    return std::find(v.begin(), v.end(), (long)atom(state)) != v.end();
}

bool Panel::wantsTask(Window w)
{
    if (w == window || w == tip || w == menu || hasState(w, "_NET_WM_STATE_SKIP_TASKBAR"))
        return false;

    std::vector<long> type = property(w, "_NET_WM_WINDOW_TYPE");
    return type.empty()
        || type[0] == (long)atom("_NET_WM_WINDOW_TYPE_NORMAL")
        || type[0] == (long)atom("_NET_WM_WINDOW_TYPE_DIALOG");
}

/* ---- icons ---- */

/* scale to the icon size, keeping the aspect; takes ownership of img */
Imlib_Image Panel::fit(Imlib_Image img)
{
    if (!img) return NULL;

    USE_IMAGE(img);
    int w = IMAGE_WIDTH(), h = IMAGE_HEIGHT(), side = opt.iconSize;
    if (w <= 0 || h <= 0 || (std::max(w, h) == side)) return img;

    int nw = w >= h ? side : std::max(1, side * w / h);
    int nh = h >= w ? side : std::max(1, side * h / w);

    imlib_context_set_anti_alias(1);
    Imlib_Image scaled = imlib_create_cropped_scaled_image(0, 0, w, h, nw, nh);
    FREE_IMAGE(img);
    return scaled;
}

Imlib_Image Panel::loadIcon(const std::string &path)
{
    std::string best = path;

    /* a theme icon drawn for exactly this size beats scaling another one */
    size_t at = path.find("/hicolor/");
    if (at != std::string::npos)
    {
        size_t from = at + 9, to = path.find('/', from);
        if (to != std::string::npos)
        {
            char size[32];
            snprintf(size, sizeof(size), "%dx%d", opt.iconSize, opt.iconSize);
            std::string exact = path.substr(0, from) + size + path.substr(to);
            if (access(exact.c_str(), R_OK) == 0) best = exact;
        }
    }

    Imlib_Image img = imlib_load_image_without_cache(best.c_str());
    if (!img)
        std::cout << path << _(" Couldn't load icon image.") << std::endl;
    return fit(img);
}

/* smallest installed theme icon that is at least as large as the panel's */
std::string Panel::themeIcon(const std::string &name)
{
    if (name.empty() || name.find('/') != std::string::npos) return "";

    const int sizes[] = { opt.iconSize, 48, 64, 72, 96, 128, 256 };
    const char *home = getenv("HOME");
    std::string dirs[2] = { std::string(home ? home : "") + "/.local/share/icons/hicolor",
                            "/usr/share/icons/hicolor" };

    for (int s = 0; s < 7; s++)
    {
        if (sizes[s] < opt.iconSize) continue;
        for (int d = 0; d < 2; d++)
        {
            char size[32];
            snprintf(size, sizeof(size), "/%dx%d/apps/", sizes[s], sizes[s]);
            std::string path = dirs[d] + size + name + ".png";
            if (access(path.c_str(), R_OK) == 0) return path;
        }
    }

    std::string path = "/usr/share/pixmaps/" + name + ".png";
    return access(path.c_str(), R_OK) == 0 ? path : "";
}

Imlib_Image Panel::windowIcon(Window w)
{
    /* _NET_WM_ICON holds several sizes: width, height, pixels, repeated */
    std::vector<long> v = property(w, "_NET_WM_ICON", 1L << 22);
    size_t best = 0;
    long bw = 0, bh = 0;

    for (size_t i = 0; i + 2 <= v.size(); )
    {
        long iw = v[i], ih = v[i + 1];
        if (iw <= 0 || ih <= 0 || iw > 1024 || ih > 1024 || (size_t)(iw * ih) > v.size() - i - 2)
            break;

        /* smallest one that is big enough, else the biggest */
        bool enough = iw >= opt.iconSize, haveEnough = bw >= opt.iconSize;
        if (!bw || (enough && (!haveEnough || iw < bw)) || (!enough && !haveEnough && iw > bw))
        {
            best = i + 2;
            bw = iw;
            bh = ih;
        }
        i += 2 + iw * ih;
    }

    /* the window only offers a small icon: scaling it up would blur */
    if (bw < opt.iconSize)
    {
        std::vector<std::string> names = classesOf(w);
        std::string path;
        for (size_t i = 0; i < names.size() && path.empty(); i++)
            path = themeIcon(names[i]);
        if (!path.empty())
        {
            Imlib_Image img = loadIcon(path);
            if (img) return img;
        }
    }

    if (!bw)
        return loadIcon(std::string(PIXMAPDIR) + "/" + PACKAGE_NAME + "/questionmark.png");

    Imlib_Image img = CREATE_IMAGE((int)bw, (int)bh);
    USE_IMAGE(img);
    IMAGE_ENABLE_ALPHA(1);
    DATA32 *out = imlib_image_get_data();
    for (long k = 0; k < bw * bh; k++)
        out[k] = (DATA32)v[best + k];
    imlib_image_put_back_data(out);
    return fit(img);
}

/* ---- setup ---- */

Panel::Panel(const PanelOptions &options, char **argv)
    : opt(options), restartArgv(argv), hideAt(0), hover(-1), pressed(-1),
      clockX(0), clockW(0), separatorX(-1), active(0), composited(false),
      font(NULL), smallFont(NULL), dragWin(0), pressX(0), dragging(false),
      quit(false), menuTarget(0), menuX(0), menuY(0), menuW(0), menuH(0),
      menuLauncher(-1), menuHover(-1), menuPressed(false)
{
    opt.iconSize = std::min(std::max(opt.iconSize, 8), 256);
    opt.pad = std::min(std::max(opt.pad, 2), 64);
    opt.spacing = std::min(std::max(opt.spacing, 0), 64);

    if (!(display = XOpenDisplay(NULL)))
        throw _("Couldn't open display");
    XSetErrorHandler(ignoreXError);

    screen = DefaultScreen(display);
    root = RootWindow(display, screen);
    opt.widthPercent = std::min(std::max(opt.widthPercent, 20), 100);
    setScreenWidth(DisplayWidth(display, screen));
    height = opt.iconSize + 2 * opt.pad;
    visible = height;
    wantShown = true;
    pointerInside = false;

    /* label font from the config, "path/size" */
    size_t slash = opt.font.rfind('/');
    if (slash != std::string::npos)
    {
        if (getenv("HOME")) ADD_FONT_PATH(getenv("HOME"));
        std::string face = opt.font.substr(0, slash);
        int pt = atoi(opt.font.c_str() + slash + 1);
        if (pt < 6) pt = 10;
        char small[16];
        snprintf(small, sizeof(small), "/%d", std::max(pt - 2, 6));
        font = LOAD_FONT(opt.font.c_str());
        smallFont = LOAD_FONT((face + small).c_str());
    }
    if (!font)
        std::cout << _("Problem load font file.") << " " << opt.font << std::endl;

    createWindow();

    loadLaunchers();

    desktops = 1;
    desktop = 0;
    deskX = deskW = 0;
    pressedDesk = -1;

    tray = NULL;
    trayX = 0;
    trayY = 4;
    trayH = height - 8;
    if (opt.tray)
    {
        tray = new Tray(display, screen);
        int size = std::min(std::max(opt.iconSize * 2 / 3, 16), trayH);
        if (!tray->start(window, visual, depth, colormap, opt.background & 0xffffff, size))
        {
            delete tray;
            tray = NULL;
        }
    }

    XSelectInput(display, root, PropertyChangeMask | StructureNotifyMask);
    updateTasks();
    updateStrut();
    place();
    XMapRaised(display, window);

    if (opt.autohide)
        hideAt = nowMs() + 2000; /* show where it is before hiding */
}

Panel::~Panel()
{
    delete tray; /* before the windows it lives in are destroyed */
    for (size_t i = 0; i < launchers.size(); i++) freeImage(launchers[i].icon);
    for (size_t i = 0; i < tasks.size(); i++) freeImage(tasks[i].icon);
    if (font) FREE_FONT(font);
    if (smallFont) FREE_FONT(smallFont);
    XFreeGC(display, gc);
    XDestroyWindow(display, tip);
    XDestroyWindow(display, menu);
    XDestroyWindow(display, window);
    XCloseDisplay(display);
}

void Panel::setScreenWidth(int w)
{
    screenW = w;
    width = w * opt.widthPercent / 100;
    panelX = (w - width) / 2;
}

void Panel::createWindow()
{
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

    XSetWindowAttributes attr;
    attr.colormap = colormap;
    attr.border_pixel = 0;
    attr.background_pixmap = None;
    unsigned long mask = CWColormap | CWBorderPixel | CWBackPixmap;

    window = XCreateWindow(display, root, panelX, 0, width, height, 0, depth,
            InputOutput, visual, mask, &attr);
    attr.override_redirect = True;
    tip = XCreateWindow(display, root, 0, 0, 1, 1, 0, depth,
            InputOutput, visual, mask | CWOverrideRedirect, &attr);
    menu = XCreateWindow(display, root, 0, 0, 1, 1, 0, depth,
            InputOutput, visual, mask | CWOverrideRedirect, &attr);
    XSelectInput(display, menu, ExposureMask | KeyPressMask);
    gc = XCreateGC(display, window, 0, NULL);

    XClassHint cls = { (char *)PACKAGE_NAME, (char *)PACKAGE_NAME };
    XSetClassHint(display, window, &cls);
    XStoreName(display, window, PACKAGE_NAME);

    /* never take the keyboard focus, so the active window stays known */
    XWMHints wm;
    wm.flags = InputHint;
    wm.input = False;
    XSetWMHints(display, window, &wm);

    XSizeHints size;
    size.flags = PPosition | PSize;
    XSetWMNormalHints(display, window, &size);

    Atom type = atom("_NET_WM_WINDOW_TYPE_DOCK");
    XChangeProperty(display, window, atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32,
            PropModeReplace, (unsigned char *)&type, 1);

    Atom state[4] = { atom("_NET_WM_STATE_ABOVE"), atom("_NET_WM_STATE_STICKY"),
        atom("_NET_WM_STATE_SKIP_TASKBAR"), atom("_NET_WM_STATE_SKIP_PAGER") };
    XChangeProperty(display, window, atom("_NET_WM_STATE"), XA_ATOM, 32,
            PropModeReplace, (unsigned char *)state, 4);

    long all = 0xFFFFFFFF;
    XChangeProperty(display, window, atom("_NET_WM_DESKTOP"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)&all, 1);

    XSelectInput(display, window, ExposureMask | PointerMotionMask | ButtonPressMask
            | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask);
}

/* keep maximized windows off the panel; an autohiding panel reserves nothing */
void Panel::updateStrut()
{
    long strut[12] = { 0 };
    if (!opt.autohide)
    {
        int edge = opt.top ? 2 : 3;
        strut[edge] = height;
        strut[4 + 2 * edge] = panelX;
        strut[5 + 2 * edge] = panelX + width - 1;
    }
    XChangeProperty(display, window, atom("_NET_WM_STRUT_PARTIAL"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)strut, 12);
    XChangeProperty(display, window, atom("_NET_WM_STRUT"), XA_CARDINAL, 32,
            PropModeReplace, (unsigned char *)strut, 4);
}

/* ---- tasks and layout ---- */

bool Panel::onDesktop(Window w)
{
    std::vector<long> v = property(w, "_NET_WM_DESKTOP", 1);
    if (v.empty() || desktop < 0) return true;

    unsigned long d = v[0] & 0xFFFFFFFFUL;
    return d == 0xFFFFFFFFUL /* on all desktops */ || d == (unsigned long)desktop;
}

/* put the order of the listed tasks into the order of all windows, leaving
 * those of other desktops where they are */
void Panel::mergeOrder()
{
    size_t next = 0;
    for (size_t i = 0; i < order.size() && next < tasks.size(); i++)
        if (taskIndex((Window)order[i]) >= 0)
            order[i] = (long)tasks[next++].win;
}

int Panel::deskAt(int x) const
{
    if (!deskW || x < deskX + DESK_MARGIN) return -1;

    int number = (x - deskX - DESK_MARGIN) / (DESK_CELL + DESK_GAP);
    return number < desktops ? number : -1;
}

void Panel::switchDesktop(int number)
{
    if (number >= 0 && number < desktops && number != desktop)
        request(root, "_NET_CURRENT_DESKTOP", number, CurrentTime);
}

void Panel::updateTasks()
{
    std::vector<long> a = property(root, "_NET_ACTIVE_WINDOW");
    active = a.empty() ? 0 : (Window)a[0];

    std::vector<long> count = property(root, "_NET_NUMBER_OF_DESKTOPS", 1);
    std::vector<long> current = property(root, "_NET_CURRENT_DESKTOP", 1);
    desktops = count.empty() ? 1 : (int)std::min(std::max(count[0], 1L), 32L);
    desktop = current.empty() ? -1 : (int)current[0]; /* -1: show every window */

    std::vector<Item> next;
    if (opt.taskbar)
    {
        std::vector<long> clients = property(root, "_NET_CLIENT_LIST", 4096);

        /* windows already placed keep their order, new ones go to the end */
        mergeOrder();
        if (order.empty())
            order = property(root, "_WBAR_TASK_ORDER", 4096); /* before a reload */

        std::vector<long> sorted;
        for (size_t k = 0; k < order.size(); k++)
            if (std::find(clients.begin(), clients.end(), order[k]) != clients.end())
                sorted.push_back(order[k]);
        for (size_t i = 0; i < clients.size(); i++)
            if (std::find(sorted.begin(), sorted.end(), clients[i]) == sorted.end())
                sorted.push_back(clients[i]);
        order = sorted;

        /* only the windows of this desktop are listed */
        clients.clear();
        for (size_t i = 0; i < sorted.size(); i++)
        {
            Window w = (Window)sorted[i];
            if (w != window && w != tip && w != menu)
                XSelectInput(display, w, PropertyChangeMask); /* it may move here */
            if (onDesktop(w))
                clients.push_back(sorted[i]);
        }

        /* a pinned app that is running uses its own button, not a new one */
        for (size_t l = 0; l < launchers.size(); l++)
        {
            Item &pinned = launchers[l];
            if (pinned.wmclass.empty()) continue;

            Window found = 0;
            for (size_t i = 0; i < clients.size(); i++)
            {
                Window w = (Window)clients[i];
                if (!wantsTask(w)) continue;
                std::vector<std::string> classes = classesOf(w);
                if (std::find(classes.begin(), classes.end(), pinned.wmclass) == classes.end())
                    continue;
                if (!found || w == pinned.win) found = w; /* stay with the same one */
            }
            pinned.win = found;
            pinned.minimized = found && hasState(found, "_NET_WM_STATE_HIDDEN");
        }

        for (size_t i = 0; i < clients.size(); i++)
        {
            Window w = (Window)clients[i];
            if (!wantsTask(w)) continue;

            bool taken = false;
            for (size_t l = 0; l < launchers.size(); l++)
                taken = taken || launchers[l].win == w;
            if (taken) continue;

            Item it = { w, title(w), "", "", NULL, false, 0, 0 };

            /* keep the icon we already have */
            for (size_t k = 0; k < tasks.size(); k++)
                if (tasks[k].win == w)
                {
                    it.icon = tasks[k].icon;
                    tasks[k].icon = NULL;
                    break;
                }
            if (!it.icon)
                it.icon = windowIcon(w);
            it.minimized = hasState(w, "_NET_WM_STATE_HIDDEN");
            next.push_back(it);
        }
    }

    for (size_t k = 0; k < tasks.size(); k++) freeImage(tasks[k].icon);
    tasks.swap(next);

    hover = pressed = -1;
    hideTip();
    layout();

    /* follow the pressed window, and drop what refers to a closed one */
    if (dragWin)
    {
        pressed = taskIndex(dragWin);
        if (pressed < 0)
        {
            dragWin = 0;
            dragging = false;
        }
    }
    if (menuTarget && !shows(menuTarget))
        closeMenu();
}

/* a sliding top panel shows its lower rows, so the tray moves with them */
void Panel::placeTray()
{
    if (tray)
        tray->place(trayX, trayY - (opt.top ? height - visible : 0), trayH);
}

void Panel::layout()
{
    int slot = opt.iconSize + 12, x = opt.pad;

    clockW = 0;
    if (opt.clock && font)
    {
        int tw = 0, th = 0, dw = 0, dh = 0;
        USE_FONT(font);
        imlib_get_text_size(timeText("%H:%M").c_str(), &tw, &th);
        if (smallFont) USE_FONT(smallFont);
        imlib_get_text_size(timeText("%a %d %b").c_str(), &dw, &dh);
        clockW = std::max(tw, dw) + 2 * opt.pad + 4;
    }
    clockX = width - clockW;

    int trayW = tray ? tray->width() : 0;
    trayX = clockX - trayW - (clockW ? 0 : opt.pad);
    deskW = opt.desktops && desktops > 1
        ? desktops * (DESK_CELL + DESK_GAP) - DESK_GAP + 2 * DESK_MARGIN : 0;
    deskX = (trayW || clockW ? trayX : width - opt.pad) - deskW;
    int right = deskW ? deskX : trayW ? trayX : clockX; /* where tasks have to stop */

    for (size_t i = 0; i < launchers.size(); i++)
    {
        launchers[i].x = x;
        launchers[i].w = slot;
        x += slot + opt.spacing;
    }

    separatorX = -1;
    if (!tasks.empty() && !launchers.empty())
    {
        separatorX = x + SEPARATOR / 2 - opt.spacing / 2;
        x += SEPARATOR;
    }

    /* many windows: narrow their slots so they stay left of the clock */
    int spacing = opt.spacing, w = slot;
    if (!tasks.empty() && x + (int)tasks.size() * (slot + spacing) > right)
    {
        spacing = 0;
        w = std::max(1, std::min(slot, (right - x) / (int)tasks.size()));
    }
    for (size_t i = 0; i < tasks.size(); i++)
    {
        tasks[i].x = x;
        tasks[i].w = w;
        x += w + spacing;
    }

    placeTray();
}

Panel::Item *Panel::item(int index)
{
    if (index < 0) return NULL;
    if (index < (int)launchers.size()) return &launchers[index];
    index -= launchers.size();
    return index < (int)tasks.size() ? &tasks[index] : NULL;
}

int Panel::itemAt(int x)
{
    int n = launchers.size() + tasks.size();
    for (int i = 0; i < n; i++)
        if (x >= item(i)->x && x < item(i)->x + item(i)->w)
            return i;
    return -1;
}

/* ---- drawing ---- */

/* numbered buttons, the current desktop in the accent color */
void Panel::drawDesktops()
{
    if (!deskW) return;

    int side = std::min(DESK_CELL, height - 8), y = (height - side) / 2;
    Imlib_Font f = smallFont ? smallFont : font;

    for (int i = 0; i < desktops; i++)
    {
        int x = deskX + DESK_MARGIN + i * (DESK_CELL + DESK_GAP);
        canvas.rect(x, y, DESK_CELL, side, i == desktop ? ACCENT : 0x28ffffffU, 5);
        if (!f) continue;

        char number[16];
        snprintf(number, sizeof(number), "%d", i + 1);
        int tw = 0, th = 0;
        USE_FONT(f);
        imlib_get_text_size(number, &tw, &th);
        drawText(canvas, f, number, x + (DESK_CELL - tw) / 2, y + (side - th) / 2, 0xffffffffU);
    }
}

/* render white on black and use the brightness as coverage */
void Panel::drawText(Canvas &c, Imlib_Font f, const std::string &s, int x, int y, unsigned int argb)
{
    if (!f || s.empty()) return;

    int w = 0, h = 0;
    USE_FONT(f);
    imlib_get_text_size(s.c_str(), &w, &h);
    if (w <= 0 || h <= 0 || w > 4096) return;

    Imlib_Image mask = CREATE_IMAGE(w, h);
    USE_IMAGE(mask);
    SET_BLEND(1);
    imlib_context_set_color(0, 0, 0, 255);
    imlib_image_fill_rectangle(0, 0, w, h);
    imlib_context_set_color(255, 255, 255, 255);
    imlib_text_draw(0, 0, s.c_str());

    DATA32 *data = imlib_image_get_data_for_reading_only();
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            c.blend(x + i, y + j, argb, (data[j * w + i] >> 16) & 0xff);
    FREE_IMAGE(mask);
}

void Panel::drawItem(Item &it, int index)
{
    bool focused = it.win && it.win == active && !it.minimized;
    int side = std::min(opt.iconSize, std::max(it.w - 2, 1));
    int boxY = 3, boxH = height - 6;

    if (focused)
        canvas.rect(it.x, boxY, it.w, boxH, 0x38ffffffU, 6);
    if (dragging && it.win == dragWin)
        canvas.rect(it.x, boxY, it.w, boxH, 0x50ffffffU, 6);
    else if (index == pressed)
        canvas.rect(it.x, boxY, it.w, boxH, 0x40000000U, 6);
    else if (index == hover)
        canvas.rect(it.x, boxY, it.w, boxH, 0x24ffffffU, 6);

    /* optional hover zoom, limited to the height of the panel */
    if (index == hover && opt.zoom > 1.0f)
        side = std::min((int)(side * opt.zoom), height - 4);

    if (it.icon)
    {
        USE_IMAGE(it.icon);
        int iw = IMAGE_WIDTH(), ih = IMAGE_HEIGHT();
        bool alpha = imlib_image_has_alpha();
        DATA32 *data = imlib_image_get_data_for_reading_only();

        /* icons already have the right size; only zoom or crowding rescales */
        int big = std::max(iw, ih);
        int dw = std::max(1, iw * side / big), dh = std::max(1, ih * side / big);
        int dx = it.x + (it.w - dw) / 2, dy = (height - dh) / 2;

        for (int j = 0; j < dh; j++)
            for (int i = 0; i < dw; i++)
            {
                DATA32 p = data[(j * ih / dh) * iw + i * iw / dw];
                if (!alpha) p |= 0xff000000U;
                canvas.blend(dx + i, dy + j, p, it.minimized ? 140 : 255);
            }
    }
    else
        drawText(canvas, font, it.label.substr(0, 1), it.x + it.w / 2 - 4, height / 2 - 8, 0xffffffffU);

    /* running window: a short mark at the screen edge, long and colored if active */
    if (it.win)
    {
        int len = std::min(focused ? 20 : 8, it.w);
        canvas.rect(it.x + (it.w - len) / 2, opt.top ? 0 : height - 3, len, 3,
                focused ? ACCENT : 0xb0ffffffU, 1);
    }
}

/* put rows of a canvas on a window, with or without a compositor */
void Panel::present(Window w, Canvas &c, int sx, int sy, int rows, int screenX, int screenY)
{
    if (rows <= 0) return;
    std::vector<unsigned int> out(c.px.begin() + (size_t)sy * c.w,
                                  c.px.begin() + (size_t)(sy + rows) * c.w);

    if (!composited || depth != 32)
    {
        /* no compositor: fake the transparency over the wallpaper */
        XImage *back = NULL;
        std::vector<long> pm = property(root, "_XROOTPMAP_ID", 1);
        if (!pm.empty())
        {
            Window r;
            int x, y;
            unsigned int pw, ph, bw, d;
            if (XGetGeometry(display, pm[0], &r, &x, &y, &pw, &ph, &bw, &d)
                    && screenX >= 0 && screenY >= 0
                    && screenX + c.w <= (int)pw && screenY + rows <= (int)ph)
                back = XGetImage(display, pm[0], screenX, screenY, c.w, rows, AllPlanes, ZPixmap);
        }

        for (int j = 0; j < rows; j++)
            for (int i = 0; i < c.w; i++)
            {
                unsigned int &p = out[(size_t)j * c.w + i];
                unsigned int under = back ? XGetPixel(back, i, j) : 0x303036;
                unsigned int a = p >> 24, res = 0xff000000U;
                for (int sh = 0; sh < 24; sh += 8)
                    res |= std::min(255U, ((p >> sh) & 0xff) + ((under >> sh) & 0xff) * (255 - a) / 255) << sh;
                p = res;
            }
        if (back) XDestroyImage(back);
    }

    XImage *img = XCreateImage(display, visual, depth, ZPixmap, 0, (char *)&out[0], c.w, rows, 32, 0);
    if (!img) return;
    int one = 1;
    img->byte_order = *(char *)&one ? LSBFirst : MSBFirst;
    XPutImage(display, w, gc, img, 0, 0, sx, 0, c.w, rows);
    img->data = NULL; /* owned by the vector */
    XDestroyImage(img);
}

void Panel::draw()
{
    char selection[32];
    snprintf(selection, sizeof(selection), "_NET_WM_CM_S%d", screen);
    composited = XGetSelectionOwner(display, atom(selection)) != None;

    canvas.reset(width, height);

    bool hidden = opt.autohide && visible <= HIDDEN_ROWS;
    if (!hidden)
    {
        /* a panel narrower than the screen gets rounded free corners: the
         * rectangle runs past the screen edge, which squares off that side */
        int radius = width < screenW ? 12 : 0;
        canvas.rect(0, opt.top ? -radius : 0, width, height + radius, opt.background, radius);
        canvas.rect(radius, opt.top ? height - 1 : 0, width - 2 * radius, 1, 0x30ffffffU);
        if (separatorX >= 0)
            canvas.rect(separatorX, opt.pad, 1, height - 2 * opt.pad, 0x50ffffffU);

        int n = launchers.size() + tasks.size();
        for (int i = 0; i < n; i++)
            drawItem(*item(i), i);

        drawDesktops();

        if (tray)
            tray->paint(&canvas.px[0], width, height, 0);

        clockShown = timeText("%H:%M");
        if (clockW)
        {
            std::string day = timeText("%a %d %b");
            int tw = 0, th = 0, dw = 0, dh = 0;
            USE_FONT(font);
            imlib_get_text_size(clockShown.c_str(), &tw, &th);
            Imlib_Font second = smallFont ? smallFont : font;
            USE_FONT(second);
            imlib_get_text_size(day.c_str(), &dw, &dh);

            int y = (height - th - dh) / 2;
            drawText(canvas, font, clockShown, clockX + (clockW - tw) / 2, y, 0xffffffffU);
            drawText(canvas, second, day, clockX + (clockW - dw) / 2, y + th, 0xc0ffffffU);
        }
    }

    /* sliding: a bottom panel shows its upper rows, a top one its lower rows */
    int sy = opt.top ? height - visible : 0;
    int screenY = opt.top ? 0 : DisplayHeight(display, screen) - visible;
    present(window, canvas, 0, sy, visible, panelX, screenY);
}

void Panel::showTip()
{
    Item *it = item(hover);
    if (!it || !font || it->label.empty() || visible < height)
    {
        hideTip();
        return;
    }

    std::string text = it->label;
    int tw = 0, th = 0;
    USE_FONT(font);
    imlib_get_text_size(text.c_str(), &tw, &th);

    /* shorten long window titles without cutting a UTF-8 character */
    while (tw > 360 && !text.empty())
    {
        size_t n = text.size() - 1;
        while (n > 0 && (text[n] & 0xc0) == 0x80) n--;
        text.erase(n);
        imlib_get_text_size((text + "...").c_str(), &tw, &th);
    }
    if (text != it->label) text += "...";

    Canvas c;
    c.reset(tw + 16, th + 8);
    c.rect(0, 0, c.w, c.h, 0xe61e1e24U, composited ? 6 : 0);
    drawText(c, font, text, 8, 4, 0xffffffffU);

    int x = std::max(0, std::min(panelX + it->x + it->w / 2 - c.w / 2, screenW - c.w));
    int y = opt.top ? height + 6 : DisplayHeight(display, screen) - height - c.h - 6;
    XMoveResizeWindow(display, tip, x, y, c.w, c.h);
    XMapRaised(display, tip);
    present(tip, c, 0, 0, c.h, x, y);
}

void Panel::hideTip()
{
    XUnmapWindow(display, tip);
}

void Panel::place()
{
    int y = opt.top ? 0 : DisplayHeight(display, screen) - visible;
    XMoveResizeWindow(display, window, panelX, y, width, visible);
    placeTray();
}

/* ---- input ---- */

void Panel::spawn(const std::string &command, const std::string &argument)
{
    if (fork() == 0)
    {
        /* the argument is passed as $0, so it needs no quoting */
        execlp("sh", "sh", "-c", command.c_str(),
                argument.empty() ? "sh" : argument.c_str(), (char *)NULL);
        _exit(127);
    }
}

/* ask the window manager to act on a window */
void Panel::request(Window w, const char *message, long a, long b, long c)
{
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atom(message);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = a;
    ev.xclient.data.l[1] = b;
    ev.xclient.data.l[2] = c;
    XSendEvent(display, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &ev);
}

void Panel::activate(Window w)
{
    std::vector<long> desk = property(w, "_NET_WM_DESKTOP", 1);
    if (!desk.empty() && (desk[0] & 0xFFFFFFFFL) != 0xFFFFFFFFL)
        request(root, "_NET_CURRENT_DESKTOP", desk[0]);

    XMapRaised(display, w);
    request(w, "_NET_ACTIVE_WINDOW", 2); /* 2: from a pager or panel */
}

/* minimize the active window, otherwise bring the window up */
void Panel::toggle(Window w)
{
    std::vector<long> a = property(root, "_NET_ACTIVE_WINDOW");
    if (!a.empty() && (Window)a[0] == w && !hasState(w, "_NET_WM_STATE_HIDDEN"))
        XIconifyWindow(display, w, screen);
    else
        activate(w);
}

void Panel::click(int index, int button)
{
    Item *it = item(index);
    if (button != 1 || !it) return; /* the middle button does nothing */

    if (it->win)
        toggle(it->win);
    else
        spawn(it->command);
}

/* ---- pinning ---- */

bool Panel::shows(Window w)
{
    int n = launchers.size() + tasks.size();
    for (int i = 0; i < n; i++)
        if (item(i)->win == w)
            return true;
    return false;
}

/* the process behind a window, 0 if unknown */
long Panel::pidOf(Window w)
{
    std::vector<long> pid = property(w, "_NET_WM_PID", 1);
    return pid.empty() ? clientPid(display, w) : pid[0];
}

/* lower case class and instance names of a window. FLTK programs that set
 * none are all called "fltk", so those are named after their program. */
std::vector<std::string> Panel::classesOf(Window w)
{
    std::vector<std::string> names;
    XClassHint hint = { NULL, NULL };
    if (XGetClassHint(display, w, &hint))
    {
        if (hint.res_class) names.push_back(lower(hint.res_class));
        if (hint.res_name) names.push_back(lower(hint.res_name));
        if (hint.res_name) XFree(hint.res_name);
        if (hint.res_class) XFree(hint.res_class);
    }

    if (!names.empty() && std::count(names.begin(), names.end(), "fltk") == (long)names.size())
    {
        names.clear();
        long pid = pidOf(w);
        std::string program = pid ? processName(pid) : "";
        if (!program.empty())
            names.push_back(program);
    }
    return names;
}

bool Panel::isPinned(const std::vector<std::string> &classes)
{
    for (size_t l = 0; l < launchers.size(); l++)
        if (!launchers[l].wmclass.empty() && std::find(classes.begin(), classes.end(),
                launchers[l].wmclass) != classes.end())
            return true;
    return false;
}

/* how to start the app behind a window; false if that cannot be known */
bool Panel::describe(Window w, Pin &pin)
{
    std::vector<std::string> classes = classesOf(w);
    if (classes.empty() || classes[0].empty() || isPinned(classes))
        return false;

    if (!findDesktopEntry(classes, pin))
    {
        long pid = pidOf(w);
        if (pid)
            pin.command = processCommand(pid);
        pin.title = classes[0];
    }
    pin.wmclass = classes[0];
    return !pin.command.empty() && !pin.title.empty();
}

void Panel::loadLaunchers()
{
    for (size_t i = 0; i < launchers.size(); i++) freeImage(launchers[i].icon);
    launchers.clear();

    std::vector<Pin> pins = readPins(opt.configFile);
    for (size_t i = 0; i < pins.size(); i++)
    {
        Item it = { 0, pins[i].title, pins[i].command, lower(pins[i].wmclass),
                loadIcon(pins[i].icon), false, 0, 0 };
        launchers.push_back(it);
    }
}

void Panel::pin(Window w)
{
    Pin entry;
    if (!describe(w, entry)) return;

    /* an icon file: from the desktop entry, the theme, or else the window's own */
    std::string icon = !entry.icon.empty() && entry.icon[0] == '/' ? entry.icon : themeIcon(entry.icon);
    if (icon.empty())
        icon = themeIcon(entry.wmclass);

    int index = taskIndex(w);
    if (icon.empty() && index >= 0 && item(index)->icon
            && entry.wmclass.find('/') == std::string::npos)
    {
        const char *home = getenv("HOME");
        std::string dir = std::string(home ? home : ".") + "/.wbar-icons";
        mkdir(dir.c_str(), 0755);
        std::string path = dir + "/" + entry.wmclass + ".png";
        USE_IMAGE(item(index)->icon);
        imlib_image_set_format("png");
        imlib_save_image(path.c_str());
        if (access(path.c_str(), R_OK) == 0) icon = path;
    }
    if (icon.empty())
        icon = std::string(PIXMAPDIR) + "/" + PACKAGE_NAME + "/questionmark.png";
    entry.icon = icon;

    if (!addPin(opt.configFile, entry))
    {
        std::cout << _("Error save config in ") << opt.configFile << std::endl;
        return;
    }
    loadLaunchers();
    updateTasks();
    draw();
}

void Panel::unpin(int launcher)
{
    if (!removePin(opt.configFile, launcher))
    {
        std::cout << _("Error save config in ") << opt.configFile << std::endl;
        return;
    }
    loadLaunchers();
    updateTasks();
    draw();
}

/* ---- reordering ---- */

int Panel::taskIndex(Window w)
{
    for (size_t k = 0; k < tasks.size(); k++)
        if (tasks[k].win == w)
            return launchers.size() + k;
    return -1;
}

/* move the dragged task to the slot under the pointer */
void Panel::dragTo(int x)
{
    int from = taskIndex(dragWin);
    if (from < 0) return;
    from -= launchers.size();

    int to = from;
    while (to > 0 && x < tasks[to - 1].x + tasks[to - 1].w) to--;
    while (to + 1 < (int)tasks.size() && x >= tasks[to + 1].x) to++;
    if (to == from) return;

    Item moved = tasks[from];
    tasks.erase(tasks.begin() + from);
    tasks.insert(tasks.begin() + to, moved);
    layout();
    pressed = launchers.size() + to;
    draw();
}

void Panel::saveOrder()
{
    mergeOrder();
    long none = 0;
    XChangeProperty(display, root, atom("_WBAR_TASK_ORDER"), XA_WINDOW, 32, PropModeReplace,
            (unsigned char *)(order.empty() ? &none : &order[0]), order.size());
}

/* ---- right click menu ---- */

void Panel::addEntry(const char *text, Action action)
{
    Entry e = { text, action, 0, action == SEPARATE ? 9 : 30 };
    entries.push_back(e);
}

void Panel::openMenu(int index, int x)
{
    closeMenu();
    hideTip();
    if (!font) /* nothing to write a menu with: reload, as the dock does */
    {
        if (opt.reload) choose(RELOAD);
        return;
    }

    Item *it = item(index);
    bool launcher = it && index < (int)launchers.size();
    menuTarget = it ? it->win : 0;
    menuCommand = launcher ? it->command : "";
    menuLauncher = launcher ? index : -1;

    if (launcher)
    {
        addEntry(menuTarget ? _("Open new window") : _("Open"), OPEN);
        addEntry(_("Unpin from taskbar"), UNPIN);
    }
    else if (menuTarget)
    {
        Pin unused;
        if (describe(menuTarget, unused))
            addEntry(_("Pin to taskbar"), PIN);
    }

    if (menuTarget)
    {
        if (!entries.empty())
            addEntry("", SEPARATE);
        if (hasState(menuTarget, "_NET_WM_STATE_HIDDEN"))
            addEntry(_("Restore"), RESTORE);
        else
            addEntry(_("Minimize"), MINIMIZE);
        if (hasState(menuTarget, "_NET_WM_STATE_MAXIMIZED_VERT"))
            addEntry(_("Unmaximize"), UNMAXIMIZE);
        else
            addEntry(_("Maximize"), MAXIMIZE);
        addEntry("", SEPARATE);
        addEntry(_("Close window"), CLOSE);
    }
    else if (!it)
    {
        addEntry(_("Show desktop"), SHOW_DESKTOP);
        addEntry(_("Taskbar settings"), SETTINGS);
        addEntry("", SEPARATE);
        if (opt.reload)
            addEntry(_("Reload panel"), RELOAD);
        addEntry(_("Exit panel"), EXIT);
    }

    menuW = 170;
    menuH = 6;
    USE_FONT(font);
    for (size_t i = 0; i < entries.size(); i++)
    {
        int tw = 0, th = 0;
        if (!entries[i].text.empty())
            imlib_get_text_size(entries[i].text.c_str(), &tw, &th);
        menuW = std::max(menuW, tw + 40);
        entries[i].y = menuH;
        menuH += entries[i].h;
    }
    menuH += 6;
    menuHover = -1;
    menuPressed = false;

    menuX = std::max(4, std::min(panelX + x - menuW / 2, screenW - menuW - 4));
    menuY = opt.top ? height + 6 : DisplayHeight(display, screen) - height - menuH - 6;
    XMoveResizeWindow(display, menu, menuX, menuY, menuW, menuH);
    XMapRaised(display, menu);

    /* with the pointer grabbed, a click anywhere else closes the menu */
    XGrabPointer(display, menu, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
            GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    XGrabKeyboard(display, menu, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    drawMenu();
}

void Panel::drawMenu()
{
    if (entries.empty()) return;

    Canvas c;
    c.reset(menuW, menuH);
    int radius = composited ? 8 : 0;
    c.rect(0, 0, menuW, menuH, 0xff4a4a52U, radius);
    c.rect(1, 1, menuW - 2, menuH - 2, 0xf62b2b30U, radius ? radius - 1 : 0);

    for (size_t i = 0; i < entries.size(); i++)
    {
        const Entry &e = entries[i];
        if (e.action == SEPARATE)
        {
            c.rect(10, e.y + e.h / 2, menuW - 20, 1, 0x40ffffffU);
            continue;
        }
        if ((int)i == menuHover)
            c.rect(5, e.y + 1, menuW - 10, e.h - 2, 0x24ffffffU, 5);

        int tw = 0, th = 0;
        USE_FONT(font);
        imlib_get_text_size(e.text.c_str(), &tw, &th);
        drawText(c, font, e.text, 16, e.y + (e.h - th) / 2, 0xffffffffU);
    }
    present(menu, c, 0, 0, menuH, menuX, menuY);
}

void Panel::closeMenu()
{
    if (entries.empty()) return;

    entries.clear();
    menuTarget = 0;
    XUngrabPointer(display, CurrentTime);
    XUngrabKeyboard(display, CurrentTime);
    XUnmapWindow(display, menu);

    /* the pointer may have left the panel while the menu had it */
    Window r, child;
    int rx, ry, wx, wy;
    unsigned int mask;
    pointerInside = XQueryPointer(display, window, &r, &child, &rx, &ry, &wx, &wy, &mask)
            && wx >= 0 && wy >= 0 && wx < width && wy < visible;
    if (!pointerInside)
    {
        hover = -1;
        if (opt.autohide) hideAt = nowMs() + HIDE_DELAY_MS;
        draw();
    }
}

int Panel::entryAt(int x, int y)
{
    for (size_t i = 0; i < entries.size(); i++)
        if (entries[i].action != SEPARATE && x >= 0 && x < menuW
                && y >= entries[i].y && y < entries[i].y + entries[i].h)
            return i;
    return -1;
}

void Panel::choose(Action action)
{
    Window w = menuTarget;
    std::string command = menuCommand;
    int launcher = menuLauncher;
    closeMenu();

    switch (action)
    {
    case OPEN: spawn(command); break;
    case PIN: pin(w); break;
    case UNPIN: unpin(launcher); break;
    case RESTORE: activate(w); break;
    case MINIMIZE: XIconifyWindow(display, w, screen); break;
    case MAXIMIZE:
    case UNMAXIMIZE:
        if (action == MAXIMIZE) activate(w);
        request(w, "_NET_WM_STATE", action == MAXIMIZE ? 1 : 0,
                atom("_NET_WM_STATE_MAXIMIZED_VERT"), atom("_NET_WM_STATE_MAXIMIZED_HORZ"));
        break;
    case CLOSE: request(w, "_NET_CLOSE_WINDOW", CurrentTime, 2); break;
    case SHOW_DESKTOP:
    {
        std::vector<long> shown = property(root, "_NET_SHOWING_DESKTOP", 1);
        request(root, "_NET_SHOWING_DESKTOP", shown.empty() || !shown[0] ? 1 : 0);
        break;
    }
    case SETTINGS:
        spawn("command -v system-text-editor >/dev/null && exec system-text-editor \"$0\"; "
              "exec xdg-open \"$0\"", opt.configFile);
        break;
    case RELOAD:
        saveOrder();
        if (tray) tray->release(); /* they dock again with the new panel */
        XSync(display, False);
        execvp(restartArgv[0], restartArgv);
        std::cout << _("Error run program: ") << restartArgv[0] << std::endl;
        break;
    case EXIT: quit = true; break;
    case SEPARATE: break;
    }
}

/* while open, the menu receives all pointer and keyboard input */
void Panel::handleMenu(XEvent &ev)
{
    switch (ev.type)
    {
    case MotionNotify:
    {
        int over = entryAt(ev.xmotion.x, ev.xmotion.y);
        if (over != menuHover)
        {
            menuHover = over;
            drawMenu();
        }
        break;
    }
    case ButtonPress:
        if (ev.xbutton.x < 0 || ev.xbutton.y < 0 || ev.xbutton.x >= menuW || ev.xbutton.y >= menuH)
            closeMenu();
        else
            menuPressed = true;
        break;

    case ButtonRelease:
    {
        /* the release of the click that opened the menu is not a choice */
        int over = entryAt(ev.xbutton.x, ev.xbutton.y);
        if (menuPressed && over >= 0)
            choose(entries[over].action);
        break;
    }
    case KeyPress:
        if (XLookupKeysym(&ev.xkey, 0) == XK_Escape)
            closeMenu();
        break;
    }
}

/* ---- events ---- */

void Panel::handle(XEvent &ev)
{
    if (!entries.empty() && ev.xany.window == menu)
    {
        if (ev.type == Expose)
            drawMenu();
        else
            handleMenu(ev);
        return;
    }

    bool changed = false, redraw = false;
    if (tray && tray->handle(ev, changed, redraw))
    {
        if (changed)
            layout();
        if (changed || redraw)
            draw();
        return;
    }

    switch (ev.type)
    {
    case Expose:
        if (ev.xexpose.window == window && ev.xexpose.count == 0) draw();
        break;

    case EnterNotify:
        pointerInside = true;
        wantShown = true;
        hideAt = 0;
        break;

    case LeaveNotify:
        /* NotifyInferior: only moved onto a tray icon */
        if (ev.xcrossing.mode != NotifyNormal || ev.xcrossing.detail == NotifyInferior
                || dragWin) break;
        pointerInside = false;
        hover = pressed = -1;
        hideTip();
        if (opt.autohide && entries.empty()) hideAt = nowMs() + HIDE_DELAY_MS;
        draw();
        break;

    case MotionNotify:
    {
        if (dragWin && (ev.xmotion.state & Button1Mask))
        {
            if (!dragging && abs(ev.xmotion.x - pressX) > 8)
            {
                dragging = true;
                hideTip();
                draw();
            }
            if (dragging)
            {
                dragTo(ev.xmotion.x);
                break;
            }
        }

        int over = itemAt(ev.xmotion.x);
        if (over != hover)
        {
            hover = over;
            draw();
            showTip();
        }
        break;
    }

    case ButtonPress:
        /* the wheel over the switcher steps through the desktops */
        if ((ev.xbutton.button == 4 || ev.xbutton.button == 5) && deskAt(ev.xbutton.x) >= 0)
            switchDesktop(desktop + (ev.xbutton.button == 4 ? -1 : 1));

        if (ev.xbutton.button == 1)
        {
            pressedDesk = deskAt(ev.xbutton.x);
            pressed = itemAt(ev.xbutton.x);
            Item *it = item(pressed);
            dragWin = it && pressed >= (int)launchers.size() ? it->win : 0;
            pressX = ev.xbutton.x;
            dragging = false;
            hideTip();
            draw();
        }
        break;

    case ButtonRelease:
    {
        if (ev.xbutton.button == 3)
        {
            if (!dragWin)
                openMenu(itemAt(ev.xbutton.x), ev.xbutton.x);
            break;
        }

        int index = itemAt(ev.xbutton.x);
        if (ev.xbutton.button == 1 && dragging)
        {
            dragWin = 0;
            dragging = false;
            pressed = -1;
            saveOrder();

            /* dropped away from the panel: resume autohide */
            if (ev.xbutton.y < 0 || ev.xbutton.y >= height)
            {
                pointerInside = false;
                hover = -1;
                if (opt.autohide) hideAt = nowMs() + HIDE_DELAY_MS;
            }
            draw();
            break;
        }

        if (ev.xbutton.button == 1 && pressedDesk >= 0)
        {
            if (deskAt(ev.xbutton.x) == pressedDesk
                    && ev.xbutton.y >= 0 && ev.xbutton.y < height)
                switchDesktop(pressedDesk);
            pressedDesk = -1;
        }

        /* releasing elsewhere cancels the click */
        bool cancelled = ev.xbutton.button == 1 && pressed != -1
                && (index != pressed || ev.xbutton.y < 0 || ev.xbutton.y >= height);
        if (ev.xbutton.button == 1)
            dragWin = 0;
        pressed = -1;
        draw();
        if (!cancelled) click(index, ev.xbutton.button);
        break;
    }

    case ConfigureNotify: /* screen resolution changed */
        if (ev.xconfigure.window == root && ev.xconfigure.width != screenW)
        {
            closeMenu();
            setScreenWidth(ev.xconfigure.width);
            layout();
            updateStrut();
            place();
            draw();
        }
        break;

    case PropertyNotify:
    {
        Atom a = ev.xproperty.atom;
        if (ev.xproperty.window == root)
        {
            if (a == atom("_NET_CLIENT_LIST") || a == atom("_NET_ACTIVE_WINDOW")
                    || a == atom("_NET_CURRENT_DESKTOP")
                    || a == atom("_NET_NUMBER_OF_DESKTOPS"))
                updateTasks();
            else if (a != atom("_XROOTPMAP_ID"))
                break;
        }
        else
        {
            if (a == atom("_NET_WM_ICON"))
            {
                for (size_t k = 0; k < tasks.size(); k++)
                    if (tasks[k].win == ev.xproperty.window)
                    {
                        freeImage(tasks[k].icon);
                        tasks[k].icon = NULL;
                    }
            }
            else if (a != atom("_NET_WM_STATE") && a != atom("_NET_WM_NAME") && a != XA_WM_NAME
                    && a != atom("_NET_WM_WINDOW_TYPE")
                    && a != atom("_NET_WM_DESKTOP"))
                break;
            updateTasks();
        }
        draw();
        break;
    }
    }
}

void Panel::run()
{
    draw();

    while (!quit)
    {
        while (!quit && XPending(display))
        {
            XEvent ev;
            XNextEvent(display, &ev);
            handle(ev);
        }

        long long now = nowMs();
        if (hideAt && now >= hideAt)
        {
            hideAt = 0;
            if (!pointerInside) wantShown = false;
        }

        /* autohide animation */
        int target = wantShown ? height : HIDDEN_ROWS;
        if (visible != target)
        {
            int step = std::max(height / 8, 1);
            visible = visible < target ? std::min(visible + step, target)
                                       : std::max(visible - step, target);
            if (!wantShown) hideTip();
            place();
            draw();
        }
        else if (opt.clock && wantShown && clockShown != timeText("%H:%M"))
        {
            layout();
            draw();
        }
        XFlush(display);

        long wait = visible != target ? 15 : 1000;
        if (hideAt)
            wait = std::min(wait, std::max(1L, (long)(hideAt - now)));

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(ConnectionNumber(display), &fds);
        struct timeval tv = { wait / 1000, (wait % 1000) * 1000 };
        if (!XPending(display))
            select(ConnectionNumber(display) + 1, &fds, NULL, NULL, &tv);
    }
}
