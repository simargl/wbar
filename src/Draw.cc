/* what the panel and its tooltip look like */
#include <algorithm>
#include <stdio.h>
#include <time.h>
#include "Panel.h"
#include "Layout.h"

#define ACCENT 0xff4cc2ffU   /* of Windows 11, dark */

static std::string timeText(const char *format)
{
    char text[64] = "";
    time_t now = time(NULL);
    strftime(text, sizeof(text), format, localtime(&now));
    return text;
}

void Panel::drawItem(const Item &it, int index)
{
    const Client *client = NULL;
    std::map<Window, Client>::iterator found = clients.find(it.win);
    if (found != clients.end()) client = &found->second;

    bool minimized = client && client->minimized;
    bool focused = it.win && it.win == active && !minimized;
    int boxY = 4, boxH = height - 8;
    bool held = pressed.same(it);

    /* a faint plate with a lighter top edge: under the pointer and for the
     * active window */
    unsigned int plate = 0;
    if (held)
        plate = dragging ? 0x24ffffffU : 0x0affffffU;
    else if (index == hover)
        plate = focused ? 0x14ffffffU : 0x0fffffffU;
    else if (focused)
        plate = 0x19ffffffU;
    if (plate)
    {
        canvas.rect(it.x, boxY, it.w, boxH, plate, 4);
        canvas.rect(it.x + 3, boxY, it.w - 6, 1, 0x0cffffffU);
    }

    const Bitmap &icon = it.launcher >= 0 ? launchers[it.launcher].icon : found->second.icon;

    if (!icon.empty())
    {
        /* icons already have the right size; only crowding rescales */
        int side = std::min(opt.iconSize, std::max(it.w - 2, 1));
        if (held && !dragging)
            side = std::max(side - side / 6, 1); /* pushed in */
        int big = std::max(icon.w, icon.h);
        int w = std::max(1, icon.w * side / big), h = std::max(1, icon.h * side / big);
        canvas.image(icon, it.x + (it.w - w) / 2, (height - h) / 2, w, h, 255);
    }
    else
    {
        const std::string &label = it.launcher >= 0 ? launchers[it.launcher].entry.title
                : found->second.title;
        font.draw(canvas, label.substr(0, 1), it.x + it.w / 2 - 4, height / 2 - 8, 0xffffffffU);
    }

    /* running window: a small pill at the screen edge, wide and colored if active */
    if (it.win)
    {
        int len = std::min(focused ? 16 : 6, it.w);
        canvas.rect(it.x + (it.w - len) / 2, opt.top ? 1 : height - 4, len, 3,
                focused ? ACCENT : 0xff9a9a9aU, 1);
    }
}

/* numbered buttons, the current desktop in the accent color */
void Panel::drawDesktops()
{
    if (!deskW) return;

    int side = std::min(DESK_CELL, height - 8), y = (height - side) / 2;
    TextFont &f = smallFont.loaded() ? smallFont : font;

    for (int i = 0; i < desktops; i++)
    {
        int x = deskX + DESK_MARGIN + i * (DESK_CELL + DESK_GAP);
        canvas.rect(x, y, DESK_CELL, side, i == desktop ? 0x30ffffffU : 0x0fffffffU, 4);
        if (i == desktop)
            canvas.rect(x + (DESK_CELL - 10) / 2, y + side - 3, 10, 2, ACCENT, 1);

        char number[16];
        snprintf(number, sizeof(number), "%d", i + 1);
        int tw = 0, th = 0;
        f.size(number, tw, th);
        f.draw(canvas, number, x + (DESK_CELL - tw) / 2, y + (side - th) / 2, 0xffffffffU);
    }
}

void Panel::drawClock()
{
    clockText = timeText("%H:%M");
    if (!clockW) return;

    std::string day = timeText("%a %d %b");
    TextFont &second = smallFont.loaded() ? smallFont : font;
    int tw = 0, th = 0, dw = 0, dh = 0;
    font.size(clockText, tw, th);
    second.size(day, dw, dh);

    int y = (height - th - dh) / 2;
    font.draw(canvas, clockText, clockX + (clockW - tw) / 2, y, 0xffffffffU);
    second.draw(canvas, day, clockX + (clockW - dw) / 2, y + th, 0xc0ffffffU);
}

void Panel::draw()
{
    dirty = false;
    painter.checkCompositor();
    canvas.reset(width, height);

    bool hidden = opt.autohide && visible <= HIDDEN_ROWS;
    if (!hidden)
    {
        /* a panel narrower than the screen gets rounded free corners: the
         * rectangle runs past the screen edge, which squares off that side */
        int radius = width < screenW ? 8 : 0;
        canvas.rect(0, opt.top ? -radius : 0, width, height + radius, opt.background, radius);
        canvas.rect(radius, opt.top ? height - 1 : 0, width - 2 * radius, 1, 0x18ffffffU);

        for (size_t i = 0; i < items.size(); i++)
            drawItem(items[i], i);
        drawDesktops();
        if (tray)
            tray->paint(canvas);
        drawClock();
    }

    /* sliding: a bottom panel shows its upper rows, a top one its lower rows */
    painter.present(window, canvas, opt.top ? height - visible : 0, visible,
            panelX, opt.top ? 0 : screenH - visible, true);
}

void Panel::showTip()
{
    std::string label;
    if (hover >= 0 && items[hover].launcher >= 0)
        label = launchers[items[hover].launcher].entry.title;
    else if (hover >= 0 && clients.count(items[hover].win))
        label = clients[items[hover].win].title;

    if (!font.loaded() || label.empty() || visible < height)
    {
        hideTip();
        return;
    }

    std::string text = label;
    int tw = 0, th = 0;
    font.size(text, tw, th);

    /* shorten long window titles without cutting a UTF-8 character: look for
     * the longest start that still fits */
    if (tw > 360)
    {
        std::vector<size_t> ends; /* where characters start */
        for (size_t n = 0; n < label.size(); n++)
            if ((label[n] & 0xc0) != 0x80)
                ends.push_back(n);

        size_t low = 0, high = ends.empty() ? 0 : ends.size() - 1;
        while (low < high)
        {
            size_t middle = (low + high + 1) / 2;
            font.size(label.substr(0, ends[middle]) + "...", tw, th);
            if (tw <= 360)
                low = middle;
            else
                high = middle - 1;
        }
        text = label.substr(0, ends.empty() ? 0 : ends[low]) + "...";
        font.size(text, tw, th);
    }

    Canvas c;
    c.reset(tw + 16, th + 8);
    c.rect(0, 0, c.w, c.h, 0xf62c2c2cU, painter.composited ? 4 : 0);
    font.draw(c, text, 8, 4, 0xffffffffU);

    const Item &it = items[hover];
    int x = std::max(0, std::min(panelX + it.x + it.w / 2 - c.w / 2, screenW - c.w));
    int y = opt.top ? height + 6 : screenH - height - c.h - 6;
    XMoveResizeWindow(display, tip, x, y, c.w, c.h);
    XMapRaised(display, tip);
    painter.present(tip, c, 0, c.h, x, y);
}

void Panel::hideTip()
{
    XUnmapWindow(display, tip);
}
