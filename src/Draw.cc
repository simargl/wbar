/* what the panel and its tooltip look like */
#include <algorithm>
#include <stdio.h>
#include <time.h>
#include "Panel.h"
#include "Layout.h"
#include "Thumb.h"

#define ACCENT 0xff4cc2ffU   /* of Windows 11, dark */
#define ATTENTION 0xffffb340U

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
    bool asking = needsAttention(it);

    /* a window asking for attention: orange, pulsing for the first seconds */
    if (asking)
    {
        unsigned int a = flashing ? (flashPhase ? 0x66 : 0x28) : 0x40;
        canvas.rect(it.x, boxY, it.w, boxH, a << 24 | (ATTENTION & 0xffffffU), 4);
    }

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
                asking ? ATTENTION : focused ? ACCENT : 0xff9a9a9aU, 1);
    }

    /* several windows: edges of the stack at the right */
    if (it.wins.size() > 1)
    {
        canvas.rect(it.x + it.w - 4, boxY + 10, 1, boxH - 20, 0x50ffffffU);
        canvas.rect(it.x + it.w - 6, boxY + 12, 1, boxH - 24, 0x30ffffffU);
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

/* the start of a text which fits maxW, with "..." if it was cut; a UTF-8
 * character is never split */
static std::string fit(TextFont &font, const std::string &label, int maxW)
{
    int tw = 0, th = 0;
    font.size(label, tw, th);
    if (tw <= maxW) return label;

    std::vector<size_t> ends; /* where characters start */
    for (size_t n = 0; n < label.size(); n++)
        if ((label[n] & 0xc0) != 0x80)
            ends.push_back(n);

    size_t low = 0, high = ends.empty() ? 0 : ends.size() - 1;
    while (low < high)
    {
        size_t middle = (low + high + 1) / 2;
        font.size(label.substr(0, ends[middle]) + "...", tw, th);
        if (tw <= maxW)
            low = middle;
        else
            high = middle - 1;
    }
    return label.substr(0, ends.empty() ? 0 : ends[low]) + "...";
}

/* a tooltip for an idle launcher; for windows, a preview of them. fresh:
 * take new pictures of the windows. */
void Panel::showTip(bool fresh)
{
    int at = -1;
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].same(tipItem))
            at = i;
    if (at < 0 || !font.loaded() || visible < height)
    {
        hideTip();
        return;
    }
    const Item &it = items[at];

    if (it.wins.empty())
    {
        std::string text = fit(font, launchers[it.launcher].entry.title, 360);
        if (text.empty())
        {
            hideTip();
            return;
        }
        int tw = 0, th = 0;
        font.size(text, tw, th);

        Canvas c;
        c.reset(tw + 16, th + 8);
        c.rect(0, 0, c.w, c.h, 0xf62c2c2cU, painter.composited ? 4 : 0);
        font.draw(c, text, 8, 4, 0xffffffffU);

        tipW = c.w;
        tipH = c.h;
        tipX = std::max(0, std::min(panelX + it.x + it.w / 2 - c.w / 2, screenW - c.w));
        tipY = opt.top ? height + 6 : screenH - height - c.h - 6;
        previewOpen = false;
        cards.clear();
        XMoveResizeWindow(display, tip, tipX, tipY, c.w, c.h);
        XMapRaised(display, tip);
        painter.present(tip, c, 0, c.h, tipX, tipY);
        tipOpen = true;
        return;
    }

    /* the windows in a grid, as many columns as fit the screen */
    int n = it.wins.size();
    int cols = std::max(1, std::min(n, (screenW - 2 * CARD_GAP + CARD_GAP) / (CARD_W + CARD_GAP)));
    int rows = std::min((n + cols - 1) / cols, 3);
    n = std::min(n, cols * rows);

    /* pictures are taken of the screen without the preview on it */
    if (fresh && previewOpen && !painter.composited)
    {
        XUnmapWindow(display, tip);
        XSync(display, False);
    }

    cards.clear();
    for (int i = 0; i < n; i++)
    {
        Card k;
        k.win = it.wins[i];
        k.x = CARD_GAP + (i % cols) * (CARD_W + CARD_GAP);
        k.y = CARD_GAP + (i / cols) * (CARD_H + CARD_GAP);
        k.w = CARD_W;
        k.h = CARD_H;
        Client &client = clients[k.win];
        k.title = fit(font, client.title.empty() ? "(untitled)" : client.title,
                CARD_W - 16 - CARD_HEAD - CLOSE_SIZE);
        if (fresh)
        {
            Bitmap picture;
            if (captureWindow(display, k.win, root, k.win == active, THUMB_W, THUMB_H, picture))
                client.thumb = picture;
        }
        cards.push_back(k);
    }

    tipW = cols * CARD_W + (cols - 1) * CARD_GAP + 2 * CARD_GAP;
    tipH = rows * CARD_H + (rows - 1) * CARD_GAP + 2 * CARD_GAP;
    tipX = std::max(0, std::min(panelX + it.x + it.w / 2 - tipW / 2, screenW - tipW));
    tipY = opt.top ? height + 6 : screenH - height - tipH - 6;
    if (cardHover >= (int)cards.size()) cardHover = -1;

    XMoveResizeWindow(display, tip, tipX, tipY, tipW, tipH);
    XMapRaised(display, tip);
    tipOpen = previewOpen = true;
    drawPreview();
}

void Panel::drawPreview()
{
    Canvas c;
    c.reset(tipW, tipH);
    c.rect(0, 0, tipW, tipH, 0xf62c2c2cU, painter.composited ? 8 : 0);

    for (size_t i = 0; i < cards.size(); i++)
    {
        const Card &k = cards[i];
        std::map<Window, Client>::iterator found = clients.find(k.win);
        if (found == clients.end()) continue;
        const Client &client = found->second;

        c.rect(k.x, k.y, k.w, k.h, (int)i == cardHover ? 0x26ffffffU
                : k.win == active ? 0x14ffffffU : 0x0affffffU, 6);
        if (!client.icon.empty())
            c.image(client.icon, k.x + 8, k.y + 6, 16, 16, 255);
        font.draw(c, k.title, k.x + 8 + CARD_HEAD, k.y + 5, 0xffffffffU);

        /* the x to close the window, on the hovered card only */
        if ((int)i == cardHover)
        {
            int cx = k.x + k.w - CLOSE_SIZE - 4, cy = k.y + 4;
            if (closeHover)
                c.rect(cx, cy, CLOSE_SIZE, CLOSE_SIZE, 0xffc42b1cU, 4);
            for (int d = 0; d < 9; d++)
            {
                c.rect(cx + 7 + d, cy + 7 + d, 1, 1, 0xffffffffU, 0);
                c.rect(cx + 15 - d, cy + 7 + d, 1, 1, 0xffffffffU, 0);
            }
        }

        /* the picture, centered; the icon if there is none */
        int bx = k.x + 8, by = k.y + 8 + CARD_HEAD;
        c.rect(bx, by, THUMB_W, THUMB_H, 0x40000000U, 4);
        if (!client.thumb.empty())
            c.image(client.thumb, bx + (THUMB_W - client.thumb.w) / 2,
                    by + (THUMB_H - client.thumb.h) / 2, client.thumb.w, client.thumb.h, 255);
        else if (!client.icon.empty())
            c.image(client.icon, bx + (THUMB_W - 32) / 2, by + (THUMB_H - 32) / 2, 32, 32, 255);
    }
    painter.present(tip, c, 0, tipH, tipX, tipY);
}

int Panel::cardAt(int x, int y) const
{
    for (size_t i = 0; i < cards.size(); i++)
        if (x >= cards[i].x && x < cards[i].x + cards[i].w && y >= cards[i].y
                && y < cards[i].y + cards[i].h)
            return i;
    return -1;
}

bool Panel::onClose(int card, int x, int y) const
{
    if (card < 0 || card >= (int)cards.size()) return false;
    const Card &k = cards[card];
    return x >= k.x + k.w - CLOSE_SIZE - 4 && x < k.x + k.w - 4 && y >= k.y + 4
            && y < k.y + 4 + CLOSE_SIZE;
}

void Panel::hideTip()
{
    XUnmapWindow(display, tip);
    tipOpen = previewOpen = false;
    tipAt = tipHideAt = 0;
    cardHover = -1;
    closeHover = false;
    cards.clear();
}
