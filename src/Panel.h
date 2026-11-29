#ifndef _PANEL_H_
#define _PANEL_H_

#include <map>
#include <string>
#include <vector>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "Pins.h"
#include "ImgWrap.h"
#include "Tray.h"

struct PanelOptions
{
    int iconSize, pad, spacing;
    int widthPercent;            /* of the screen, centered */
    float zoom;                  /* hover zoom, 1.0 = none */
    unsigned long background;    /* 0xAARRGGBB */
    bool top, taskbar, clock, autohide, reload, tray, desktops;
    std::string font;            /* "path/size" without .ttf */
    std::string configFile;      /* opened by "Taskbar settings" */

    PanelOptions() : iconSize(36), pad(8), spacing(6), widthPercent(100), zoom(1.0f),
        background(0xb41e1e24UL), top(false), taskbar(false), clock(false),
        autohide(false), reload(true), tray(false), desktops(false) {}
};

/* ARGB pixel buffer with premultiplied alpha */
struct Canvas
{
    int w, h;
    std::vector<unsigned int> px;

    void reset(int width, int height);
    void blend(int x, int y, unsigned int argb, int coverage = 255);
    void rect(int x, int y, int rw, int rh, unsigned int argb, int radius = 0);
};

class Panel
{
public:
    Panel(const PanelOptions &opt, char **restartArgv);
    ~Panel();
    void run();

private:
    struct Item
    {
        Window win;              /* 0 for a launcher */
        std::string label, command;
        std::string wmclass;     /* of a pinned app, to find its window */
        Imlib_Image icon;
        bool minimized;
        int x, w;
    };

    PanelOptions opt;
    char **restartArgv;

    Display *display;
    int screen, depth;
    Window root, window, tip, menu;
    Visual *visual;
    Colormap colormap;
    GC gc;

    int width, height;           /* full size of the panel */
    int screenW, panelX;         /* screen width, left edge of the panel */
    int visible;                 /* rows on screen, less while hidden */
    bool wantShown, pointerInside;
    long long hideAt;

    std::vector<Item> launchers, tasks;
    int hover, pressed;          /* index over launchers then tasks */
    int clockX, clockW, separatorX;
    std::vector<long> order;     /* of the windows on all desktops */
    int desktops, desktop;       /* how many there are, the current one */
    int deskX, deskW;            /* the desktop switcher */
    int pressedDesk;
    int deskAt(int x) const;
    void switchDesktop(int number);
    void drawDesktops();
    bool onDesktop(Window w);
    void mergeOrder();
    Window active;
    std::string clockShown;
    bool composited;
    Canvas canvas;
    Tray *tray;
    int trayX, trayY, trayH;
    void placeTray();
    Imlib_Font font, smallFont;

    /* dragging a task to a new place */
    Window dragWin;
    int pressX;
    bool dragging, quit;

    enum Action { SEPARATE, OPEN, RESTORE, MINIMIZE, MAXIMIZE, UNMAXIMIZE,
        CLOSE, PIN, UNPIN, SETTINGS, SHOW_DESKTOP, RELOAD, EXIT };
    struct Entry
    {
        std::string text;
        Action action;
        int y, h;
    };
    std::vector<Entry> entries;  /* empty while the menu is closed */
    Window menuTarget;           /* task the menu belongs to */
    std::string menuCommand;     /* the launcher's command */
    int menuX, menuY, menuW, menuH;
    int menuLauncher;            /* its index, -1 if not a launcher */
    int menuHover;
    bool menuPressed;

    void addEntry(const char *text, Action action);
    void openMenu(int index, int x);
    void drawMenu();
    void closeMenu();
    int entryAt(int x, int y);
    void choose(Action action);
    void handleMenu(XEvent &ev);

    int taskIndex(Window w);
    bool shows(Window w);
    long pidOf(Window w);
    std::vector<std::string> classesOf(Window w);
    bool isPinned(const std::vector<std::string> &classes);
    bool describe(Window w, Pin &pin);
    void loadLaunchers();
    void pin(Window w);
    void unpin(int launcher);
    void dragTo(int x);
    void saveOrder();
    void spawn(const std::string &command, const std::string &argument = "");
    void request(Window w, const char *message, long a = 0, long b = 0, long c = 0);
    void activate(Window w);

    Atom atom(const char *name);
    std::vector<long> property(Window w, const char *name, long max = 1024);
    std::string title(Window w);
    bool hasState(Window w, const char *state);
    bool wantsTask(Window w);

    Imlib_Image fit(Imlib_Image img);
    Imlib_Image loadIcon(const std::string &path);
    Imlib_Image windowIcon(Window w);
    std::string themeIcon(const std::string &name);

    void createWindow();
    void setScreenWidth(int w);
    void updateStrut();
    void updateTasks();
    void layout();
    Item *item(int index);
    int itemAt(int x);

    void draw();
    void drawItem(Item &it, int index);
    void drawText(Canvas &c, Imlib_Font f, const std::string &s, int x, int y, unsigned int argb);
    void present(Window w, Canvas &c, int sx, int sy, int rows, int screenX, int screenY);
    void showTip();
    void hideTip();

    void place();
    void click(int index, int button);
    void toggle(Window w);
    void handle(XEvent &ev);
};

#endif
