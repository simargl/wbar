#include <ctype.h>
#include <dirent.h>
#include <fstream>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "Pins.h"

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

/* "  i: value" gives 'i' and "value"; anything else gives 0 */
static char field(const std::string &line, std::string &value)
{
    size_t at = line.find_first_not_of(" \t");
    if (at == std::string::npos || at + 1 >= line.size() || line[at + 1] != ':')
        return 0;

    char key = line[at];
    if (key != 'i' && key != 'c' && key != 't' && key != 'w')
        return 0;

    size_t from = line.find_first_not_of(" \t", at + 2);
    value = from == std::string::npos ? "" : line.substr(from);
    if (!value.empty() && value[value.size() - 1] == '\r')
        value.erase(value.size() - 1);
    return key;
}

struct Block
{
    Pin pin;
    std::vector<size_t> lines;
};

/* complete entries only, the same ones the dock would load */
static std::vector<Block> blocks(const std::vector<std::string> &lines)
{
    std::vector<Block> all;
    Block current;
    std::string value;

    for (size_t n = 0; n <= lines.size(); n++)
    {
        char key = n < lines.size() ? field(lines[n], value) : 0;
        if (!key && n < lines.size()) continue;

        Pin &p = current.pin;
        bool repeated = (key == 'i' && !p.icon.empty()) || (key == 'c' && !p.command.empty())
                || (key == 't' && !p.title.empty());
        if (repeated || n == lines.size())
        {
            if (!p.icon.empty() && !p.command.empty() && !p.title.empty())
                all.push_back(current);
            current = Block();
        }
        if (!key) continue;

        std::string &target = key == 'i' ? current.pin.icon : key == 'c' ? current.pin.command
                : key == 't' ? current.pin.title : current.pin.wmclass;
        target = value;
        current.lines.push_back(n);
    }
    return all;
}

std::vector<Pin> readPins(const std::string &file)
{
    std::vector<Block> all = blocks(readLines(file));
    std::vector<Pin> pins;
    for (size_t i = 1; i < all.size(); i++)
        pins.push_back(all[i].pin);
    return pins;
}

/* replace the file in one step, so a failure cannot leave half a config */
static bool writeLines(const std::string &file, const std::vector<std::string> &lines)
{
    char *real = realpath(file.c_str(), NULL); /* keep a symlinked config a symlink */
    std::string target = real ? real : file;
    free(real);

    std::string temp = target + ".new";
    {
        std::ofstream out(temp.c_str());
        for (size_t i = 0; i < lines.size(); i++)
            out << lines[i] << '\n';
        out.flush();
        if (!out) return false;
    }

    struct stat st;
    if (stat(target.c_str(), &st) == 0)
        chmod(temp.c_str(), st.st_mode & 07777);
    return rename(temp.c_str(), target.c_str()) == 0;
}

bool addPin(const std::string &file, const Pin &pin)
{
    std::vector<std::string> lines = readLines(file);
    if (lines.empty()) return false;

    if (!lines.back().empty())
        lines.push_back("");
    lines.push_back("i: " + pin.icon);
    lines.push_back("c: " + pin.command);
    lines.push_back("t: " + pin.title);
    if (!pin.wmclass.empty())
        lines.push_back("w: " + pin.wmclass);
    lines.push_back("");
    return writeLines(file, lines);
}

bool removePin(const std::string &file, size_t index)
{
    std::vector<std::string> lines = readLines(file);
    std::vector<Block> all = blocks(lines);
    if (index + 1 >= all.size()) return false;

    const std::vector<size_t> &gone = all[index + 1].lines;
    size_t last = gone.back();
    std::vector<std::string> kept;
    size_t k = 0;
    for (size_t n = 0; n < lines.size(); n++)
    {
        if (k < gone.size() && n == gone[k])
        {
            k++;
            continue;
        }
        if (n == last + 1 && lines[n].empty()) continue; /* its blank line */
        kept.push_back(lines[n]);
    }
    return writeLines(file, kept);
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

bool findDesktopEntry(const std::vector<std::string> &classes, Pin &pin)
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
