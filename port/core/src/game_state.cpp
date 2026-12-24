// game_state.cpp -- pb/game_state.h: GameState (TU 18, src_tu/tu018_gamestate.cpp) and the best-time table (TU 6,
// src_tu/tu006_app.cpp). Every function follows the matched source; differences are marked PORT.
#include "pb/game_state.h"
#include "pb/multi.h"
#include "pb/os_files.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pb {

MultiDirectory *GameState::s_mounts = nullptr;

GameState::GameState() = default;   // 0x427d00

GameState::~GameState()   // 0x427ff0
{
	if (m_gameFile.IsOpen()) m_gameFile.Close();
	if (m_playerFile.IsOpen()) m_playerFile.Close();
	if (m_autosaveDir.IsOpen()) m_autosaveDir.Close();
	if (IsOpen()) Close();
	m_bDirty = 0;
	// g_005ba564->RemoveDir(1): the mount table must not keep this object's Autosave directory (FIN2: it was left to the callers, and
	// the story's end, CLevelAnimScreen::OnMovieDone 0x4195d0, deletes the player without it: the table's Close read the freed object)
	if (s_mounts) s_mounts->RemoveDir(1);
}

void GameState::Message(uint32_t id)   // MessageBox::Show 0x4f6d80 (string id, OK)
{
	messages.push_back(id);
	if (onMessage) onMessage(id);
}

bool GameState::ResetNewGame()   // 0x4283c0
{
	m_version = 0x1f;
	m_bDirty = 1;
	m_mapD78.clear();
	m_mapDA8.clear();
	m_mapD98.clear();
	m_mapDB8.clear();
	m_mapE48.clear();
	m_mapE58.clear();
	m_mapD78[100] = 1;
	for (int i = 0; i < 7; i++) m_e68[i] = 1;
	for (int i = 0; i < 7; i++) m_e84[i] = 1;
	for (int i = 0; i < 7; i++) m_ea0[i] = 1;
	for (int i = 0; i < 7; i++) m_ebc[i] = 0;
	for (int i = 0; i < 10; i++) m_f08[i] = 0;
	m_mapD98[0] = 0;
	m_mapDA8[0] = 0;
	m_mapDB8[0] = 0;
	m_ed8 = 0;
	m_eec = 0;
	m_ef0 = 0;
	m_ef4 = 1;
	m_nLevel = 1;
	m_nHints = 0;
	m_ee4 = 0;
	m_ee8 = 0;
	m_mapDC8.clear();
	m_mapDE8.clear();
	m_mapE18.clear();
	// quirk kept: the maps d88, dd8, df8, e08, e28 and e38 are NOT cleared (a reset of a loaded state keeps them)
	m_f00 = 1;
	m_helpFree = 1;
	m_f02 = 0;
	m_helpHint = 1;
	m_helpFree10 = 0;
	m_f05 = 0;
	m_f06 = 0;
	return true;
}

bool GameState::CreatePlayer()   // 0x428680
{
	m_root = Create(PlyName(m_name), 0x32);
	if (!m_root) return false;
	if (!m_autosaveDir.Create("Autosave", m_root)) return false;
	if (!m_gameFile.Create("savegame.game", &m_autosaveDir)) return false;
	if (!m_playerFile.Create("player.dat", m_root)) return false;
	if (!ResetNewGame()) return false;
	return Save();
}

bool GameState::OpenPlayer(const std::string &name)   // 0x42a500 (the archive opened without a block cache)
{
	m_name = name;
	m_root = Open(PlyName(m_name), 0, false);
	if (!m_root) return CreatePlayer();
	if (m_autosaveDir.Open("Autosave", m_root)) {
		if (!m_gameFile.Open("savegame.game", &m_autosaveDir, false)) {
			m_autosaveDir.Close();
		} else if (!m_playerFile.Open("player.dat", m_root, false)) {
			m_gameFile.Close();
			m_autosaveDir.Close();
		} else if (!Load()) {
			m_playerFile.Close();
			m_gameFile.Close();
			m_autosaveDir.Close();
		} else {
			return true;
		}
	}
	Close();
	Message(0x402);
	return RestoreFromBly();
}

bool GameState::RestoreFromBly()   // 0x42a1d0
{
	// the original: CMultiDirectory::DeleteFile(ply) and Rename(bly, ply) in every mount (both always "true").
	// PORT: one atomic move of the .bly over the .ply; without a .bly the .ply is deleted as the original's first step did
	if (!os::MoveReplace(BlyName(m_name), PlyName(m_name))) os::DeleteFile(PlyName(m_name));
	m_root = Open(PlyName(m_name), 0x32, false);
	if (m_root) {
		if (!m_autosaveDir.Open("Autosave", m_root)) {
		} else if (!m_gameFile.Open("savegame.game", &m_autosaveDir, false)) {
			m_autosaveDir.Close();
		} else if (!m_playerFile.Open("player.dat", m_root, false)) {
			m_gameFile.Close();
			m_autosaveDir.Close();
		} else if (!Load()) {
			m_playerFile.Close();
			m_gameFile.Close();
			m_autosaveDir.Close();
		} else {
			return true;
		}
		Close();
	}
	Message(0x3f6);
	return CreatePlayer();
}

bool GameState::CopyFileData(File *dst, File *src)   // 0x429040
{
	std::vector<uint8_t> buf(10000);
	uint32_t n = src->Size();
	while (n != 0) {
		uint32_t k = n >= 10000 ? 10000 : n;
		if (!src->Read(buf.data(), k)) return false;
		if (!dst->Write(buf.data(), k)) return false;
		n -= k;
	}
	return true;
}

bool GameState::BackupToBly()   // 0x429ee0
{
	// PORT: the original deleted r<name>.bly first, then built the new one on the disk; the port builds it in memory
	// and replaces the old file in one step when it is complete (WadArchive::Close)
	WadArchive ar;
	WadDirectory dir;
	SubFile player, game;
	WadDirectory *root = ar.Create(BlyName(m_name), 0x32, true);
	if (!root) return false;
	if (!dir.Create("Autosave", root)) return false;
	if (!game.Create("savegame.game", &dir)) return false;
	if (!player.Create("player.dat", root)) return false;
	m_gameFile.Seek(0, kSeekBegin);
	m_playerFile.Seek(0, kSeekBegin);
	CopyFileData(&game, &m_gameFile);
	CopyFileData(&player, &m_playerFile);
	game.Close();
	player.Close();
	dir.Close();
	ar.Close();
	return true;
}

bool GameState::Load()   // 0x42ad00
{
	SubFile &g = m_gameFile, &p = m_playerFile;
	g.Seek(0, kSeekBegin);
	p.Seek(0, kSeekBegin);
	if (!p.Read(&m_version, 4)) return false;
	if (m_version != 0x1f) {
		Message(0x3ec);
		ResetNewGame();
		return Save();
	}
	if (!g.Read(&m_eec, 4) || !g.Read(&m_ef4, 4) || !g.Read(&m_ef0, 4)) return false;
	if (!g.Read(&m_f00, 1) || !g.Read(&m_helpFree10, 1) || !g.Read(&m_helpFree, 1) || !g.Read(&m_f02, 1) ||
		!g.Read(&m_helpHint, 1) || !g.Read(&m_f05, 1) || !g.Read(&m_f06, 1)) return false;
	if (!g.Read(&m_ed8, 4) || !g.Read(&m_nLevel, 4) || !g.Read(&m_nHints, 4) || !g.Read(&m_ee4, 4) || !g.Read(&m_ee8, 4))
		return false;
	// the five arrays: results not checked (as the original)
	for (int n = 0; n < 7; n++) g.Read(&m_e68[n], 4);
	for (int n = 0; n < 7; n++) g.Read(&m_e84[n], 4);
	for (int n = 0; n < 7; n++) g.Read(&m_ea0[n], 4);
	for (int n = 0; n < 7; n++) g.Read(&m_ebc[n], 4);
	for (int n = 0; n < 10; n++) g.Read(&m_f08[n], 4);
	auto bytes = [](SubFile &f, ByteMap &m) {
		int32_t n;
		if (!f.Read(&n, 4)) return false;
		for (int32_t j = 0; j < n; j++) {
			uint32_t key;
			uint8_t v;
			if (!f.Read(&key, 4) || !f.Read(&v, 1)) return false;
			m[key] = v;
		}
		return true;
	};
	auto times = [](SubFile &f, TimeMap &m) {
		int32_t n;
		if (!f.Read(&n, 4)) return false;
		for (int32_t j = 0; j < n; j++) {
			uint32_t key;
			double v;
			if (!f.Read(&key, 4) || !f.Read(&v, 8)) return false;
			m[key] = v;
		}
		return true;
	};
	if (!bytes(g, m_mapDD8) || !bytes(g, m_mapE18) || !bytes(g, m_mapE48) || !bytes(g, m_mapE58) || !bytes(g, m_mapDE8))
		return false;
	if (!bytes(p, m_mapD88) || !bytes(p, m_mapD78) || !bytes(p, m_mapE28) || !bytes(p, m_mapE38)) return false;
	if (!times(p, m_mapDA8) || !times(p, m_mapD98) || !times(p, m_mapDB8)) return false;
	if (!bytes(g, m_mapDF8) || !bytes(g, m_mapE08)) return false;
	{
		int32_t n;
		if (!p.Read(&n, 4)) return false;
		for (int32_t j = 0; j < n; j++) {
			uint32_t key;
			int32_t v;
			if (!p.Read(&key, 4) || !p.Read(&v, 4)) return false;
			m_mapDC8[key] = v;
		}
	}
	m_bDirty = 0;
	return true;
}

bool GameState::Save()   // 0x42be60 (rewritten from offset 0; a file never gets shorter: stale bytes may follow)
{
	SubFile &g = m_gameFile, &p = m_playerFile;
	g.Seek(0, kSeekBegin);
	p.Seek(0, kSeekBegin);
	if (!p.Write(&m_version, 4)) return false;
	if (!g.Write(&m_eec, 4) || !g.Write(&m_ef4, 4) || !g.Write(&m_ef0, 4)) return false;
	if (!g.Write(&m_f00, 1) || !g.Write(&m_helpFree10, 1) || !g.Write(&m_helpFree, 1) || !g.Write(&m_f02, 1) ||
		!g.Write(&m_helpHint, 1) || !g.Write(&m_f05, 1) || !g.Write(&m_f06, 1)) return false;
	if (!g.Write(&m_ed8, 4) || !g.Write(&m_nLevel, 4) || !g.Write(&m_nHints, 4) || !g.Write(&m_ee4, 4) ||
		!g.Write(&m_ee8, 4)) return false;
	for (int i = 0; i < 7; i++) g.Write(&m_e68[i], 4);
	for (int i = 0; i < 7; i++) g.Write(&m_e84[i], 4);
	for (int i = 0; i < 7; i++) g.Write(&m_ea0[i], 4);
	for (int i = 0; i < 7; i++) g.Write(&m_ebc[i], 4);
	for (int i = 0; i < 10; i++) g.Write(&m_f08[i], 4);
	auto bytes = [](SubFile &f, const ByteMap &m) {
		int32_t n = (int32_t)m.size();
		if (!f.Write(&n, 4)) return false;
		for (auto &kv : m)
			if (!f.Write(&kv.first, 4) || !f.Write(&kv.second, 1)) return false;
		return true;
	};
	auto times = [](SubFile &f, const TimeMap &m) {
		int32_t n = (int32_t)m.size();
		if (!f.Write(&n, 4)) return false;
		for (auto &kv : m)
			if (!f.Write(&kv.first, 4) || !f.Write(&kv.second, 8)) return false;
		return true;
	};
	if (!bytes(g, m_mapDD8) || !bytes(g, m_mapE18) || !bytes(g, m_mapE48) || !bytes(g, m_mapE58) || !bytes(g, m_mapDE8))
		return false;
	if (!bytes(p, m_mapD88) || !bytes(p, m_mapD78) || !bytes(p, m_mapE28) || !bytes(p, m_mapE38)) return false;
	if (!times(p, m_mapDA8) || !times(p, m_mapD98) || !times(p, m_mapDB8)) return false;
	if (!bytes(g, m_mapDF8) || !bytes(g, m_mapE08)) return false;
	{
		int32_t n = (int32_t)m_mapDC8.size();
		if (!p.Write(&n, 4)) return false;
		for (auto &kv : m_mapDC8)
			if (!p.Write(&kv.first, 4) || !p.Write(&kv.second, 4)) return false;
	}
	m_bDirty = 0;
	// Flush(0): the dirty cache blocks to the file. The two files' current blocks stay in their own buffers until they
	// are closed or moved (as the original). PORT: those blocks and the changed lengths go into the image too
	// (SubFile::Sync: the bytes Close writes later), and the image goes to the host file in one atomic replacement
	g.Sync();
	p.Sync();
	return Flush();
}

bool GameState::Commit()   // 0x42cbc0
{
	if (!Save()) return false;
	return BackupToBly();
}

bool GameState::DeleteSave(const std::string &name)   // 0x4288c0
{
	if (name == "Autosave") return false;
	return m_root && m_root->DeleteSubdirTree(name + ".save");
}

bool GameState::SaveExists(const std::string &name)   // 0x429b20
{
	WadDirectory d;
	if (m_root && d.Open(name + ".save", m_root)) {
		d.Close();
		return true;
	}
	return false;
}

bool GameState::CopyTree(Directory *dst, Directory *src)   // 0x429150
{
	std::unique_ptr<FindFile> it = src->FindFirst("*.*");
	if (it) {
		do {
			if (it->IsDirectory()) {
				WadDirectory from, to;
				if (!from.Open(it->Name(), src)) return false;
				if (!to.Create(it->Name(), dst)) return false;
				if (!CopyTree(&to, &from)) return false;
			} else {
				SubFile from, to;
				if (!from.Open(it->Name(), src, false)) return false;
				if (!to.Create(it->Name(), dst)) return false;
				if (!CopyFileData(&to, &from)) return false;
			}
		} while (src->FindNext(*it));
	}
	return true;
}

bool GameState::CopySave(const std::string &name, const std::string &src)   // 0x429480
{
	if (m_playerFile.IsOpen()) m_playerFile.Close();
	if (m_gameFile.IsOpen()) m_gameFile.Close();
	if (m_autosaveDir.IsOpen()) m_autosaveDir.Close();
	std::string dstName = name.empty() ? "Autosave" : name + ".save";
	std::string srcName = src.empty() ? "Autosave" : src + ".save";
	if (!m_root) return false;
	m_root->DeleteSubdirTree(dstName);
	bool r;
	{
		WadDirectory from, to;
		if (!from.Open(srcName, m_root)) return false;
		if (!to.Create(dstName, m_root)) return false;
		r = CopyTree(&to, &from);
	}
	// the original threw (LANGENU 0x428: the game ended) when the state could not be reopened; PORT: false
	if (!m_autosaveDir.Open("Autosave", m_root)) return false;
	if (!m_gameFile.Open("savegame.game", &m_autosaveDir, false)) return false;
	if (!m_playerFile.Open("player.dat", m_root, false)) return false;
	if (!Load()) return false;
	return r;
}

void GameState::ListSaves(std::vector<std::string> &out)   // FillList 0x429c10 (the names; the list box is M7's)
{
	out.clear();
	if (!m_root) return;
	std::unique_ptr<FindFile> it = m_root->FindFirst("*.save");
	if (!it) return;
	do {
		if (it->IsDirectory() && it->Name() != "Autosave") {
			std::string s = it->Name();
			size_t dot = s.rfind('.');
			if (dot != std::string::npos) s = s.substr(0, dot);
			out.push_back(s);
		}
	} while (m_root->FindNext(*it));
	// the original's exchange sort (strcmp order)
	if (!out.empty())
		for (size_t i = 0; i + 1 < out.size(); i++)
			for (size_t j = i; j < out.size(); j++)
				if (std::strcmp(out[j].c_str(), out[i].c_str()) < 0) std::swap(out[i], out[j]);
}

std::string GameState::Dump() const
{
	std::string s;
	char t[96];
	auto line = [&](const char *k, const int32_t *v, int n) {
		s += k;
		for (int i = 0; i < n; i++) { std::snprintf(t, sizeof t, " %d", v[i]); s += t; }
		s += "\n";
	};
	std::snprintf(t, sizeof t, "version %d\n", m_version); s += t;
	std::snprintf(t, sizeof t, "eec %u ef4 %d ef0 %d\n", m_eec, m_ef4, m_ef0); s += t;
	std::snprintf(t, sizeof t, "f00..f06 %u %u %u %u %u %u %u\n", m_f00, m_helpFree, m_f02, m_helpHint, m_helpFree10, m_f05, m_f06);
	s += t;
	std::snprintf(t, sizeof t, "ed8 %d level %d hints %d ee4 %d ee8 %d\n", m_ed8, m_nLevel, m_nHints, m_ee4, m_ee8); s += t;
	line("e68", m_e68, 7);
	line("e84", m_e84, 7);
	line("ea0", m_ea0, 7);
	line("ebc", m_ebc, 7);
	line("f08", m_f08, 10);
	auto bm = [&](const char *k, const ByteMap &m) {
		s += k;
		for (auto &kv : m) { std::snprintf(t, sizeof t, " %u:%u", kv.first, kv.second); s += t; }
		s += "\n";
	};
	auto tm = [&](const char *k, const TimeMap &m) {
		s += k;
		for (auto &kv : m) {
			uint64_t bits;
			std::memcpy(&bits, &kv.second, 8);
			std::snprintf(t, sizeof t, " %u:%016llx", kv.first, (unsigned long long)bits);
			s += t;
		}
		s += "\n";
	};
	bm("d78", m_mapD78); bm("d88", m_mapD88); tm("d98", m_mapD98); tm("da8", m_mapDA8); tm("db8", m_mapDB8);
	s += "dc8";
	for (auto &kv : m_mapDC8) { std::snprintf(t, sizeof t, " %u:%d", kv.first, kv.second); s += t; }
	s += "\n";
	bm("dd8", m_mapDD8); bm("de8", m_mapDE8); bm("df8", m_mapDF8); bm("e08", m_mapE08); bm("e18", m_mapE18);
	bm("e28", m_mapE28); bm("e38", m_mapE38); bm("e48", m_mapE48); bm("e58", m_mapE58);
	return s;
}

// ================================================================ best times
BestTimes &TheBestTimes()
{
	static BestTimes b;
	return b;
}

double BestTimes::Get(uint32_t key) const   // 0x415340
{
	auto it = table.find(key);
	return it == table.end() ? 1e17 : it->second.time;
}

void BestTimes::Set(uint32_t key, const std::string &name, double t)   // 0x4153a0 (+ "new best time" in the log)
{
	table[key] = Rec{name, t};
}

bool BestTimes::Parse(const std::vector<uint8_t> &d)   // the reading part of 0x415530
{
	table.clear();
	size_t p = 0;
	auto rd = [&](void *dst, size_t n) {
		if (p + n > d.size()) return false;
		std::memcpy(dst, d.data() + p, n);
		p += n;
		return true;
	};
	int32_t count;
	if (!rd(&count, 4)) { table.clear(); return false; }
	for (int32_t i = 0; i < count; i++) {
		uint32_t key;
		double t;
		char buf[0x32];
		if (!rd(&key, 4) || !rd(&t, 8) || !rd(buf, 0x32)) { table.clear(); return false; }
		buf[0x31] = 0;
		if (buf[0]) table[key] = Rec{std::string(buf), t};
	}
	return true;
}

bool BestTimes::Load()   // 0x415530 (g_005ba5ac = the install folder: the user root; else the data root's copy)
{
	table.clear();
	loadedFrom.clear();
	std::vector<uint8_t> d;
	for (const char *path : {"user:\\besttime.dat", "data:\\besttime.dat"}) {
		if (os::ReadWhole(path, d)) {
			loadedFrom = path;
			Parse(d);
			return true;
		}
	}
	return false;   // no file: an empty table (every Get is 1e17)
}

std::vector<uint8_t> BestTimes::Serialize(const std::vector<uint8_t> &old) const
{
	std::vector<uint8_t> out;
	int32_t n = (int32_t)table.size();
	auto put = [&](const void *src, size_t k) { out.insert(out.end(), (const uint8_t *)src, (const uint8_t *)src + k); };
	put(&n, 4);
	for (auto &kv : table) {
		put(&kv.first, 4);
		put(&kv.second.time, 8);
		char buf[0x32];
		std::memset(buf, 0, sizeof buf);   // strncpy(buf, name, 0x31) pads with NULs; buf[0x31] = 0
		std::memcpy(buf, kv.second.name.data(), std::min<size_t>(kv.second.name.size(), 0x31));
		put(buf, 0x32);
	}
	if (old.size() > out.size()) out.insert(out.end(), old.begin() + (ptrdiff_t)out.size(), old.end());   // no truncation
	return out;
}

bool BestTimes::Save()   // 0x415960
{
	// the file as it is (the user's copy; before the port has written one, the data root's shipped file, which the
	// original's installer had put in the install folder), with the records written over its start
	std::vector<uint8_t> old;
	if (!os::ReadWhole("user:\\besttime.dat", old) && !os::ReadWhole("data:\\besttime.dat", old)) old.clear();
	std::vector<uint8_t> out = Serialize(old);
	return os::ReplaceFile("user:\\besttime.dat", out.data(), out.size());
}

bool IsTestPlayer(const GameState *g) { return g && g->m_name.size() == 12 && g->m_name.compare(0, 11, "Test Level ") == 0; }

bool MakeTestPlayers()
{
	bool all = true;
	for (int lv = 1; lv <= 7; lv++) {
		GameState g;
		const std::string name = "Test Level " + std::to_string(lv);
		if (os::Exists("user:\\" + GameState::PlyName(name))) continue;
		if (!g.OpenPlayer(name)) { all = false; continue; }
		g.m_nLevel = lv;
		g.m_ee8 = g.m_nHints = 99;
		for (uint32_t type = 0; type < 20; type++) g.m_mapE28[type] = 1;
		g.m_bDirty = 1;
		all = g.Commit() && all;
	}
	return all;
}

} // namespace pb
