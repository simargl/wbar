#ifndef _CONFIG_H_
#define _CONFIG_H_

#include <string>
#include <vector>

/* One entry of the config file: i:, c:, t: and, for apps pinned from the
 * taskbar, w: (the window class, used to recognize their windows).
 * The first entry holds the panel's options (c:) and font (t:), the others
 * are launchers. */
struct Entry
{
    std::string icon, command, title, wmclass;
};

/* ~/.wbar, made from the installed default on first use */
std::string userConfig();

std::vector<Entry> readConfig(const std::string &file);

/* append a launcher; remove launcher number index (0 is the first one) */
bool addLauncher(const std::string &file, const Entry &entry);
bool removeLauncher(const std::string &file, size_t index);
/* launcher number from goes to place to, those between shift by one */
bool moveLauncher(const std::string &file, size_t from, size_t to);

#endif
