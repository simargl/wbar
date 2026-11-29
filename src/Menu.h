#ifndef _MENU_H_
#define _MENU_H_

#include <string>
#include <vector>
#include "Canvas.h"

/* a popup menu which holds the pointer and keyboard while open */
class Menu
{
public:
    enum { NOTHING = -1, CLOSED = -2 };

    Menu(Painter &painter, TextFont &font);

    void create();
    void destroy();
    Window window() const { return win; }
    bool isOpen() const { return open; }

    /* build with add() and separator(), then show() */
    void add(const char *text, int action);
    void separator();
    /* centered at x, with its lower or upper edge at y */
    void show(int x, int y, bool below, int screenW);
    void close();

    /* an event of window(): the chosen action, CLOSED or NOTHING */
    int handle(XEvent &ev);

private:
    struct Row
    {
        std::string text;
        int action; /* NOTHING for a separator */
        int y, h;
    };

    Painter &painter;
    TextFont &font;
    Window win;
    std::vector<Row> rows;
    bool open, pressed;
    int x, y, w, h, hover;

    int rowAt(int px, int py) const;
    void draw();
};

#endif
