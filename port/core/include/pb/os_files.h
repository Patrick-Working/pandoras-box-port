// pb/os_files.h -- the only place the port touches the host file system.
// Replaces the Win32 file calls of the original (CreateFileA, ReadFile, WriteFile, SetFilePointer, DeleteFileA,
// FindFirstFile/FindNextFile, CreateDirectoryA, RemoveDirectoryA, CRT rename, GetTempFileNameA; FILES_REMAINDER 2.3).
// Built on std::filesystem and stdio, so it compiles unchanged for Windows, Android, Linux, macOS and Emscripten.
//
// Game paths are Windows-1252 byte strings with backslashes. They are resolved here:
//  * A first component "<name>:" names a registered root ("user:" = the writable root, "data:" = the read-only
//    data root). The original used absolute host paths (GetCurrentDirectoryA, the CDROMDIR registry value); the port
//    keeps host paths out of game strings, so a game path never depends on where the data lives.
//  * Otherwise an absolute host path (tests, tools) is used as is; a relative path is relative to the "current
//    root" (the original's process current directory, which the port maps to the user root).
//  * Each component is matched case-insensitively (Windows-1252 rules) against the existing entries, so the
//    upper-case CD names resolve on case-sensitive file systems (Android, Linux).
//  * Nothing under a read-only root is ever opened for writing, created, renamed or deleted.
#ifndef PB_OS_FILES_H
#define PB_OS_FILES_H
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace pb {
namespace os {

void SetRoot(const std::string &name, const std::filesystem::path &native, bool readOnly);
void SetCurrentRoot(const std::string &name);
void ClearRoots();
// Test switch: resolve every component by scanning its directory, as on a case-sensitive file system.
void SetForceCaseScan(bool on);

struct Resolved {
	std::filesystem::path path;   // host path (case-corrected where an entry exists)
	bool readOnly = false;        // lies under a read-only root
	bool ok = false;              // the path could be formed (a named root exists, etc.)
};
Resolved Resolve(const std::string &gamePath);

enum class OpenMode {
	ReadOnly,            // OPEN_EXISTING, GENERIC_READ
	ReadWrite,           // OPEN_EXISTING, GENERIC_READ | GENERIC_WRITE
	ReadWriteAlways,     // OPEN_ALWAYS: open, or create when missing; never truncates
	CreateAlways,        // CREATE_ALWAYS: create or truncate
};

// A host file handle (64-bit positions inside; the game layer above keeps the original's 32-bit positions).
class OsFile {
public:
	OsFile() = default;
	~OsFile() { Close(); }
	OsFile(const OsFile &) = delete;
	OsFile &operator=(const OsFile &) = delete;
	bool Open(const std::string &gamePath, OpenMode mode);
	void Close();
	bool IsOpen() const { return m_f != nullptr; }
	size_t Read(void *buf, size_t n);          // bytes actually read (ReadFile's count)
	size_t Write(const void *buf, size_t n);
	// SetFilePointer: returns the new position, or -1 on failure (the position is then unchanged).
	int64_t Seek(int64_t off, int origin);
private:
	std::FILE *m_f = nullptr;
	bool m_lastWrite = false;     // stdio needs a seek between a write and a read
};

bool Exists(const std::string &gamePath, bool *isDir = nullptr);
bool CreateDir(const std::string &gamePath);      // CreateDirectoryA: fails when it exists
bool RemoveDir(const std::string &gamePath);      // RemoveDirectoryA: only empty directories
bool DeleteFile(const std::string &gamePath);     // DeleteFileA
bool Rename(const std::string &from, const std::string &to);   // CRT rename on Windows: fails when `to` exists

// PORT (M6, the save files): the whole file in memory; and its ATOMIC replacement: the bytes go to a temporary sibling
// ("<name>.pbnew"), which is flushed, closed and renamed over the target in one step (MoveFileEx REPLACE_EXISTING on
// Windows, rename(2) elsewhere), so a crash leaves the old or the new file, never a part of one.
bool ReadWhole(const std::string &gamePath, std::vector<uint8_t> &out);
bool ReplaceFile(const std::string &gamePath, const void *data, size_t n);
// rename `from` over `to` in one step (an existing `to` is replaced atomically)
bool MoveReplace(const std::string &from, const std::string &to);
bool IsWritable(const std::string &gamePath);   // under a writable root
// PORT13 TEST HOOK (pb_m13_test --saves): a process killed in the middle of a save. SetKillAt(N) counts the steps of the following
// ReplaceFile / MoveReplace calls (ReplaceFile: 1 the temporary created, 2 half of the bytes written and flushed, 3 all written and
// flushed, 4 closed, 5 renamed over the target; MoveReplace: 1 before the rename, 2 renamed); right after step N the "process is
// dead": that call and every later write through ReplaceFile / MoveReplace / DeleteFile / OsFile::Write does nothing and fails, so
// the disk stays as the kill left it. SetKillAt(0) ends it (and the count). KillSteps() = the steps counted so far.
void SetKillAt(int step);
int KillSteps();
bool Killed();

struct DirEntry {
	std::string name;   // Windows-1252
	bool isDir = false;
};
// FindFirstFile(dir\pattern) / FindNextFile: matching entries, "." and ".." first for a sub-directory, then the
// names sorted case-insensitively (NTFS order). Returns false when the directory cannot be read or nothing matches.
bool List(const std::string &dirGamePath, const std::string &pattern, std::vector<DirEntry> &out);

// GetTempFileNameA(dir, prefix, 0): creates an empty, uniquely named "<prefix>XXXX.tmp" in dir; returns its name.
bool CreateTempFile(const std::string &dirGamePath, const std::string &prefix, std::string &outName);

} // namespace os
} // namespace pb
#endif
