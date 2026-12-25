// start_pages.h -- ISO2 (docs/PORT_ISO.md): what each page of the first-start window says. All its words are in start_pages.cpp.
#ifndef PB_START_PAGES_H
#define PB_START_PAGES_H
#include "start_screen.h"

#include <cstdint>
#include <string>

namespace pbapp {
namespace pages {

using View = StartScreen::View;
std::string Size(uint64_t bytes);                                 // "570 MB"
std::string Name(const std::string &utf8, size_t most = 34);      // a file's name in the letters the font has, its middle left out when it is long

View Welcome(const std::string &found);                            // FOUND: the file's name, UTF-8; "" none
View Picking();                                                   // the system's file window is open
View Address(const std::string &address, size_t caret, bool all, bool typing, bool good, uint64_t have, uint64_t total);   // HAVE: what an earlier download left
View Downloading(uint64_t have, uint64_t total, double perSecond, bool again);   // TOTAL 0: unknown; AGAIN: the connection broke, it is tried anew
enum class Work { Looking, Checking, Unpacking, Comparing, PackUnpacking, PackOpening };
View Working(Work what, uint64_t done, uint64_t total);
View Trouble(const std::string &why, bool again);                 // AGAIN: trying again may help (a download that broke)
View Question(const std::string &file, uint64_t bytes);
View NotDeleted(const std::string &why);
// PACK1: the same pages for an HD pack (docs/PORT_HDPACK.md)
View Pack(const std::string &found);
View ForPack(View v);                                             // the words of a page above, turned to the pack
View PackLoaded();

} // namespace pages
} // namespace pbapp
#endif
