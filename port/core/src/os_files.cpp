// os_files.cpp -- host file system access for the port (see pb/os_files.h).
#include "pb/os_files.h"
#include "pb/text.h"
#include <algorithm>
#include <cctype>
#include <system_error>
#ifdef _WIN32
// the one Win32 call of the core: an atomic replacing rename (no <windows.h> in the core)
extern "C" __declspec(dllimport) int __stdcall MoveFileExW(const wchar_t *from, const wchar_t *to, unsigned long flags);
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace pb {
namespace os {

namespace {

struct Root {
	std::string name;     // upper case, without the ':'
	fs::path path;
	bool readOnly;
};

std::vector<Root> g_roots;
std::string g_currentRoot;
bool g_forceScan = false;
int g_killAt = 0, g_killSteps = 0;   // PORT13 test hook (SetKillAt)
bool g_dead = false;

const Root *FindRoot(const std::string &name)
{
	for (const Root &r : g_roots)
		if (EqualNoCase(r.name, name)) return &r;
	return nullptr;
}

fs::path ToNative(const std::string &component) { return fs::path(Cp1252ToUtf16(component)); }

std::string FromNative(const fs::path &p) { return Utf16ToCp1252(p.u16string()); }

// One path component below `base`, matched case-insensitively against what exists (exact spelling preferred).
fs::path Child(const fs::path &base, const std::string &comp)
{
	fs::path exact = base / ToNative(comp);
	std::error_code ec;
	if (!g_forceScan && fs::exists(exact, ec))
		return exact;
	fs::path folded;
	for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
		std::string name = FromNative(it->path().filename());
		if (name == comp) return it->path();
		if (folded.empty() && EqualNoCase(name, comp)) folded = it->path();
	}
	return folded.empty() ? exact : folded;
}

bool IsHostAbsolute(const std::string &p)
{
	if (p.size() >= 1 && (p[0] == '/' || p[0] == '\\')) return true;
	return p.size() >= 2 && p[1] == ':' && std::isalpha((unsigned char)p[0]);
}

bool UnderReadOnlyRoot(const fs::path &p)
{
	std::string s = FromNative(p.lexically_normal());
	for (const Root &r : g_roots) {
		if (!r.readOnly) continue;
		std::string rs = FromNative(r.path.lexically_normal());
		if (s.size() >= rs.size() && EqualNoCase(s.substr(0, rs.size()), rs)
			&& (s.size() == rs.size() || s[rs.size()] == '/' || s[rs.size()] == '\\'))
			return true;
	}
	return false;
}

} // namespace

void SetRoot(const std::string &name, const fs::path &native, bool readOnly)
{
	for (Root &r : g_roots)
		if (EqualNoCase(r.name, name)) { r.path = native; r.readOnly = readOnly; return; }
	g_roots.push_back(Root{UpperCp1252(name), native, readOnly});
}

void SetCurrentRoot(const std::string &name) { g_currentRoot = name; }
void ClearRoots() { g_roots.clear(); g_currentRoot.clear(); }
void SetForceCaseScan(bool on) { g_forceScan = on; }

Resolved Resolve(const std::string &gamePath)
{
	Resolved r;
	std::vector<std::string> parts = SplitGamePath(gamePath);
	size_t i = 0;
	fs::path base;
	if (!parts.empty() && parts[0].size() > 2 && parts[0].back() == ':') {
		const Root *root = FindRoot(parts[0].substr(0, parts[0].size() - 1));
		if (!root) return r;                     // unknown named root
		base = root->path;
		r.readOnly = root->readOnly;
		i = 1;
	} else if (IsHostAbsolute(gamePath)) {
		if (gamePath.size() >= 2 && gamePath[1] == ':') {
			base = ToNative(parts[0] + "\\");
			i = 1;
		} else {
			base = fs::path("/");
		}
	} else if (!g_currentRoot.empty()) {
		const Root *root = FindRoot(g_currentRoot);
		if (!root) return r;
		base = root->path;
		r.readOnly = root->readOnly;
	} else {
		std::error_code ec;
		base = fs::current_path(ec);
	}
	for (; i < parts.size(); i++) {
		if (parts[i] == ".") continue;
		if (parts[i] == "..") { base = base.parent_path(); continue; }
		base = Child(base, parts[i]);
	}
	r.path = base;
	r.readOnly = r.readOnly || UnderReadOnlyRoot(base);
	r.ok = true;
	return r;
}

bool OsFile::Open(const std::string &gamePath, OpenMode mode)
{
	Close();
	Resolved r = Resolve(gamePath);
	if (!r.ok) return false;
	if (r.readOnly && mode != OpenMode::ReadOnly) return false;   // access denied, as on a CD
	std::error_code ec;
	bool exists = fs::exists(r.path, ec);
	if (exists && fs::is_directory(r.path, ec)) return false;      // CreateFileA cannot open a directory
	const char *m = nullptr;
	switch (mode) {
	case OpenMode::ReadOnly: if (!exists) return false; m = "rb"; break;
	case OpenMode::ReadWrite: if (!exists) return false; m = "r+b"; break;
	case OpenMode::ReadWriteAlways: m = exists ? "r+b" : "w+b"; break;
	case OpenMode::CreateAlways: m = "w+b"; break;
	}
#ifdef _WIN32
	std::wstring wm(m, m + std::char_traits<char>::length(m));
	m_f = _wfopen(r.path.c_str(), wm.c_str());
#else
	m_f = std::fopen(r.path.c_str(), m);
#endif
	m_lastWrite = false;
	return m_f != nullptr;
}

void OsFile::Close()
{
	if (m_f) std::fclose(m_f);
	m_f = nullptr;
}

static int64_t TellOf(std::FILE *f)
{
#ifdef _WIN32
	return _ftelli64(f);
#else
	return (int64_t)ftello(f);
#endif
}

static int SeekTo(std::FILE *f, int64_t off, int whence)
{
#ifdef _WIN32
	return _fseeki64(f, off, whence);
#else
	return fseeko(f, (off_t)off, whence);
#endif
}

size_t OsFile::Read(void *buf, size_t n)
{
	if (!m_f) return 0;
	if (m_lastWrite) { SeekTo(m_f, 0, SEEK_CUR); m_lastWrite = false; }   // stdio: a seek between write and read
	return std::fread(buf, 1, n, m_f);
}

size_t OsFile::Write(const void *buf, size_t n)
{
	if (!m_f || g_dead) return 0;   // (g_dead: the PORT13 test hook's killed process)
	if (!m_lastWrite) { SeekTo(m_f, 0, SEEK_CUR); m_lastWrite = true; }
	return std::fwrite(buf, 1, n, m_f);
}

int64_t OsFile::Seek(int64_t off, int origin)
{
	if (!m_f) return -1;
	int64_t target;
	if (origin == 0) target = off;
	else if (origin == 1) target = TellOf(m_f) + off;
	else {
		int64_t cur = TellOf(m_f);
		if (SeekTo(m_f, 0, SEEK_END) != 0) return -1;
		target = TellOf(m_f) + off;
		SeekTo(m_f, cur, SEEK_SET);
	}
	if (target < 0) return -1;                         // SetFilePointer refuses a negative position
	if (SeekTo(m_f, target, SEEK_SET) != 0) return -1;
	return target;
}

bool Exists(const std::string &gamePath, bool *isDir)
{
	Resolved r = Resolve(gamePath);
	std::error_code ec;
	if (!r.ok || !fs::exists(r.path, ec)) return false;
	if (isDir) *isDir = fs::is_directory(r.path, ec);
	return true;
}

bool CreateDir(const std::string &gamePath)
{
	if (g_dead) return false;   // (the PORT13 test hook's killed process)
	Resolved r = Resolve(gamePath);
	if (!r.ok || r.readOnly) return false;
	std::error_code ec;
	return fs::create_directory(r.path, ec) && !ec;    // false when it already exists, like CreateDirectoryA
}

bool RemoveDir(const std::string &gamePath)
{
	Resolved r = Resolve(gamePath);
	std::error_code ec;
	if (!r.ok || r.readOnly || !fs::is_directory(r.path, ec)) return false;
	return fs::remove(r.path, ec) && !ec;              // fails on a non-empty directory
}

bool DeleteFile(const std::string &gamePath)
{
	if (g_dead) return false;   // (the PORT13 test hook's killed process)
	Resolved r = Resolve(gamePath);
	std::error_code ec;
	if (!r.ok || r.readOnly || !fs::is_regular_file(r.path, ec)) return false;
	return fs::remove(r.path, ec) && !ec;
}

bool ReadWhole(const std::string &gamePath, std::vector<uint8_t> &out)
{
	out.clear();
	OsFile f;
	if (!f.Open(gamePath, OpenMode::ReadOnly)) return false;
	int64_t n = f.Seek(0, 2);
	if (n < 0 || f.Seek(0, 0) != 0) return false;
	out.resize((size_t)n);
	return n == 0 || f.Read(out.data(), (size_t)n) == (size_t)n;
}

// PORT13: the name an existing file has in its folder (spelling on the disk). The original writes a player archive IN PLACE
// (CDiskFile OPEN_ALWAYS), so the file keeps the name it has; the port's replacing rename would give it the game's spelling on a
// case-insensitive file system. The rename goes onto the existing spelling (a new file gets the game's spelling).
static fs::path ExistingSpelling(const fs::path &p)
{
	std::error_code ec;
	if (!fs::exists(p, ec)) return p;
	std::string want = FromNative(p.filename());
	fs::path folded;
	for (fs::directory_iterator it(p.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
		std::string name = FromNative(it->path().filename());
		if (name == want) return it->path();
		if (folded.empty() && EqualNoCase(name, want)) folded = it->path();
	}
	return folded.empty() ? p : folded;
}

static bool MoveOver(const fs::path &from, const fs::path &toGiven)
{
	fs::path to = ExistingSpelling(toGiven);
#ifdef _WIN32
	// MOVEFILE_REPLACE_EXISTING (1) | MOVEFILE_WRITE_THROUGH (8)
	return MoveFileExW(from.c_str(), to.c_str(), 1 | 8) != 0;
#else
	std::error_code ec;
	fs::rename(from, to, ec);   // rename(2): replaces atomically
	return !ec;
#endif
}

// PORT13 test hook (pb/os_files.h SetKillAt): the steps of the atomic replacement; right after step g_killAt the process is "dead"
namespace {
bool KillStep()   // true: the process died at this step (nothing more is written)
{
	if (!g_killAt) return false;
	if (++g_killSteps == g_killAt) g_dead = true;
	return g_dead;
}
} // namespace
void SetKillAt(int step) { g_killAt = step; g_killSteps = 0; g_dead = false; }
int KillSteps() { return g_killSteps; }
bool Killed() { return g_dead; }

bool ReplaceFile(const std::string &gamePath, const void *data, size_t n)
{
	if (g_dead) return false;
	Resolved r = Resolve(gamePath);
	if (!r.ok || r.readOnly) return false;
	fs::path tmp = r.path;
	tmp += ToNative(".pbnew");
	std::FILE *f = nullptr;
#ifdef _WIN32
	f = _wfopen(tmp.c_str(), L"wb");
#else
	f = std::fopen(tmp.c_str(), "wb");
#endif
	if (!f) return false;
	if (KillStep()) { std::fclose(f); return false; }   // (test hook) killed: the empty temporary stays
	size_t half = n / 2;
	bool ok = (half == 0 || std::fwrite(data, 1, half, f) == half) && std::fflush(f) == 0;
	if (KillStep()) { std::fclose(f); return false; }   // (test hook) killed: half of the bytes in the temporary
	ok = ok && (n == half || std::fwrite((const uint8_t *)data + half, 1, n - half, f) == n - half) && std::fflush(f) == 0;
#ifndef _WIN32
	ok = ok && fsync(fileno(f)) == 0;
#endif
	if (KillStep()) { std::fclose(f); return false; }   // (test hook) killed: the whole temporary, not closed
	ok = std::fclose(f) == 0 && ok;
	if (KillStep()) return false;                       // (test hook) killed: the temporary closed, not renamed
	std::error_code ec;
	if (!ok || !MoveOver(tmp, r.path)) {
		fs::remove(tmp, ec);
		return false;
	}
	if (KillStep()) return false;                       // (test hook) killed right after the rename
	return true;
}

bool MoveReplace(const std::string &from, const std::string &to)
{
	if (g_dead) return false;
	Resolved a = Resolve(from), b = Resolve(to);
	std::error_code ec;
	if (!a.ok || !b.ok || a.readOnly || b.readOnly || !fs::is_regular_file(a.path, ec)) return false;
	if (KillStep()) return false;
	bool ok = MoveOver(a.path, b.path);
	if (KillStep()) return false;
	return ok;
}

bool IsWritable(const std::string &gamePath)
{
	Resolved r = Resolve(gamePath);
	return r.ok && !r.readOnly;
}

bool Rename(const std::string &from, const std::string &to)
{
	if (g_dead) return false;   // (the PORT13 test hook's killed process)
	Resolved a = Resolve(from), b = Resolve(to);
	std::error_code ec;
	if (!a.ok || !b.ok || a.readOnly || b.readOnly) return false;
	if (!fs::exists(a.path, ec) || fs::exists(b.path, ec)) return false;   // MSVC rename never replaces
	fs::rename(a.path, b.path, ec);
	return !ec;
}

bool List(const std::string &dirGamePath, const std::string &pattern, std::vector<DirEntry> &out)
{
	out.clear();
	Resolved r = Resolve(dirGamePath);
	std::error_code ec;
	if (!r.ok || !fs::is_directory(r.path, ec)) return false;
	std::vector<DirEntry> names;
	for (fs::directory_iterator it(r.path, ec), end; !ec && it != end; it.increment(ec)) {
		DirEntry e;
		e.name = FromNative(it->path().filename());
		std::error_code ec2;
		e.isDir = it->is_directory(ec2);
		if (WildcardMatch(pattern, e.name)) names.push_back(e);
	}
	std::sort(names.begin(), names.end(),
		[](const DirEntry &a, const DirEntry &b) { return CompareNoCase(a.name, b.name) < 0; });
	// FindFirstFile reports "." and ".." for every directory except a volume root
	fs::path abs = fs::absolute(r.path, ec);
	if (abs.has_relative_path()) {
		for (const char *dot : {".", ".."})
			if (WildcardMatch(pattern, dot)) out.push_back(DirEntry{dot, true});
	}
	out.insert(out.end(), names.begin(), names.end());
	return !out.empty();
}

bool CreateTempFile(const std::string &dirGamePath, const std::string &prefix, std::string &outName)
{
	static unsigned s_next = 1;
	static const char hex[] = "0123456789ABCDEF";
	for (unsigned tries = 0; tries < 0x10000; tries++) {
		unsigned u = (s_next++ & 0xFFFF);
		if (u == 0) continue;
		std::string name = prefix.substr(0, 3);
		for (int s = 12; s >= 0; s -= 4) name.push_back(hex[(u >> s) & 0xF]);
		name += ".TMP";
		std::string full = dirGamePath.empty() ? name : dirGamePath + "\\" + name;
		if (Exists(full)) continue;
		OsFile f;
		if (!f.Open(full, OpenMode::CreateAlways)) return false;
		outName = name;
		return true;
	}
	return false;
}

} // namespace os
} // namespace pb
