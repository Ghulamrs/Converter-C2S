// Tools.h
// The part of the compiler's Tools that reading a program needs: files by name.
#pragma once

#include <string>

namespace shalimar {

// Whether a path begins at the root of a disc rather than in the current folder.
bool isRooted(const std::string& path);

// A file there to be read, and no folder.
bool isFile(const std::string& path);

// The same for every way of naming one file, and different for two files.
std::string identityOf(const std::string& path);

}
