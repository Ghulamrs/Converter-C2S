#ifndef C2S_CONVERT_HELPERS_H
#define C2S_CONVERT_HELPERS_H

#include <set>
#include <string>

namespace c2s {

// The small C functions that a converted program carries with it, for what Shalimar does and C does not: printing,
// texts that are joined and cut to fit, and stopping where a number does not fit.
std::string helperCode(std::set<std::string> asked, std::set<std::string> &includes);

}

#endif
