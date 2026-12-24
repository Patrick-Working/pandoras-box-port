// pb/game_files.h -- the game's mount table, set up as AppInit (0x441df0, src_tu/tu029_appinit.cpp) does it.
//
// The two roots of the port (PORT_REQUIREMENTS 2.6, FILES_REMAINDER 7):
//   "user:"  writable: the original's process current directory (install folder): saves, besttime.dat, puzzle.dat
//   "data:"  read-only: the original's CD directory (HKLM ...\1.0 CDROMDIR): PANDORA.EXE, the ROFs, loose data
// Mount keys and order as in the original:
//   10  user root (g_005ba53c)          20  data root (g_005ba660; start fails without pandora.exe there, string 0x407)
//    5  pandora.fs (WAD, developer)       4  screen.fs (WAD, developer)    -- not shipped; WAD is milestone M6
//    4  screens.rof (replaces screen.fs)  5  pandora.rof (replaces pandora.fs)
// Each archive is searched for with FirstDiskDirName: the user root first, then the data root.
#ifndef PB_GAME_FILES_H
#define PB_GAME_FILES_H
#include "pb/disk.h"
#include "pb/multi.h"
#include "pb/rof.h"
#include <filesystem>

namespace pb {

struct RootConfig {
	std::filesystem::path userRoot;   // writable
	std::filesystem::path dataRoot;   // read-only (the folder that holds PANDORA.EXE and the .ROF files)
};

class GameFiles {
public:
	enum class Status { Ok, NoPandoraExe };
	enum : int { kKeyAutosave = 1, kKeyScreens = 4, kKeyPandora = 5, kKeyCurrent = 10, kKeyCd = 20 };

	~GameFiles();
	// Registers the roots with pb::os and mounts as AppInit does. On NoPandoraExe the caller shows LANGENU string
	// 0x407 and stops (the original: MessageBox, then throw).
	Status Init(const RootConfig &cfg);

	MultiDirectory &Root() { return m_root; }            // g_005ba564
	PlainDirectory &Current() { return m_current; }      // g_005ba53c
	PlainDirectory &Cd() { return m_cd; }                // g_005ba660
	RofDirectory *ScreensRof() { return m_screensOk ? &m_screensRof : nullptr; }   // g_005ba5b0
	RofDirectory *PandoraRof() { return m_pandoraOk ? &m_pandoraRof : nullptr; }   // g_005ba570
	bool PandoraFsPresent() const { return m_pandoraFs; }   // a developer WAD was found (not mounted: M6)
	bool ScreenFsPresent() const { return m_screenFs; }

private:
	// declaration order = reverse destruction order: the table goes first, then the directories it points to
	PlainDirectory m_current, m_cd;
	RofDirectory m_screensRof, m_pandoraRof;
	bool m_screensOk = false, m_pandoraOk = false, m_pandoraFs = false, m_screenFs = false;
	MultiDirectory m_root;
};

} // namespace pb
#endif
