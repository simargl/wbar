#ifndef __UTILS__H__
#define __UTILS__H__

#include <iostream>
#include <list>

class Utils
{
    public:

        Utils();
        ~Utils();

        std::list<std::string> split(std::string text, std::string sep);
};

#endif
