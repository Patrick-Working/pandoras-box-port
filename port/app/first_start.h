// first_start.h -- ISO1 (docs/PORT_RELEASE.md): the game's files out of the player's own disc image. Copies the DATA folder of an ISO into a
// folder of the port's own, once; the image is only read.
#ifndef PB_FIRST_START_H
#define PB_FIRST_START_H
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace pbapp {

enum class Copy { Done, NotTheGame, Damaged, NoRoom, CannotWrite, Stopped };

bool ImageHoldsGame(const std::filesystem::path &image, std::string *why = nullptr);
// everything the port needs goes to target/DATA; PANDORA.EXE, by which the program knows a folder of the game, is written last: a copy that was
// cut off is never taken for a whole one. progress(done, total) returns false to stop; what was written then goes away again
Copy CopyFromImage(const std::filesystem::path &image, const std::filesystem::path &target, const std::function<bool(uint64_t, uint64_t)> &progress, std::string *why);
// the same with a small window that shows how far it is (closing it stops); no window where none may be shown
Copy CopyWithWindow(const std::filesystem::path &image, const std::filesystem::path &target, std::string *why);
// the disc images (.iso .bin .img) in a folder, by name
std::vector<std::filesystem::path> ImagesIn(const std::filesystem::path &folder);
// asks the player for the image (Choose... / Quit, then the system's file window). Empty: none chosen, or no window may be shown
std::filesystem::path AskForImage(const std::string &text);

} // namespace pbapp
#endif
