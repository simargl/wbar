#ifndef _PANEL_H_
#define _PANEL_H_

#include <map>
#include <string>
#include <vector>
#include "Canvas.h"
#include "Config.h"
#include "Menu.h"
#include "Tray.h"
#include "Windows.h"

struct Options
{
    int iconSize, pad, spacing;
    int widthPercent;            /* of the screen, centered */
    unsigned long background;    /* 0xAARRGGBB */
    bool top, centered, taskbar, clock, autohide, reload, tray, desktops;
    std::string font;            /* "path/size" without .ttf */
    std::string configFile;

    Options() : iconSize(34), pad(7), spacing(4), widthPercent(60),
        background(0xe6202020UL), top(false), centered(false), taskbar(false), clock(false),
        autohide(false), reload(true), tray(false), desktops(false) {}
};

class Panel
{
public:
    Panel(const Options &opt, char **restartArgv);
    ~Panel();
    void run();

private:
    struct Launcher
    {
        Entry entry;
        Bitmap icon;
        Window win;          /* the window of a pinned app while it runs */
    };

    /* a button: a launcher, or a window's task */
    struct Item
    {
        int launcher;        /* -1 for a task */
        Window win;          /* 0 for an idle launcher */
        int x, w;

        Item() : launcher(-1), win(0), x(0), w(0) {}
        bool valid() const { return launcher >= 0 || win; }
        bool same(const Item &o) const
        {
            return valid() && launcher == o.launcher && (launcher >= 0 || win == o.win);
        }
    };

    Options opt;
    char **restartArgv;

    Painter painter;
    Display *display;
    Window root, window, tip;
    TextFont font, smallFont;
    Menu menu;
    Tray *tray;
    Canvas canvas;

    /* geometry */
    int width, height;           /* full size of the panel */
    int screenW, screenH;
    int panelX;
    int visible;                 /* rows on screen, less while hidden */
    int deskX, deskW, trayX, clockX, clockW;

    /* what is shown */
    std::vector<Launcher> launchers;
    std::map<Window, Client> clients;
    std::vector<long> order;     /* of the windows on all desktops */
    std::vector<Item> items;     /* launchers, then the tasks */
    Window active;
    int desktops, desktop;
    std::string clockText;
    bool stale, dirty;           /* items need rebuilding, panel redrawing */

    /* input */
    int hover;                   /* index into items, -1 for none */
    Item pressed;
    int pressedDesk, pressX;
    int pressedLauncher;         /* its place before it was dragged */
    bool dragging, pointerInside, wantShown, quit;
    long long hideAt;
    Item menuItem;

    /* Panel.cc: window, layout, events */
    void createWindow();
    void setGeometry();
    void updateStrut();
    void place();
    void placeTray();
    void layout();
    int itemAt(int x) const;
    int deskAt(int x) const;
    void handle(XEvent &ev);
    void propertyChanged(XPropertyEvent &ev);
    void motion(XMotionEvent &ev);
    void release(XButtonEvent &ev);
    void leave();

    /* Draw.cc */
    void draw();
    void drawItem(const Item &item, int index);
    void drawDesktops();
    void drawClock();
    void showTip();
    void hideTip();

    /* Tasks.cc: windows, launching and pinning */
    void loadLaunchers();
    void rebuild();
    void dragTo(int x);
    void saveOrder();
    void saveLaunchers();
    void request(Window w, const char *message, long a = 0, long b = 0, long c = 0);
    void activate(Window w);
    void click(const Item &item);
    void switchDesktop(int number);
    void spawn(const std::string &command, const std::string &argument = "");
    bool isPinned(const std::vector<std::string> &apps) const;
    bool describe(Window w, Entry &entry);
    void pin(Window w);
    void unpin(int launcher);
    void openMenu(int index, int x);
    void choose(int action);
};

#endif
