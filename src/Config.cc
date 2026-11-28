#include "Config.h"
#include "Utils.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fstream>
#include <dirent.h>
#include <regex.h>
#include <iostream>
#include "i18n.h"

Config::Config()
{
    configFile = "";
}

Config::~Config()
{
}

std::string Config::getFile()
{
    if (configFile != "")
    {
        return configFile;
    }

    const char *home = getenv("HOME");
    std::string path = std::string(home ? home : ".") + "/.wbar";

    struct stat cfg_stat;

    if (stat(path.c_str(), &cfg_stat))
    {
        /* copy without a shell, and never leave an empty ~/.wbar behind */
        std::ifstream src(DEFAULT_CONFIGDIR "/wbar.cfg");
        if (src.is_open())
        {
            std::ofstream dst(path.c_str());
            dst << src.rdbuf();
        }
        else
        {
            std::cout << _("Error copy file: ") << DEFAULT_CONFIGDIR "/wbar.cfg" << std::endl;
        }
    }

    return path;
}

std::list < App * > Config::getAppList()
{
    std::list < App * > list;
    std::ifstream file(getFile().c_str());

    if (!file.is_open())
    {
        return list;
    }

    regex_t r_icon, r_title, r_command;
    regmatch_t pmatch[2];

    regcomp(&r_icon, "^[[:space:]]*i:[[:space:]]*(.*)", REG_EXTENDED);
    regcomp(&r_command, "^[[:space:]]*c:[[:space:]]*(.*)", REG_EXTENDED);
    regcomp(&r_title, "^[[:space:]]*t:[[:space:]]*(.*)", REG_EXTENDED);

    std::string line;
    std::string icon, command, title;
    int element = 0;

    while (std::getline(file, line))
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        const char *buffer = line.c_str();

        if (!regexec(&r_icon, buffer, 2, pmatch, 0))
        {
            icon = std::string(buffer + pmatch[1].rm_so, pmatch[1].rm_eo - pmatch[1].rm_so);
            element++;
        }
        else if (!regexec(&r_command, buffer, 2, pmatch, 0))
        {
            command = std::string(buffer + pmatch[1].rm_so, pmatch[1].rm_eo - pmatch[1].rm_so);
            element++;
        }
        else  if (!regexec(&r_title, buffer, 2, pmatch, 0))
        {
            title = std::string(buffer + pmatch[1].rm_so, pmatch[1].rm_eo - pmatch[1].rm_so);
            element++;
        }

        if (element == 3)
        {
            if (icon != "" && command != "" && title != "")
            {
                App *app = new App(icon, command, title, 0);
                list.push_back(app);
            }

            icon = command = title = "";
            element = 0;
        }
    }

    regfree(&r_icon);
    regfree(&r_command);
    regfree(&r_title);

    file.close();

    return list;
}

void Config::setFile( std::string configFile )
{
   this->configFile = configFile;
}
