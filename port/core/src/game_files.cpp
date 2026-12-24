// game_files.cpp -- the mount setup of AppInit 0x441df0 (see pb/game_files.h).
#include "pb/game_files.h"
#include "pb/game_state.h"

namespace pb {

GameFiles::~GameFiles()
{
	if (GameState::s_mounts == &m_root) GameState::s_mounts = nullptr;
	m_root.Close();
}

GameFiles::Status GameFiles::Init(const RootConfig &cfg)
{
	m_root.Close();
	os::ClearRoots();
	os::SetRoot("user", cfg.userRoot, false);
	os::SetRoot("data", cfg.dataRoot, true);
	os::SetCurrentRoot("user");   // the original's GetCurrentDirectoryA

	m_current.Open("user:", nullptr);
	m_root.AddDir(&m_current, kKeyCurrent);
	m_cd.Open("data:", nullptr);
	{
		DiskFile f;
		if (f.Open("pandora.exe", &m_cd, false))
			f.Close();
		else
			return Status::NoPandoraExe;
	}
	m_root.AddDir(&m_cd, kKeyCd);

	// The developer WAD archives would be mounted here (keys 5 and 4). The original builds the path even when
	// FirstDiskDirName finds nothing ("" + "\pandora.fs", the root of the current drive); the port skips that.
	m_pandoraFs = !m_root.FirstDiskDirName("pandora.fs").empty();
	m_screenFs = !m_root.FirstDiskDirName("screen.fs").empty();

	std::string dir = m_root.FirstDiskDirName("screens.rof");
	m_screensOk = !dir.empty() && m_screensRof.Open(dir + "\\screens.rof", nullptr) && m_screensRof.IsOpen();
	if (m_screensOk)
		m_root.AddDir(&m_screensRof, kKeyScreens);
	dir = m_root.FirstDiskDirName("pandora.rof");
	m_pandoraOk = !dir.empty() && m_pandoraRof.Open(dir + "\\pandora.rof", nullptr) && m_pandoraRof.IsOpen();
	if (m_pandoraOk)
		m_root.AddDir(&m_pandoraRof, kKeyPandora);

	m_root.SetName("user:");
	return Status::Ok;
}

} // namespace pb
