#ifndef _APPS_H_
#define _APPS_H_

/* what can be learned about installed and running programs, for pinning */
#include <string>
#include <vector>
#include "Config.h"

std::string lower(std::string text);

/* fill command, title and icon name from the .desktop file of a window class */
bool findDesktopEntry(const std::vector<std::string> &classes, Entry &entry);
/* the command line of a running process, quoted for the shell */
std::string processCommand(long pid);
/* the program a process runs, or the script of an interpreter; lower case */
std::string processName(long pid);

#endif
