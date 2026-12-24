// pb/wad.h -- the WAD archive of 1 KB blocks: the player archives r<name>.ply / r<name>.bly (and the developer archives
// pandora.fs / screen.fs, not shipped). Port of TU 52 / 50 / 53 (src_tu/tu052_wadtab.cpp, tu050_waddir.cpp,
// tu053_subfile.cpp):
//   WadArchive    = CWadTab (no RTTI, 0x430 bytes; block 0 of the archive at +0x30)
//   WadDirectory  = CWADDirectory (vtable 0x58987c)
//   SubFile       = CSubFile (vtable 0x589950), a file inside the archive
//
// Format (confirmed on the retail game's own files, docs/PORT_M6.md "Q1"; all little-endian):
//   block n at offset n * 0x400
//   block 0  +0x0c freeHead (free-block list, each free block's first u32 = next)  +0x10 rootBlock  +0x14 nextBlock
//            (= blocks in the file); every other byte is whatever the game's memory held (written whole, never read)
//   directory block: u32 next; 12 entries of 0x55 bytes: name[0x40], u32 indexBlock, u32 firstBlock, u32 lastBlock,
//            u32 length, u32 flags (bit 0 directory), u8 free (1 = free slot)
//   data block: u32 next; 0x3fc data bytes
//   index block (no game path writes one): u32 next; u32 count (first block only); ids
//
// PORT: the archive is held as an image in memory (the original: a 50-block write cache over the open file, or none);
// Flush / Close write the whole image to the host file in ONE atomic replacement (pb::os::ReplaceFile), so a crash
// leaves either the old or the new archive, never a mix. The bytes written are the bytes the original writes; where the
// original wrote uninitialised memory (block 0 outside its three words, the unused parts of free directory slots of a
// newly made directory block) the port writes zeros, and keeps whatever an existing file holds there.
#ifndef PB_WAD_H
#define PB_WAD_H
#include "pb/file.h"
#include <cstdint>
#include <string>
#include <vector>

namespace pb {

enum : uint32_t { kWadBlock = 0x400, kWadData = 0x3fc, kWadEntry = 0x55, kWadSlots = 12 };

// One directory entry (the first 0x54 bytes of a slot; the 0x55th is the free byte).
struct WadEntry {
	char name[0x40] = {};
	uint32_t indexBlock = 0;   // +0x40
	uint32_t firstBlock = 0;   // +0x44
	uint32_t lastBlock = 0;    // +0x48
	uint32_t length = 0;       // +0x4c
	uint32_t flags = 0;        // +0x50 bit 0 = directory
	void Get(const uint8_t *p);
	void Put(uint8_t *p) const;
};

class WadDirectory;
class SubFile;

class WadArchive {
public:
	WadArchive();                                                               // 0x48f650
	virtual ~WadArchive();                                                      // 0x48f6f0
	WadArchive(const WadArchive &) = delete;
	WadArchive &operator=(const WadArchive &) = delete;

	// 0x48f7c0: the host file opened or created WITHOUT truncation (CDiskFile::Create = OPEN_ALWAYS), block 0 and an
	// empty root directory (block 1) written, nextBlock 2. `cacheBlocks` is kept for the record (0 or 0x32).
	// PORT: fresh = start from an empty file (BackupToBly: the original deleted the old .bly first; the port replaces it
	// only when the new one is complete)
	WadDirectory *Create(const std::string &gamePath, int cacheBlocks, bool fresh = false);
	// 0x48f930: block 0 read; the root directory opened. readOnly: the original's q flag (0 everywhere in the game);
	// a file that cannot be written is opened read-only either way (CDiskFile::Open's fallback).
	WadDirectory *Open(const std::string &gamePath, int cacheBlocks, bool readOnly);
	bool Close();                                                               // 0x48ff10
	bool IsOpen() const { return m_open; }                                      // 0x48ff00
	// 0x48ecf0 Flush(0): the cached blocks to the file. PORT: the image to the host file (atomic replacement).
	bool Flush();
	WadDirectory *Root() { return m_root; }
	bool IsReadOnly() const { return m_readOnly; }

	// block level (0x48fd40 ReadBlock, 0x48fe00 WriteBlock, 0x48fa90 AllocBlock, 0x48eca0 AllocZeroedBlock,
	// 0x48fcc0 FreeBlock)
	bool ReadBlock(void *blk, uint32_t id);
	bool WriteBlock(const void *blk, uint32_t id);
	uint32_t AllocBlock();
	uint32_t AllocZeroedBlock();
	bool FreeBlock(uint32_t id);
	uint32_t RootBlock() const { return Hdr(4); }
	uint32_t NextBlock() const { return Hdr(5); }
	uint32_t FreeHead() const { return Hdr(3); }
	const std::vector<uint8_t> &Image() const { return m_image; }
	const std::string &Path() const { return m_path; }

	// the open-object list (0x48f260 CloseObjectsOf, 0x48f2d0 .. 0x48f5d0)
	void RegisterFile(SubFile *f, const void *owner);
	void UnregisterFile(SubFile *f);
	void RegisterDirectory(WadDirectory *d, const void *owner);
	void UnregisterDirectory(WadDirectory *d);
	bool CloseObjectsOf(const void *owner);
	bool CloseOpenObject(const std::string &name, const void *owner);
	SubFile *FindOpenFile(const std::string &name, const void *owner);
	WadDirectory *FindOpenDirectory(const std::string &name, const void *owner);

	// test hook: the number of times the image went to the host file
	int Commits() const { return m_commits; }
	// EVT2, for the event log: the original's CDiskFile (Create 0x48e3b0 / Open 0x48e4f0, src_tu/tu051_diskfile.cpp) opens the
	// archive's host file read / write with share mode 0 and keeps it open until Close 0x48ff10, so nobody else can read it
	// meanwhile (the test hook's file poll sees it only after the close). The port holds the bytes in memory; this tells whether
	// an archive of the given host path is open writable now (the read-only fallback shares reading, as CDiskFile's).
	static bool HeldOpen(const std::string &hostPath);

protected:
	uint32_t Hdr(int word) const;
	void SetHdr(int word, uint32_t v);
	bool WriteHeader();                     // WriteBlock(&m_header, 0)

	uint8_t m_header[kWadBlock];            // +0x30 block 0
	bool m_headerDirty = false;             // +0x08

private:
	struct OpenObj { bool isFile; SubFile *file; WadDirectory *dir; const void *owner; };
	std::string m_path;
	std::vector<uint8_t> m_image;           // PORT: the file's bytes
	bool m_open = false, m_readOnly = false, m_changed = false;
	int m_commits = 0;
	WadDirectory *m_root = nullptr;         // +0x04 (owned)
	std::vector<OpenObj> m_objs;            // +0x20
};

class WadDirectory : public Directory {
public:
	WadDirectory() = default;                                                   // 0x48b4d0
	~WadDirectory() override;                                                   // 0x48b5d0
	DirKind Kind() const override { return DirKind::Wad; }
	bool Create(const std::string &name, Directory *parent) override;          // slot 0, 0x48b710 (also reuses: replaces)
	bool Open(const std::string &name, Directory *parent) override;            // slot 1, 0x48b900 (must carry flag 1)
	bool CreateSubdir(const std::string &) override { return false; }          // slot 2, 0x48b5c0
	bool DeleteSubdirTree(const std::string &name) override;                   // slot 3, 0x48c500
	bool DeleteFile(const std::string &name) override;                         // slot 4, 0x48c5e0 (files and empty dirs)
	bool IsOpen() override { return m_tab != nullptr; }                        // slot 5, 0x48c6e0
	std::unique_ptr<FindFile> FindFirst(const std::string &pattern) override;  // slot 6, 0x48cfc0 (pattern ignored)
	bool FindNext(FindFile &f) override;                                        // slot 7, 0x48d040
	bool Enumerate(const EnumerateFn &fn) override;                             // slot 9, 0x48ced0 (returns false)
	bool Rename(const std::string &from, const std::string &to) override;      // slot 10, 0x48cc10
	bool Close() override;                                                      // slot 11, 0x48c6f0
	std::unique_ptr<Directory> NewSibling() override { return std::unique_ptr<Directory>(new WadDirectory); }
	std::unique_ptr<File> NewMemberFile() override;

	bool CreateRoot(WadArchive *tab, uint32_t blk);                             // 0x48b9a0
	bool OpenRoot(WadArchive *tab, uint32_t blk);                               // 0x48bb10
	// 0x48bb90 FindEntry: the first block of `name` (0 when absent)
	uint32_t FindEntry(const std::string &name, WadEntry *out);
	bool StoreEntry(const std::string &name, const WadEntry &e);                // 0x48bbd0
	bool GetEntry(const std::string &name, WadEntry *out);                      // 0x48bc80
	// 0x48c9e0 (equivalent row): an existing entry is deleted first; a new entry takes the first free slot (else a new
	// directory block is chained), gets one zeroed data block; returns that block (0 = failure)
	uint32_t FindOrCreateEntry(const std::string &name, WadEntry *out);
	uint32_t FirstBlock() const { return m_firstBlock; }
	const std::string &Path() const { return m_path; }
	WadArchive *Tab() const { return m_tab; }
	bool ReadOnly() const { return m_readOnly; }

private:
	friend class WadArchive;
	friend class WadFindFile;
	int ScanEntry(const std::string &name, uint8_t *blk, unsigned *idx, uint32_t *blkId, WadEntry *ent);   // 0x48d2c0
	bool DeleteContents(WadDirectory *dir);                                     // 0x48be00
	static void ClearDirBlock(uint8_t *b);                                      // 0x48bb60

	WadArchive *m_tab = nullptr;           // +0x0c
	uint32_t m_firstBlock = 0;             // +0x10
	WadDirectory *m_parentWad = nullptr;   // +0x14
	std::string m_path;                    // +0x18 (the name in the parent)
	bool m_created = false, m_readOnly = false;
};

class SubFile : public File {
public:
	SubFile() = default;                                                        // 0x490350
	~SubFile() override;                                                        // 0x4903d0
	bool ReadRaw(void *buf, uint32_t n) override;                               // slot 1, 0x490a50
	bool WriteRaw(const void *buf, uint32_t n) override;                        // slot 2, 0x490b90
	bool Create(const std::string &name, Directory *parent) override;          // slot 8, 0x490440
	bool Open(const std::string &name, Directory *parent, bool readOnly) override;   // slot 9, 0x490610
	bool Close() override;                                                      // slot 10, 0x4908f0
	bool Delete() override;                                                     // slot 11, 0x490850
	bool Seek(int32_t off, int origin) override;                                // slot 17, 0x491200 (equivalent row)
	bool IsOpen() override { return m_firstBlock != 0; }                        // slot 18, 0x4913a0
	bool Rename(const std::string &newName) override;                          // slot 19, 0x4913b0
	std::unique_ptr<File> CreateTempSibling() override { return nullptr; }      // slot 22: no-op 0x4254b0
	// PORT: the current block and (when the length changed) the directory entry written now, as Close would write them
	// later; GameState::Save calls it so that the archive on the disk is complete after every Save (the original kept
	// both in memory until the file was closed: a crash lost them)
	bool Sync();
	uint32_t Length() const { return m_len; }
	uint32_t FirstBlock() const { return m_firstBlock; }

private:
	bool LoadIndex();                       // slot 29, 0x490d30 (equivalent row)
	bool SaveIndex();                       // slot 30, 0x490f50
	void AppendBlockId(uint32_t blk);       // 0x491150

	WadArchive *m_tab = nullptr;            // +0x50
	WadDirectory *m_wad = nullptr;          // +0x54
	uint32_t m_firstBlock = 0, m_lastBlock = 0, m_len = 0;   // +0x58.. (m_nFirstBlock, m_nLastBlock, m_len)
	uint32_t m_cur = 0;                     // offset in the current block's data
	uint32_t m_curBlock = 0;                // m_nCurBlock
	uint8_t m_blk[kWadBlock] = {};          // +0x64: u32 next (m_blkid) + 0x3fc data
	bool m_dirty = false, m_lenChanged = false, m_indexDirty = false;
	std::vector<uint32_t> m_index;          // m_arr / m_cnt (m_cap = capacity)
	bool m_hasIndex = false;                // m_arr != 0
	uint32_t Next() const;
	void SetNext(uint32_t v);
};

} // namespace pb
#endif
