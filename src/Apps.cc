#include <ctype.h>
#include <dirent.h>
#include <fstream>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "Apps.h"

std::string lower(std::string text)
{
    for (size_t i = 0; i < text.size(); i++)
        text[i] = tolower((unsigned char)text[i]);
    return text;
}

static std::vector<std::string> readLines(const std::string &file)
{
    std::vector<std::string> lines;
    std::ifstream in(file.c_str());
    std::string line;
    while (std::getline(in, line))
        lines.push_back(line);
    return lines;
}

/* drop the %f, %U... placeholders of an Exec line */
static std::string cleanExec(const std::string &exec)
{
    std::string out;
    for (size_t i = 0; i < exec.size(); i++)
    {
        if (exec[i] == '%' && i + 1 < exec.size())
        {
            if (exec[++i] == '%') out += '%';
            continue;
        }
        out += exec[i];
    }
    while (!out.empty() && out[out.size() - 1] == ' ')
        out.erase(out.size() - 1);
    return out;
}

static bool matches(const std::vector<std::string> &classes, const std::string &name)
{
    for (size_t i = 0; i < classes.size(); i++)
        if (!classes[i].empty() && lower(name) == classes[i])
            return true;
    return false;
}

bool findDesktopEntry(const std::vector<std::string> &classes, Entry &pin)
{
    const char *home = getenv("HOME");
    std::string dirs[3] = { std::string(home ? home : "") + "/.local/share/applications",
        "/usr/local/share/applications", "/usr/share/applications" };

    for (int d = 0; d < 3; d++)
    {
        DIR *dir = opendir(dirs[d].c_str());
        if (!dir) continue;

        while (struct dirent *entry = readdir(dir))
        {
            std::string file = entry->d_name;
            if (file.size() < 9 || file.compare(file.size() - 8, 8, ".desktop")) continue;

            std::vector<std::string> lines = readLines(dirs[d] + "/" + file);
            std::string name, exec, icon, wmclass, terminal;
            bool inside = false;
            for (size_t n = 0; n < lines.size(); n++)
            {
                const std::string &l = lines[n];
                if (!l.empty() && l[0] == '[') inside = l.compare(0, 15, "[Desktop Entry]") == 0;
                if (!inside) continue;
                if (!l.compare(0, 5, "Name=")) name = l.substr(5);
                if (!l.compare(0, 5, "Exec=")) exec = l.substr(5);
                if (!l.compare(0, 5, "Icon=")) icon = l.substr(5);
                if (!l.compare(0, 15, "StartupWMClass=")) wmclass = l.substr(15);
                if (!l.compare(0, 9, "Terminal=")) terminal = l.substr(9);
            }

            if (exec.empty() || terminal == "true") continue;
            if (matches(classes, file.substr(0, file.size() - 8)) || matches(classes, wmclass))
            {
                pin.command = cleanExec(exec);
                pin.title = name;
                pin.icon = icon;
                closedir(dir);
                return true;
            }
        }
        closedir(dir);
    }
    return false;
}

static std::string processPath(long pid, const char *what)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/%s", pid, what);
    return path;
}

/* where a /proc link points, empty if it cannot be read */
static std::string processLink(long pid, const char *what)
{
    char target[4096];
    ssize_t n = readlink(processPath(pid, what).c_str(), target, sizeof(target));
    return n > 0 ? std::string(target, n) : "";
}

static std::vector<std::string> arguments(long pid)
{
    std::ifstream in(processPath(pid, "cmdline").c_str());
    std::vector<std::string> args;
    std::string arg;
    while (std::getline(in, arg, '\0'))
        args.push_back(arg);
    return args;
}

static std::string baseName(const std::string &path)
{
    return path.substr(path.rfind('/') + 1); /* all of it without a slash */
}

std::string processName(long pid)
{
    std::vector<std::string> args = arguments(pid);
    std::string name = baseName(processLink(pid, "exe"));
    size_t gone = name.find(" (deleted)"); /* upgraded while running */
    if (gone != std::string::npos)
        name.erase(gone);
    if (name.empty() && !args.empty())
        name = baseName(args[0]);

    const char *interpreters[] = { "python", "perl", "ruby", "lua", "tclsh", "wish" };
    for (int i = 0; i < 6; i++)
        if (name.compare(0, std::string(interpreters[i]).size(), interpreters[i]) == 0)
            for (size_t a = 1; a < args.size(); a++)
                if (!args[a].empty() && args[a][0] != '-')
                    return lower(baseName(args[a]));
    return lower(name);
}

std::string processCommand(long pid)
{
    std::vector<std::string> args = arguments(pid);
    std::string command;

    /* "./app" only works from the directory it was started in */
    if (!args.empty() && !args[0].empty() && args[0][0] != '/'
            && args[0].find('/') != std::string::npos)
    {
        std::string cwd = processLink(pid, "cwd");
        if (!cwd.empty())
            args[0] = cwd + "/" + (args[0].compare(0, 2, "./") ? args[0] : args[0].substr(2));
    }

    for (size_t n = 0; n < args.size(); n++)
    {
        const std::string &arg = args[n];
        if (arg.find('\n') != std::string::npos) return "";

        std::string quoted = arg;
        if (arg.empty() || arg.find_first_not_of("abcdefghijklmnopqrstuvwxyz"
                "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_./=:,+@") != std::string::npos)
        {
            quoted = "'";
            for (size_t i = 0; i < arg.size(); i++)
                if (arg[i] == '\'') quoted += "'\\''";
                else quoted += arg[i];
            quoted += "'";
        }
        command += (command.empty() ? "" : " ") + quoted;
    }
    return command;
}
