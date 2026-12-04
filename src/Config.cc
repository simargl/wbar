#include <errno.h>
#include <fstream>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "Config.h"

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
    Entry entry;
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

        Entry &p = current.entry;
        bool repeated = (key == 'i' && !p.icon.empty()) || (key == 'c' && !p.command.empty())
                || (key == 't' && !p.title.empty());
        if (repeated || n == lines.size())
        {
            if (!p.icon.empty() && !p.command.empty() && !p.title.empty())
                all.push_back(current);
            current = Block();
        }
        if (!key) continue;

        std::string &target = key == 'i' ? p.icon : key == 'c' ? p.command
                : key == 't' ? p.title : p.wmclass;
        target = value;
        current.lines.push_back(n);
    }
    return all;
}

std::string configDir()
{
    const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    std::string base = xdg && xdg[0] == '/' ? xdg : std::string(home ? home : ".") + "/.config";
    return base + "/wbar";
}

static bool makeDirs(const std::string &path)
{
    for (size_t at = 1; at <= path.size(); at++)
        if (at == path.size() || path[at] == '/')
            if (mkdir(path.substr(0, at).c_str(), 0755) && errno != EEXIST)
                return false;
    return true;
}

void prepareConfig(const std::string &dir)
{
    if (!makeDirs(dir))
    {
        std::cout << "Error create folder: " << dir << std::endl;
        return;
    }

    /* a missing default is no problem: the settings then keep their built-in
     * values and there are no pinned apps */
    const char *names[2] = { "wbar.conf", "launchers" };
    for (int i = 0; i < 2; i++)
    {
        std::string path = dir + "/" + names[i];
        struct stat st;
        if (stat(path.c_str(), &st) == 0) continue;

        std::ifstream src((std::string(DEFAULT_CONFIGDIR) + "/" + names[i]).c_str());
        if (!src.is_open()) continue;
        std::ofstream dst(path.c_str());
        dst << src.rdbuf();
    }
}

std::vector<Entry> readConfig(const std::string &file)
{
    std::vector<Block> all = blocks(readLines(file));
    std::vector<Entry> entries;
    for (size_t i = 0; i < all.size(); i++)
        entries.push_back(all[i].entry);
    return entries;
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

bool addLauncher(const std::string &file, const Entry &pin)
{
    std::vector<std::string> lines = readLines(file);

    if (!lines.empty() && !lines.back().empty())
        lines.push_back("");
    lines.push_back("i: " + pin.icon);
    lines.push_back("c: " + pin.command);
    lines.push_back("t: " + pin.title);
    if (!pin.wmclass.empty())
        lines.push_back("w: " + pin.wmclass);
    lines.push_back("");
    return writeLines(file, lines);
}

bool removeLauncher(const std::string &file, size_t index)
{
    std::vector<std::string> lines = readLines(file);
    std::vector<Block> all = blocks(lines);
    if (index >= all.size()) return false;

    const std::vector<size_t> &gone = all[index].lines;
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

bool moveLauncher(const std::string &file, size_t from, size_t to)
{
    std::vector<std::string> lines = readLines(file);
    std::vector<Block> all = blocks(lines);
    if (from >= all.size() || to >= all.size()) return false;

    /* which block's text goes to each place */
    std::vector<size_t> source;
    for (size_t b = 0; b < all.size(); b++)
        source.push_back(b);
    source.erase(source.begin() + from);
    source.insert(source.begin() + to, from);

    /* only the entries' own lines move: comments and blank lines stay */
    std::vector<std::string> moved;
    size_t b = 0, k = 0; /* the next entry line is line k of block b */
    for (size_t n = 0; n < lines.size(); n++)
    {
        if (b == all.size() || n != all[b].lines[k])
        {
            moved.push_back(lines[n]);
            continue;
        }
        if (k == 0)
        {
            const std::vector<size_t> &text = all[source[b]].lines;
            for (size_t i = 0; i < text.size(); i++)
                moved.push_back(lines[text[i]]);
        }
        if (++k == all[b].lines.size())
        {
            b++;
            k = 0;
        }
    }
    return writeLines(file, moved);
}
