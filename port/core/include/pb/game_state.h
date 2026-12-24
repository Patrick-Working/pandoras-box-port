// pb/game_state.h -- the player's game state (GameState, global g_005ba56c, 0xf30 bytes, TU 18
// src_tu/tu018_gamestate.cpp) and the best-time table (g_005ba510, TU 6 src_tu/tu006_app.cpp).
//
// A player is the WAD archive "r<name>.ply" in the user root (the original's current directory):
//   player.dat            version 0x1f, then the profile maps (help seen, puzzle types played, attempt times ...)
//   Autosave\savegame.game the current game (resume screen and puzzle, level, counters, progress maps)
//   <save>.save\          named saves (copies of the Autosave tree; the Save / Load dialogs, M7)
// and its backup "r<name>.bly" (player.dat + Autosave\savegame.game, rebuilt after every Save by Commit).
// Byte layouts: docs/understanding/FILES_AND_SAVES.md 3.3 / 3.4, confirmed on the retail game's own files
// (docs/PORT_M6.md). Values are kept exactly as stored: the bool maps hold the stored BYTE (the original's
// std::map<unsigned, bool> kept whatever byte Read put there), so every file reads back and writes out unchanged.
//
// PORT: the archive image goes to the host file only as a whole (pb/wad.h); the .bly is built in memory and replaces
// the old one in one step, and RestoreFromBly moves the .bly over the .ply in one step (the original deleted first).
#ifndef PB_GAME_STATE_H
#define PB_GAME_STATE_H
#include "pb/wad.h"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace pb {

class MultiDirectory;

class GameState : public WadArchive {
public:
	using ByteMap = std::map<uint32_t, uint8_t>;
	using TimeMap = std::map<uint32_t, double>;
	using IntMap = std::map<uint32_t, int32_t>;

	GameState();                                    // 0x427d00
	~GameState() override;                          // 0x427ff0 (its last act: key 1, the Autosave mount, leaves s_mounts)
	static MultiDirectory *s_mounts;                // g_005ba564 as the destructor uses it (set by App::Init, null after Shutdown)

	bool ResetNewGame();                            // 0x4283c0
	bool CreatePlayer();                            // 0x428680
	bool OpenPlayer(const std::string &name);       // 0x42a500
	bool RestoreFromBly();                          // 0x42a1d0
	bool BackupToBly();                             // 0x429ee0
	bool Load();                                    // 0x42ad00
	bool Save();                                    // 0x42be60
	bool Commit();                                  // 0x42cbc0: Save, then BackupToBly
	bool DeleteSave(const std::string &name);       // 0x4288c0
	bool CopySave(const std::string &name, const std::string &src);   // 0x429480 ("" = Autosave)
	bool SaveExists(const std::string &name);       // 0x429b20
	void ListSaves(std::vector<std::string> &out);  // the name part of FillList 0x429c10 (sorted, strcmp order)

	static std::string PlyName(const std::string &player) { return "r" + player + ".ply"; }
	static std::string BlyName(const std::string &player) { return "r" + player + ".bly"; }

	// the message boxes of the original (MessageBox::Show 0x4f6d80 with a LANGENU id: 0x3ec version, 0x402 damaged
	// archive, 0x3f6 backup unusable); the application shows them, the tests record them
	std::function<void(uint32_t)> onMessage;
	std::vector<uint32_t> messages;

	// ---- the state (offsets of the original object)
	std::string m_name;                             // +0xd74
	ByteMap m_mapD78;                               // +0xd78 help shown per screen id (player.dat)
	ByteMap m_mapD88;                               // +0xd88 per puzzle type flag (player.dat)
	TimeMap m_mapD98;                               // +0xd98 seconds spent per puzzle, modes 2-5 (player.dat)
	TimeMap m_mapDA8;                               // +0xda8 the same for mode 1, Puzzles Only (player.dat)
	TimeMap m_mapDB8;                               // +0xdb8 first solve time per puzzle (player.dat)
	IntMap m_mapDC8;                                // +0xdc8 puzzle settings kept by key (player.dat)
	ByteMap m_mapDD8;                               // +0xdd8 city par-time bonus given (savegame.game)
	ByteMap m_mapDE8;                               // +0xde8 solved on the level map (savegame.game)
	ByteMap m_mapDF8;                               // +0xdf8 visited (savegame.game)
	ByteMap m_mapE08;                               // +0xe08 puzzles the player has (savegame.game)
	ByteMap m_mapE18;                               // +0xe18 city done (savegame.game)
	ByteMap m_mapE28;                               // +0xe28 puzzle type played (player.dat)
	ByteMap m_mapE38;                               // +0xe38 city visited (player.dat)
	ByteMap m_mapE48;                               // +0xe48 solved with free-puzzle tokens (savegame.game)
	ByteMap m_mapE58;                               // +0xe58 a hint was used (savegame.game)
	int32_t m_e68[7] = {}, m_e84[7] = {}, m_ea0[7] = {}, m_ebc[7] = {};   // per level (index level - 1)
	int32_t m_ed8 = 0;                              // current city
	int32_t m_nLevel = 0;                           // +0xedc current level
	int32_t m_nHints = 0;                           // +0xee0
	int32_t m_ee4 = 0;                              // puzzles solved
	int32_t m_ee8 = 0;                              // free-puzzle tokens
	uint32_t m_eec = 0;                             // screen to resume with
	int32_t m_ef0 = 0;                              // puzzle to resume at
	int32_t m_ef4 = 0;
	uint8_t m_bDirty = 0;                           // +0xef8
	int32_t m_version = 0;                          // +0xefc
	uint8_t m_f00 = 0, m_helpFree = 0, m_f02 = 0, m_helpHint = 0, m_helpFree10 = 0, m_f05 = 0, m_f06 = 0;   // +0xf00..
	int32_t m_f08[10] = {};

	WadDirectory m_autosaveDir;                     // +0x430
	WadDirectory *m_root = nullptr;                 // +0x470
	SubFile m_gameFile;                             // +0x474 Autosave\savegame.game
	SubFile m_playerFile;                           // +0x8f4 player.dat

	// a canonical text of the state (tests: the same text tests/m6_emu.py makes from the exe's object)
	std::string Dump() const;

private:
	void Message(uint32_t id);
	bool CopyTree(Directory *dst, Directory *src);              // 0x429150
	static bool CopyFileData(File *dst, File *src);              // 0x429040
};

// The best-time table (std::map<unsigned, BestRec> g_005ba510) and besttime.dat:
//   u32 count; count x { u32 puzzleId; f64 seconds; char name[50] }   (62-byte records)
// Read 0x415530 (records with an empty name are skipped; a short file empties the table), written at exit 0x415960
// into the EXISTING file without truncation (the shipped file carries 128 stale bytes after its one record).
// Owner decision 2026-12-02 (3): read from the data root until the port has written its own copy in the user root.
class BestTimes {
public:
	struct Rec { std::string name; double time = 0; };
	std::map<uint32_t, Rec> table;
	std::string loadedFrom;                         // the game path read last ("" = none)

	bool Load();                                    // 0x415530: user:\besttime.dat, else data:\besttime.dat
	bool Save();                                    // 0x415960: user:\besttime.dat (atomic replacement)
	double Get(uint32_t key) const;                 // 0x415340: 1e17 when none
	void Set(uint32_t key, const std::string &name, double t);   // 0x4153a0
	// the bytes Save writes over `old` (the file as it is): the record block at offset 0, the rest kept
	std::vector<uint8_t> Serialize(const std::vector<uint8_t> &old) const;
	bool Parse(const std::vector<uint8_t> &data);   // 0x415530 on bytes
};
BestTimes &TheBestTimes();

// PORT (owner, 2026-12-24): seven players for testing, "Test Level 1" .. "Test Level 7": each at the start of its level with every city of the
// level open, 99 free-puzzle tokens and 99 hints, no lesson offered; their times are not entered as best times. Made when they are missing (pb_game --test)
bool MakeTestPlayers();                         // false: a file could not be written
bool IsTestPlayer(const GameState *g);

} // namespace pb
#endif
