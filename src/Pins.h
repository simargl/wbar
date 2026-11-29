#ifndef _PINS_H_
#define _PINS_H_

#include <string>
#include <vector>

/* Launchers as stored in the config file: i:, c:, t: and, for apps pinned
 * from the taskbar, w: (the window class, used to recognize their windows) */
struct Pin
{
    std::string icon, command, title, wmclass;
};

/* the entries after the first one, which configures the bar */
std::vector<Pin> readPins(const std::string &file);
bool addPin(const std::string &file, const Pin &pin);
bool removePin(const std::string &file, size_t index);

/* fill command, title and icon name from the .desktop file of a window class */
bool findDesktopEntry(const std::vector<std::string> &classes, Pin &pin);
/* the command line of a running process, quoted for the shell */
std::string processCommand(long pid);
/* the program a process runs, or the script of an interpreter; lower case */
std::string processName(long pid);
std::string lower(std::string text);

#endif
