#ifndef _OPTIONS_H_
#define _OPTIONS_H_

#include <string>

/* the panel's settings, from wbar.conf */
struct Options
{
    int iconSize, pad, spacing;
    int widthPercent;            /* of the screen, centered */
    unsigned long background;    /* 0xAARRGGBB */
    bool top, centered, taskbar, clock, autohide, reload, tray, notifier, desktops, group;
    std::string font;            /* "path/size" without .ttf */
    std::string configDir;

    Options() : iconSize(34), pad(7), spacing(4), widthPercent(50),
        background(0xe6202020UL), top(false), centered(false), taskbar(false), clock(false),
        autohide(false), reload(true), tray(false), notifier(true), desktops(false), group(true),
        font("/usr/share/fonts/TTF/Inter/Inter-Medium/10") {}

    std::string settingsFile() const { return configDir + "/wbar.conf"; }
    std::string launchersFile() const { return configDir + "/launchers"; }
    std::string iconsDir() const { return configDir + "/icons"; }
};

/* Read "key = value" lines over the defaults in opt. What can't be understood
 * is reported and skipped. False if the file can't be read. */
bool loadSettings(const std::string &file, Options &opt);

#endif
