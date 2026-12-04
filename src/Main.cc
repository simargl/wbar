/* wbar, a panel for X11 */
#include <errno.h>
#include <iostream>
#include <signal.h>
#include <stdlib.h>
#include <string>
#include <sys/wait.h>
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
        "Usage: wbar [--config FOLDER]\n"
        "  --config FOLDER   settings folder (default ~/.config/wbar)\n"
        "  --help, --version\n"
        "Settings are in FOLDER/wbar.conf and pinned apps in FOLDER/launchers.\n";
}

int main(int argc, char **argv)
{
    std::string dir;
    for (int i = 1; i < argc; i++)
    {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h")
        {
            usage();
            return 0;
        }
        else if (arg == "--version" || arg == "-v")
        {
            std::cout << "Version of " << PACKAGE_NAME << " " << VERSION << std::endl;
            return 0;
        }
        else if (arg == "--config" && i + 1 < argc)
            dir = argv[++i];
        else if (!arg.compare(0, 9, "--config="))
            dir = arg.substr(9);
        else
        {
            std::cout << "Unknown option: " << arg << std::endl;
            usage();
            return 1;
        }
    }

    Options opt;
    opt.configDir = dir.empty() ? configDir() : dir;
    prepareConfig(opt.configDir);
    if (!loadSettings(opt.settingsFile(), opt))
        std::cout << "No settings file, using defaults: " << opt.settingsFile() << std::endl;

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
