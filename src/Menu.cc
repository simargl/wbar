#include <algorithm>
#include <X11/keysym.h>
#include "Menu.h"

Menu::Menu(Painter &p, TextFont &f)
    : painter(p), font(f), win(None), open(false), pressed(false),
      x(0), y(0), w(0), h(0), hover(-1)
{
}

void Menu::create()
{
    win = painter.createWindow(1, 1, true);
    XSelectInput(painter.display, win, ExposureMask | KeyPressMask);
}

void Menu::destroy()
{
    if (win) XDestroyWindow(painter.display, win);
    win = None;
}

void Menu::add(const char *text, int action)
{
    Row row = { text, action, 0, 30 };
    rows.push_back(row);
}

void Menu::separator()
{
    if (rows.empty()) return;
    Row row = { "", NOTHING, 0, 9 };
    rows.push_back(row);
}

void Menu::show(int cx, int edge, bool below, int screenW)
{
    if (rows.empty()) return;

    w = 170;
    h = 6;
    for (size_t i = 0; i < rows.size(); i++)
    {
        int tw = 0, th = 0;
        font.size(rows[i].text, tw, th);
        w = std::max(w, tw + 40);
        rows[i].y = h;
        h += rows[i].h;
    }
    h += 6;
    x = std::max(4, std::min(cx - w / 2, screenW - w - 4));
    y = below ? edge : edge - h;
    hover = -1;
    pressed = false;
    open = true;

    Display *dpy = painter.display;
    XMoveResizeWindow(dpy, win, x, y, w, h);
    XMapRaised(dpy, win);

    /* with the pointer grabbed, a click anywhere else closes the menu */
    XGrabPointer(dpy, win, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
            GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    XGrabKeyboard(dpy, win, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    draw();
}

void Menu::close()
{
    rows.clear();
    if (!open) return;

    open = false;
    XUngrabPointer(painter.display, CurrentTime);
    XUngrabKeyboard(painter.display, CurrentTime);
    XUnmapWindow(painter.display, win);
}

int Menu::rowAt(int px, int py) const
{
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i].action != NOTHING && px >= 0 && px < w
                && py >= rows[i].y && py < rows[i].y + rows[i].h)
            return i;
    return -1;
}

void Menu::draw()
{
    Canvas c;
    c.reset(w, h);
    int radius = painter.composited ? 8 : 0;
    c.rect(0, 0, w, h, 0xff4a4a52U, radius);
    c.rect(1, 1, w - 2, h - 2, 0xf62b2b30U, radius ? radius - 1 : 0);

    for (size_t i = 0; i < rows.size(); i++)
    {
        const Row &row = rows[i];
        if (row.action == NOTHING)
        {
            c.rect(10, row.y + row.h / 2, w - 20, 1, 0x40ffffffU);
            continue;
        }
        if ((int)i == hover)
            c.rect(5, row.y + 1, w - 10, row.h - 2, 0x24ffffffU, 5);

        int tw = 0, th = 0;
        font.size(row.text, tw, th);
        font.draw(c, row.text, 16, row.y + (row.h - th) / 2, 0xffffffffU);
    }
    painter.present(win, c, 0, h, x, y);
}

int Menu::handle(XEvent &ev)
{
    if (!open) return NOTHING;

    switch (ev.type)
    {
    case Expose:
        draw();
        break;

    case MotionNotify:
    {
        int over = rowAt(ev.xmotion.x, ev.xmotion.y);
        if (over != hover)
        {
            hover = over;
            draw();
        }
        break;
    }
    case ButtonPress:
        if (ev.xbutton.x < 0 || ev.xbutton.y < 0 || ev.xbutton.x >= w || ev.xbutton.y >= h)
        {
            close();
            return CLOSED;
        }
        pressed = true;
        break;

    case ButtonRelease:
    {
        /* the release of the click that opened the menu is not a choice */
        int row = rowAt(ev.xbutton.x, ev.xbutton.y);
        if (pressed && row >= 0)
        {
            int action = rows[row].action;
            close();
            return action;
        }
        break;
    }
    case KeyPress:
        if (XLookupKeysym(&ev.xkey, 0) == XK_Escape)
        {
            close();
            return CLOSED;
        }
        break;
    }
    return NOTHING;
}
