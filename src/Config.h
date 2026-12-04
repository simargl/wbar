#ifndef _CONFIG_H_
#define _CONFIG_H_

#include <string>
#include <vector>

/* One pinned app in the launchers file: i:, c:, t: and, for apps pinned from
 * the taskbar, w: (the window class, used to recognize their windows). */
struct Entry
{
    std::string icon, command, title, wmclass;
};

/* the settings folder: $XDG_CONFIG_HOME/wbar, or ~/.config/wbar */
std::string configDir();

/* make the folder, and fill in files which are missing from the installed defaults */
void prepareConfig(const std::string &dir);

std::vector<Entry> readConfig(const std::string &file);

/* append a launcher; remove launcher number index (0 is the first one) */
bool addLauncher(const std::string &file, const Entry &entry);
bool removeLauncher(const std::string &file, size_t index);
/* launcher number from goes to place to, those between shift by one */
bool moveLauncher(const std::string &file, size_t from, size_t to);

#endif
