/* wbar, a panel for X11 */
#include <errno.h>
#include <iostream>
#include <signal.h>
#include <sstream>
#include <stdlib.h>
#include <string>
#include <sys/wait.h>
#include <vector>
#include "Config.h"
#include "Panel.h"

static void reapChildren(int)
{
    int saved = errno;
    while (waitpid(-1, NULL, WNOHANG) > 0)
    {
    }
    errno = saved;
}

static void usage()
{
    std::cout <<
        "Usage: wbar [option]...\n"
        "  --config FILE     config file (default ~/.wbar)\n"
        "  --taskbar         list open windows\n"
        "  --desktops        desktop switcher\n"
        "  --tray            system tray\n"
        "  --clock           clock at the right end\n"
        "  --autohide        hide until the pointer touches the screen edge\n"
        "  --pos top|bottom  screen edge (default bottom)\n"
        "  --align center|left  where the buttons are (default left)\n"
        "  --width N         percent of the screen width (default 60)\n"
        "  --isize N         icon size (default 34)\n"
        "  --pad N           room above and below the icons (default 7)\n"
        "  --idist N         space between buttons (default 4)\n"
        "  --bg 0xAARRGGBB   color and opacity\n"
        "  --noreload        no reload in the menu\n"
        "  --help, --version\n"
        "Without options, those on the c: line of the config file apply.\n";
}

/* Options this version doesn't have, such as those of the old dock, are
 * skipped, so that old config files keep working. */
static void parse(const std::vector<std::string> &args, Options &opt)
{
    for (size_t i = 0; i < args.size(); i++)
    {
        std::string name = args[i], value;
        if (name.compare(0, 2, "--")) continue;

        size_t equals = name.find('=');
        if (equals != std::string::npos)
        {
            value = name.substr(equals + 1);
            name.erase(equals);
        }
        else if (i + 1 < args.size())
            value = args[i + 1];

        if (name == "--taskbar") opt.taskbar = true;
        else if (name == "--desktops") opt.desktops = true;
        else if (name == "--tray") opt.tray = true;
        else if (name == "--clock") opt.clock = true;
        else if (name == "--autohide") opt.autohide = true;
        else if (name == "--noreload") opt.reload = false;
        else if (name == "--pos") opt.top = value == "top";
        else if (name == "--align") opt.centered = value == "center";
        else if (name == "--width") opt.widthPercent = atoi(value.c_str());
        else if (name == "--isize") opt.iconSize = atoi(value.c_str());
        else if (name == "--pad") opt.pad = atoi(value.c_str());
        else if (name == "--idist") opt.spacing = atoi(value.c_str());
        else if (name == "--bg") opt.background = strtoul(value.c_str(), NULL, 16);
    }
}

int main(int argc, char **argv)
{
    std::vector<std::string> args(argv + 1, argv + argc);
    std::string file;
    for (size_t i = 0; i < args.size(); i++)
    {
        if (args[i] == "--help" || args[i] == "-h")
        {
            usage();
            return 0;
        }
        if (args[i] == "--version" || args[i] == "-v")
        {
            std::cout << "Version of " << PACKAGE_NAME << " " << VERSION << std::endl;
            return 0;
        }
        if (args[i] == "--config" && i + 1 < args.size())
            file = args[i + 1];
        else if (!args[i].compare(0, 9, "--config="))
            file = args[i].substr(9);
    }

    bool fromConfig = args.empty() || !file.empty();
    if (file.empty())
        file = userConfig();

    std::vector<Entry> entries = readConfig(file);
    if (entries.empty())
    {
        std::cout << "Configuration empty: " << file << std::endl;
        return 1;
    }

    /* the command line replaces the whole c: line of the first entry */
    if (fromConfig)
    {
        std::istringstream words(entries[0].command);
        std::string word;
        args.clear();
        while (words >> word)
            args.push_back(word);
    }

    Options opt;
    parse(args, opt);
    opt.font = entries[0].title;
    opt.configFile = file;

    struct sigaction reap;
    reap.sa_handler = reapChildren;
    reap.sa_flags = 0;
    sigemptyset(&reap.sa_mask);
    sigaction(SIGCHLD, &reap, NULL);

    try
    {
        Panel panel(opt, argv); /* argv: to start again on reload */
        panel.run();
    }
    catch (const char *message)
    {
        std::cout << message << std::endl;
        return 1;
    }
    return 0;
}
