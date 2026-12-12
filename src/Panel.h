#ifndef _PANEL_H_
#define _PANEL_H_

#include <map>
#include <set>
#include <string>
#include <vector>
#include "Canvas.h"
#include "Config.h"
#include "Menu.h"
#include "Options.h"
#include "Tray.h"
#include "Sni.h"
#include "Windows.h"

#define SNI_MENU 1000 /* menu actions from a program: SNI_MENU + entry */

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

    /* a button: a launcher, or the tasks of one application */
    struct Item
    {
        int launcher;        /* -1 for a task */
        Window win;          /* 0 for an idle launcher; else the one a click goes to */
        std::vector<Window> wins; /* all its windows */
        std::string key;     /* what makes a task the same button after a rebuild */
        int x, w;

        Item() : launcher(-1), win(0), x(0), w(0) {}
        bool valid() const { return launcher >= 0 || win; }
        bool same(const Item &o) const
        {
            return valid() && launcher == o.launcher && (launcher >= 0 || key == o.key);
        }
    };

    /* a window in the preview */
    struct Card
    {
        Window win;
        int x, y, w, h;
        std::string title;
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
    std::string notifierKey;       /* the program whose menu is open */
    MenuNode notifierTree;
    std::vector<int> notifierPath; /* the submenus entered */
    int notifierX;                 /* where its icon was */
    long long announceAt; /* the tray tells programs again, in case they were not ready */
    int announced;
    Item menuItem;

    /* windows asking for attention, and which window was used last */
    std::set<Window> attention, acked;
    bool flashing, wasFlashing;
    int flashPhase;
    long long flashEnd;
    std::map<Window, long> used;
    long usedCounter;

    /* the tooltip, or the preview of a button's windows */
    Item tipItem;
    bool tipOpen, previewOpen;
    long long tipAt, tipHideAt;  /* when to show it, when to take it away */
    std::vector<Card> cards;
    int cardHover, tipX, tipY, tipW, tipH;
    bool closeHover;             /* the pointer is on the x of the hovered card */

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
    void notifierClick(XButtonEvent &ev, int icon);
    void pollNotifier();
    void showNotifierMenu();
    void notifierChoose(int n);
    void leave();
    void handleTip(XEvent &ev);
    void scheduleTip();
    int cardAt(int x, int y) const;
    bool onClose(int card, int x, int y) const;

    /* Draw.cc */
    void draw();
    void drawItem(const Item &item, int index);
    void drawDesktops();
    void drawClock();
    void loadFonts(const std::string &path, int pt);
    void showTip(bool fresh = true);
    void drawPreview();
    void hideTip();

    /* Tasks.cc: windows, launching and pinning */
    void loadLaunchers();
    void rebuild();
    Window representative(const std::vector<Window> &wins) const;
    bool needsAttention(const Item &item) const;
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
    void openWindowMenu(Window w, int screenX);
    void addWindowActions(Window w);
    void choose(int action);
};

#endif
