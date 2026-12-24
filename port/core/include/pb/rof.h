// pb/rof.h -- the read-only ROF archive (PANDORA.ROF, SCREENS.ROF; FILES_AND_SAVES 3.1):
//   RofDirectory = CROFDirectory (vtable 0x5899d0, src_tu/tu054_rofdir.cpp)
//   RofFile      = CROFFile (vtable 0x589a14, src_tu/tu055_roffile.cpp)
// Directory block at offset O (the root at 0): u32 count, u32 namesLen, count x { u32 offset, u32 length, u32 flags
// (bit 0 = directory), u32 nameLen, u32 nameOff }, namesLen bytes of NUL-terminated names. Offsets are absolute.
// Lookup is one level at a time: the caller opens LEVEL.01.MAUI, then CITY.06.CAIRO, ... (CMultiDirectory::Open).
#ifndef PB_ROF_H
#define PB_ROF_H
#include "pb/file.h"
#include <map>

namespace pb {

struct RofEntry {
	uint32_t offset = 0;   // member data, or the sub-directory's own block
	uint32_t length = 0;   // 0 for a directory
	uint32_t flags = 0;    // bit 0 = directory
	uint32_t nameLen = 0;  // strlen + 1 (not used by the code)
	uint32_t nameOff = 0;  // into the name block
};

class RofDirectory : public Directory {
public:
	RofDirectory() = default;                                                      // 0x491490
	~RofDirectory() override;                                                      // 0x4915d0
	DirKind Kind() const override { return DirKind::Rof; }
	bool Create(const std::string &, Directory *) override { return false; }      // slot 0, 0x4254a0
	// slot 1: with a ROF parent, `name` is looked up in it; without a parent, `name` is the archive's disk path.
	bool Open(const std::string &name, Directory *parent) override;               // 0x4916c0
	bool IsOpen() override { return !m_path.empty(); }                            // 0x491b40
	std::unique_ptr<FindFile> FindFirst(const std::string &pattern) override;     // 0x491b50 (pattern ignored)
	bool FindNext(FindFile &f) override;                                           // 0x491c20
	bool Close() override;                                                         // 0x491cb0

	// The name is upper-cased (CStr::MakeUpper = CharUpperA, Windows-1252) and looked up among the stored names;
	// the directory flag is not checked.
	bool Lookup(const std::string &name, RofEntry &out) const;                    // 0x491a30

	std::unique_ptr<Directory> NewSibling() override { return std::unique_ptr<Directory>(new RofDirectory); }
	std::unique_ptr<File> NewMemberFile() override;

	// port accessors (tests, tools)
	File *ArchiveFile() const { return m_file; }
	uint32_t BlockOffset() const { return m_off; }
	uint32_t Count() const { return m_count; }
	uint32_t NamesLen() const { return m_nameLen; }
	const RofEntry &Entry(uint32_t i) const { return m_ents[i]; }
	std::string EntryName(uint32_t i) const;

private:
	void BuildNameMap();                                                           // 0x491e00
	void RemoveChild(RofDirectory *d);                                             // 0x491c60

	std::string m_path;                         // +0x0c
	std::map<std::string, RofEntry> m_names;    // +0x10 stored name -> entry (a later duplicate replaces)
	std::vector<RofEntry> m_ents;               // +0x20
	RofDirectory *m_rof = nullptr;              // +0x24 parent archive directory (none for the root)
	File *m_file = nullptr;                     // +0x28 the archive file (shared with every sub-directory)
	std::unique_ptr<File> m_ownFile;            // the root owns it
	std::vector<char> m_nameBlock;              // +0x2c
	uint32_t m_off = 0;                         // +0x30
	uint32_t m_count = 0;                       // +0x34
	uint32_t m_nameLen = 0;                     // +0x38
	std::vector<RofDirectory *> m_kids;         // +0x3c open sub-directories, closed with this one
	bool m_loaded = false;                      // m_ents != 0
};

class RofFile : public File {
public:
	RofFile() = default;                                                           // 0x492ba0
	~RofFile() override { RofFile::Close(); }                                      // 0x492be0
	bool ReadRaw(void *buf, uint32_t n) override;                                  // 0x492dc0
	bool WriteRaw(const void *, uint32_t) override { return false; }              // 0x4254a0
	bool Create(const std::string &, Directory *) override { return false; }      // 0x4254a0
	// Reads the whole member into memory (16 KB pieces), then detects the packing. Quirks kept: the name and parent
	// of the base are not set (Name() is empty for a ROF member); a directory entry opens as an empty file.
	bool Open(const std::string &name, Directory *parent, bool readOnly) override;   // 0x492c30
	bool Close() override;                                                         // 0x492d30
	bool Delete() override { return false; }                                      // 0x46f470
	// Quirk kept: origin 2 computes len - off (a positive offset counts back from the end).
	bool Seek(int32_t off, int origin) override;                                   // 0x492d60
	bool IsOpen() override { return m_loaded; }                                    // 0x492db0
	bool Rename(const std::string &) override { return false; }                   // 0x425490
	std::unique_ptr<File> CreateTempSibling() override { return nullptr; }        // 0x4254b0

	const RofEntry &EntryInfo() const { return m_entry; }
	bool ArchiveReadFailed() const { return m_readFailed; }   // PORT: diagnostic (the original ignores it)

private:
	RofDirectory *m_dir = nullptr;
	RofEntry m_entry;
	std::vector<uint8_t> m_data;
	uint32_t m_len = 0;
	bool m_loaded = false;
	bool m_readFailed = false;
};

} // namespace pb
#endif
