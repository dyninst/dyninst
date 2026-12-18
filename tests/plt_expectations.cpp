#include "plt_expectations.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

bool read_plt_expectations(const char *path,
                           std::vector<std::pair<Dyninst::Address, std::string>> &entries)
{
    std::ifstream in{path};
    if (!in)  {
        std::cerr << "Unable to read '" << path << "'\n";
        return false;
    }
    std::string line;
    while (std::getline(in, line))  {
        if (line.empty() || line[0] == '#')  {
            continue;
        }
        std::istringstream is{line};
        std::string addr;
        std::string name;
        if (!(is >> addr >> name))  {
            std::cerr << "Malformed line in '" << path << "': " << line << '\n';
            return false;
        }
        char *end{nullptr};
        unsigned long long value{std::strtoull(addr.c_str(), &end, 16)};
        if (end == addr.c_str() || *end != '\0')  {
            std::cerr << "Malformed address in '" << path << "': " << line << '\n';
            return false;
        }
        entries.emplace_back(static_cast<Dyninst::Address>(value), name);
    }
    if (entries.empty())  {
        std::cerr << "'" << path << "' names no stubs\n";
        return false;
    }
    return true;
}
