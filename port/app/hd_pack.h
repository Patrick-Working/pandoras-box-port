// hd_pack.h -- PACK1 (docs/PORT_HDPACK.md): the sharper pictures (docs/PORT_HDUI.md) out of a file the PLAYER has: a ZIP without compression that holds
// "hdui" and "hdpics/<W>x<H>_<16 hex>.hdp" and nothing else. Nothing in the file is believed: every size, place, name and checksum is looked at, and every
// picture is opened once with the port's own reader, before the first file of the players' folder is touched.
#ifndef PB_HD_PACK_H
#define PB_HD_PACK_H
#include "first_start.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace pbapp {

enum class Pack { Done, NotAPack, Damaged, NoRoom, CannotWrite, Stopped };

struct PackHooks {   // tests
	uint64_t room = ~0ull;                   // the drive's free space in place of the real one
	uint64_t failAt = ~0ull;                 // writing fails after so many bytes
	int failMove = -1;                       // the file with this number cannot get its name
	int dieMove = -1;                        // the program is killed before that one
	int plant = 0;                           // planted errors, hd_pack.cpp
};

// is it a pack: its list of contents is in order (no picture is opened yet)
bool PackLooksRight(const std::filesystem::path &file, std::string *why = nullptr);

// FILE (a path, or Android's content://...) into FOLDER ("hdui", "hdpics/..."). Everything goes to FOLDER/hdpack.new first; only when all of it is whole the
// files get their names. Pictures the pack does not have stay. Whatever fails, and whenever PROGRESS says stop: what was there before is there afterwards
enum class PackStage { Unpacking, Checking };
Pack LoadPack(const std::filesystem::path &file, const std::filesystem::path &folder, const std::function<bool(PackStage, uint64_t have, uint64_t total)> &progress, std::string *why,
	Receipt *receipt = nullptr, const PackHooks *hooks = nullptr);

// a program that was killed while the files got their names: finishes that, or takes it back. Called before the pictures are looked for
void FinishPack(const std::filesystem::path &folder);

// the packs (.zip) in a folder, by name
std::vector<std::filesystem::path> PacksIn(const std::filesystem::path &folder);

} // namespace pbapp
#endif
