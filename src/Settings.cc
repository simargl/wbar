/* wbar.conf: one "key = value" per line, # starts a comment */
#include <ctype.h>
#include <fstream>
#include <iostream>
#include <stdlib.h>
#include "Options.h"

static std::string trim(const std::string &s)
{
    size_t from = s.find_first_not_of(" \t\r"), to = s.find_last_not_of(" \t\r");
    return from == std::string::npos ? "" : s.substr(from, to - from + 1);
}

static std::string lowered(std::string s)
{
    for (size_t i = 0; i < s.size(); i++)
        s[i] = tolower((unsigned char)s[i]);
    return s;
}

static bool toBool(const std::string &v, bool &out)
{
    std::string s = lowered(v);
    if (s == "yes" || s == "true" || s == "on" || s == "1")
        out = true;
    else if (s == "no" || s == "false" || s == "off" || s == "0")
        out = false;
    else
        return false;
    return true;
}

static bool toInt(const std::string &v, int &out)
{
    char *end = NULL;
    long n = strtol(v.c_str(), &end, 10);
    if (v.empty() || *end) return false;
    out = (int)n;
    return true;
}

bool loadSettings(const std::string &file, Options &opt)
{
    std::ifstream in(file.c_str());
    if (!in.is_open()) return false;

    std::string line;
    for (int n = 1; std::getline(in, line); n++)
    {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        line = trim(line);
        if (line.empty()) continue;

        size_t equals = line.find('=');
        std::string key = lowered(trim(line.substr(0, equals)));
        std::string value = equals == std::string::npos ? "" : trim(line.substr(equals + 1));
        bool ok = equals != std::string::npos && !value.empty();
        std::string problem = "needs a value, as in key = value";

        if (ok)
        {
            problem = "has a value that isn't understood: " + value;
            int number = 0;
            bool *flag = key == "taskbar" ? &opt.taskbar
                : key == "group_windows" ? &opt.group
                : key == "desktops" ? &opt.desktops
                : key == "tray" ? &opt.tray
                : key == "notifier" ? &opt.notifier
                : key == "clock" ? &opt.clock
                : key == "autohide" ? &opt.autohide
                : key == "reload_menu" ? &opt.reload : NULL;
            int *integer = key == "width" ? &opt.widthPercent
                : key == "icon_size" ? &opt.iconSize
                : key == "padding" ? &opt.pad
                : key == "spacing" ? &opt.spacing : NULL;

            if (flag)
                ok = toBool(value, *flag);
            else if (integer)
            {
                ok = toInt(value, number);
                if (ok) *integer = number;
            }
            else if (key == "position")
            {
                ok = value == "top" || value == "bottom";
                if (ok) opt.top = value == "top";
            }
            else if (key == "align")
            {
                ok = value == "left" || value == "center";
                if (ok) opt.centered = value == "center";
            }
            else if (key == "background")
            {
                char *end = NULL;
                unsigned long color = strtoul(value.c_str(), &end, 16); /* 0x is allowed */
                ok = !*end;
                if (ok) opt.background = color;
            }
            else if (key == "font")
                opt.font = value;
            else
            {
                ok = false;
                problem = "is not a setting";
            }
        }
        if (!ok)
            std::cout << file << ":" << n << ": '" << key << "' " << problem << std::endl;
    }
    return true;
}
