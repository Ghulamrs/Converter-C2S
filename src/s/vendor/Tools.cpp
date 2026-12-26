// Tools.cpp
// The part of the compiler's Tools that reading a program needs: files by name.
#include "Tools.h"

#include <fstream>
#include <sys/stat.h>
#include <vector>
#ifdef _WIN32
#include <direct.h>
#endif

namespace shalimar {

bool isRooted(const std::string& path) {
    const bool hasDrive = path.size() > 1 && path[1] == ':';
    return hasDrive || (!path.empty() && (path[0] == '/' || path[0] == '\\'));
}

bool isFile(const std::string& path) {
    struct stat found;
    return stat(path.c_str(), &found) == 0 && (found.st_mode & S_IFMT) != S_IFDIR && std::ifstream(path.c_str()).good();
}

#ifdef _WIN32
// Windows takes either slash and either case, and drops "." and "name/..".
std::string identityOf(const std::string& path) {
    char folder[4096];
    const std::string whole = isRooted(path) ? path : std::string(_getcwd(folder, sizeof folder) ? folder : ".") + "/" + path;

    std::vector<std::string> names;
    std::string::size_type at = 0;
    while (at <= whole.size()) {
        std::string::size_type end = whole.find_first_of("/\\", at);
        if (end == std::string::npos) end = whole.size();
        const std::string name = whole.substr(at, end - at);
        at = end + 1;
        if (name == ".." && !names.empty()) names.pop_back();
        else if (!name.empty() && name != ".") names.push_back(name);
    }
    std::string spelled;
    for (const std::string& name : names) spelled += "/" + name;
    for (char& c : spelled)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return spelled;
}
#else
std::string identityOf(const std::string& path) {
    struct stat found;
    if (stat(path.c_str(), &found) != 0) return path;
    return std::to_string(found.st_dev) + ":" + std::to_string(found.st_ino);
}
#endif

}
