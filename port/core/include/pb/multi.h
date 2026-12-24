// pb/multi.h -- the mount table and the files opened through it (src_tu/tu049_multifile.cpp, TU 49):
//   MultiDirectory = CMultiDirectory (vtable 0x5897d4): std::map<int key, member directory>
//   MultiFile      = CMultiFile (vtable 0x589808): opens a name in the members in ASCENDING key order, first wins
// The game's mounts (AppInit 0x441df0, see pb/game_files.h): key 1 the player's Autosave WAD directory while a
// player is open, 4 SCREENS.ROF, 5 PANDORA.ROF, 10 the current directory, 20 the CD directory. So archive members
// shadow loose files, which shadow the CD (FILES_AND_SAVES 1).
#ifndef PB_MULTI_H
#define PB_MULTI_H
#include "pb/file.h"
#include <map>

namespace pb {

class MultiDirectory : public Directory {
public:
	struct Mount {
		Directory *dir = nullptr;
		std::unique_ptr<Directory> owned;   // set when the mount table created the member itself
	};

	MultiDirectory() = default;                                                    // 0x489410
	~MultiDirectory() override;                                                    // 0x489550
	DirKind Kind() const override { return DirKind::Multi; }
	bool Create(const std::string &name, Directory *parent) override;             // 0x489790
	// Opens `name` in every member of the parent table (same key, same kind of directory). Without a table as
	// parent, a single plain directory `name` is mounted at key 1.
	bool Open(const std::string &name, Directory *parent) override;               // 0x489b00
	// slots 2, 3, 4, 10: done in every member; the result is always true (quirk kept).
	bool CreateSubdir(const std::string &name) override;                          // 0x489ea0
	bool DeleteSubdirTree(const std::string &name) override;                      // 0x489ef0
	bool DeleteFile(const std::string &name) override;                            // 0x489f40
	bool Rename(const std::string &from, const std::string &to) override;         // 0x48a050
	// slots 6, 7, 9: only the member with the HIGHEST key is searched (the CD directory in the game).
	std::unique_ptr<FindFile> FindFirst(const std::string &pattern) override;     // 0x489f90
	bool FindNext(FindFile &f) override;                                           // 0x489fc0
	bool Enumerate(const EnumerateFn &fn) override;                                // 0x48a020
	bool Close() override;                                                         // 0x48a0a0

	void AddDir(Directory *dir, int key);                                          // 0x48a130 (not owned; replaces)
	void RemoveDir(int key);                                                       // 0x48a1c0
	void SetName(const std::string &s) { m_name = s; }                            // 0x489e90
	// Name of the first plain member (ascending keys) in which `name` opens as a disk file; "" if none.
	std::string FirstDiskDirName(const std::string &name);                         // 0x489610

	const std::map<int, Mount> &Mounts() const { return m_map; }

private:
	std::map<int, Mount> m_map;            // +0x0c
	MultiDirectory *m_multi = nullptr;     // +0x1c the parent table
};

class MultiFile : public File {
public:
	MultiFile() = default;                                                         // 0x48a220
	~MultiFile() override;                                                         // 0x48a260
	bool ReadRaw(void *buf, uint32_t n) override;                                  // 0x48a730 (the member's dispatch: unpacks)
	bool WriteRaw(const void *buf, uint32_t n) override;                           // 0x48a770
	// Creates `name` in every plain (and, later, WAD) member, closes them, then opens it.
	bool Create(const std::string &name, Directory *parent) override;             // 0x48a2d0
	bool Open(const std::string &name, Directory *parent, bool readOnly) override;   // 0x48a4c0
	bool Close() override;                                                         // 0x48a710
	bool Delete() override;                                                        // 0x48a720
	uint32_t Tell() override;                                                      // 0x48a7a0
	uint32_t Size() override;                                                      // 0x48a7b0
	bool Seek(int32_t off, int origin) override;                                   // 0x48a7c0
	bool IsOpen() override;                                                        // 0x48a7e0
	bool Rename(const std::string &newName) override;                              // 0x48a7f0 (in every other member too)
	Directory *Parent() override { return m_dir; }                                 // 0x48a910
	uint8_t ReadByteAt(int32_t pos) override;                                      // 0x48a920
	std::unique_ptr<File> CreateTempSibling() override;                            // 0x48a930
	bool ReadLine(std::string &out, int maxLen) override;                          // 0x48a940
	bool WriteString(const std::string &s) override;                               // 0x48a960
	std::string Name() override;                                                   // 0x48a970

	// port accessors: the member file that was opened and the directory it came from
	File *Inner() const { return m_pFile.get(); }
	Directory *Source() const { return m_pFile ? m_pFile->Parent() : nullptr; }
	Directory *SourceDir() const { return m_source; }

private:
	MultiDirectory *m_dir = nullptr;       // +0x50
	std::unique_ptr<File> m_pFile;         // +0x54
	Directory *m_source = nullptr;         // PORT: the member that served the file (a ROF file has no parent)
};

// PORT helper (not in the original): open "A\B\C" one level at a time, as the game does by hand (for example
// LaunchPuzzle 0x4267e0, the screen framework's "screens" directory). `chain` receives the opened tables.
bool OpenNested(MultiDirectory &root, const std::string &dirPath, std::vector<std::unique_ptr<MultiDirectory>> &chain);

} // namespace pb
#endif
