// pb/disk.h -- files and directories of the host file system:
//   DiskFile        = CDiskFile (vtable 0x5898d0, src_tu/tu051_diskfile.cpp)
//   PlainDirectory  = CNOWADDirectory (vtable 0x589a88, src_tu/tu056_nowaddir.cpp)
// The path of a file is its parent directory's name + "\" + its own name (the name alone without a parent); see
// pb/os_files.h for how such a game path reaches the host.
#ifndef PB_DISK_H
#define PB_DISK_H
#include "pb/file.h"
#include "pb/os_files.h"

namespace pb {

class DiskFile : public File {
public:
	DiskFile() = default;                                                           // 0x48e310
	~DiskFile() override;                                                           // 0x48e350
	bool ReadRaw(void *buf, uint32_t n) override;                                   // 0x48e720
	bool WriteRaw(const void *buf, uint32_t n) override;                            // 0x48e770
	bool Create(const std::string &name, Directory *parent) override;              // 0x48e3b0 open-or-create, never truncates
	bool Open(const std::string &name, Directory *parent, bool readOnly) override; // 0x48e4f0
	bool Close() override;                                                          // 0x48e640
	bool Delete() override;                                                         // 0x48e670
	bool Seek(int32_t off, int origin) override;                                    // 0x48e7d0
	bool IsOpen() override { return m_file.IsOpen(); }                              // 0x48e850
	bool Rename(const std::string &newName) override;                              // 0x48e870
	std::unique_ptr<File> CreateTempSibling() override;                             // 0x48e9d0

	static std::string PathOf(const std::string &name, Directory *parent);

private:
	os::OsFile m_file;                     // +0x50 the HANDLE
};

class PlainDirectory : public Directory {
public:
	DirKind Kind() const override { return DirKind::Plain; }
	bool Create(const std::string &name, Directory *parent) override;              // 0x492ef0 CreateDirectoryA, then Open
	bool Open(const std::string &name, Directory *parent) override;                // 0x492f50 no existence check
	bool CreateSubdir(const std::string &name) override;                           // 0x492f80
	bool DeleteSubdirTree(const std::string &name) override;                       // 0x493010
	bool DeleteFile(const std::string &name) override;                             // 0x493370
	std::unique_ptr<FindFile> FindFirst(const std::string &pattern) override;      // 0x4934f0
	bool FindNext(FindFile &f) override;                                            // 0x493600
	bool Enumerate(const EnumerateFn &fn) override;                                 // 0x493680
	bool Rename(const std::string &from, const std::string &to) override;          // 0x493400
	bool Close() override;                                                          // 0x4934e0
	bool RemoveDir(const std::string &name);                                        // 0x4932e0

	std::unique_ptr<Directory> NewSibling() override { return std::unique_ptr<Directory>(new PlainDirectory); }
	std::unique_ptr<File> NewMemberFile() override { return std::unique_ptr<File>(new DiskFile); }

private:
	bool DeleteTree(PlainDirectory &d, int depth);    // CRecursiveDeleteDir over CDirectoryTraverserT (0x4937d0)
	Directory *m_openedFrom = nullptr;                // +0x0c parent given to Open (never read)
};

} // namespace pb
#endif
