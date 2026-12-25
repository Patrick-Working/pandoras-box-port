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
// ISO2: before that every file is read back and compared (size, checksum) with what the image gave; what is not equal ends as CannotWrite.
struct CopyHooks;
Copy CopyFromImage(const std::filesystem::path &image, const std::filesystem::path &target, const std::function<bool(uint64_t, uint64_t)> &progress, std::string *why,
	const CopyHooks *hooks = nullptr);

// ISO2 (docs/PORT_ISO.md): says that an image was unpacked whole and the files were compared; without it nothing is ever deleted
struct Receipt {
	bool whole = false;
	std::filesystem::path image;             // the very file that was read
	uint64_t bytes = 0;                      // its size and time then
	int64_t time = 0;
	bool blind = false;                      // tests, a planted error: the size and time are not looked at again
};
struct CopyHooks {
	std::function<bool(uint64_t, uint64_t)> compared;   // progress of the reading back; false stops
	std::function<bool(const std::filesystem::path &data, std::string *why)> check;   // the last word on the files (PANDORA.EXE still has the name PANDORA.EXE.new)
	Receipt *receipt = nullptr;
	// tests: the drive's free space in place of the real one; writing fails after so many bytes; between writing and reading back
	uint64_t room = ~0ull, failAt = ~0ull;
	int plant = 0;                           // planted errors: 1 the files are read back and not compared
	std::function<void()> written;
};
// are these the game's own archives (their tables are read), not only files with the right names
bool LooksLikeTheGame(const std::filesystem::path &data, std::string *why);
Receipt ReceiptOf(const std::filesystem::path &file);          // which file it is that is read now (WHOLE: not yet)
// may the question be asked at all: a plain file of the player's (no link, not write-protected), or a document the file picker lets the app delete
bool CanDelete(const Receipt &r);
// deletes the one file of the receipt, and only while it is still the file that was unpacked
bool DeleteImage(const Receipt &r, std::string *why);
// the name of an image for a person (a picked document has an address and not a name)
std::string ImageName(const std::filesystem::path &image);

// the disc images (.iso .bin .img) in a folder, by name
std::vector<std::filesystem::path> ImagesIn(const std::filesystem::path &folder);

} // namespace pbapp
#endif
