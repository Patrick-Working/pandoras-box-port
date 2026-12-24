// disk.cpp -- DiskFile (CDiskFile, TU 51) and PlainDirectory (CNOWADDirectory, TU 56).
#include "pb/disk.h"

namespace pb {

// ---------------------------------------------------------------- DiskFile

DiskFile::~DiskFile()   // 0x48e350
{
	if (IsOpen())
		Close();
}

std::string DiskFile::PathOf(const std::string &name, Directory *parent)
{
	if (parent)
		return parent->Name() + "\\" + name;
	return name;
}

// slot 8: OPEN_ALWAYS read/write (never truncates), falling back to CREATE_ALWAYS.
bool DiskFile::Create(const std::string &name, Directory *parent)   // 0x48e3b0
{
	std::string path = PathOf(name, parent);
	if (!File::Create(name, parent))
		return false;
	if (!m_file.Open(path, os::OpenMode::ReadWriteAlways))
		m_file.Open(path, os::OpenMode::CreateAlways);
	if (m_file.IsOpen()) {
		m_readOnly = false;
		return true;
	}
	m_name.clear();
	return false;
}

// slot 9: OPEN_EXISTING read/write unless readOnly, falling back to read-only; then packing detection.
// PORT: files under the read-only data root are never opened for writing, so they take the read-only path
// directly (on the original CD the read/write attempt failed the same way).
bool DiskFile::Open(const std::string &name, Directory *parent, bool readOnly)   // 0x48e4f0
{
	std::string path = PathOf(name, parent);
	if (!File::Open(name, parent, false))
		return false;
	m_file.Close();
	if (!readOnly)
		m_file.Open(path, os::OpenMode::ReadWrite);
	if (!m_file.IsOpen())
		m_file.Open(path, os::OpenMode::ReadOnly);
	else
		m_readOnly = false;
	if (m_file.IsOpen()) {
		DetectPacking();
		return true;
	}
	m_name.clear();
	return false;
}

bool DiskFile::Close()   // 0x48e640
{
	if (!File::Close())
		return false;
	m_file.Close();
	m_name.clear();
	return true;
}

bool DiskFile::Delete()   // 0x48e670
{
	std::string path = PathOf(m_name, m_parent);
	if (IsOpen())
		Close();
	return os::DeleteFile(path);
}

// Quirk kept: after a short read the position field is not advanced (the host position is).
bool DiskFile::ReadRaw(void *buf, uint32_t n)   // 0x48e720
{
	if (!m_file.IsOpen()) return false;
	size_t rd = m_file.Read(buf, n);
	if (rd != n) return false;
	m_pos += n;
	return true;
}

bool DiskFile::WriteRaw(const void *buf, uint32_t n)   // 0x48e770
{
	if (m_readOnly)
		return false;
	size_t wr = m_file.Write(buf, n);
	if (wr != n) return false;
	m_pos += n;
	return true;
}

// Mirrors SetFilePointer use: always returns true; a failed seek leaves the position field at 0xFFFFFFFF
// (INVALID_SET_FILE_POINTER); origin 0 skips the call when the position field already equals the offset.
bool DiskFile::Seek(int32_t off, int origin)   // 0x48e7d0
{
	switch (origin) {
	case kSeekBegin:
		if (m_pos != (uint32_t)off)
			m_pos = (uint32_t)m_file.Seek(off, 0);
		break;
	case kSeekCurrent:
		if (off != 0) {
			m_pos = (uint32_t)m_file.Seek(off, 1);
			return true;
		}
		break;
	case kSeekEnd:
		m_pos = (uint32_t)m_file.Seek(off, 2);
		return true;
	}
	return true;
}

bool DiskFile::Rename(const std::string &newName)   // 0x48e870
{
	std::string oldPath = PathOf(m_name, m_parent);
	if (!Close())
		return false;
	std::string newPath = PathOf(newName, m_parent);
	if (!os::Rename(oldPath, newPath))
		return false;
	return Open(newName, m_parent, false);
}

// GetTempFileNameA(parent or ".", "rub", 0) creates the empty sibling; the returned object is opened on it (and
// returned even when that open fails, as in the original).
std::unique_ptr<File> DiskFile::CreateTempSibling()   // 0x48e9d0
{
	std::string dir = m_parent ? m_parent->Name() : std::string(".");
	std::string name;
	if (!os::CreateTempFile(dir, "rub", name))
		return nullptr;
	std::unique_ptr<File> f(new DiskFile);
	f->Open(name, m_parent, false);
	return f;
}

// ---------------------------------------------------------------- PlainDirectory

namespace {
class PlainFind : public FindFile {
public:
	std::vector<os::DirEntry> entries;
	size_t index = 0;
	bool IsDirectory() override { return index < entries.size() && entries[index].isDir; }   // 0x493790
	std::string Name() override { return index < entries.size() ? entries[index].name : std::string(); }   // 0x4937a0
};
} // namespace

// Quirk kept: CreateDirectoryA fails on an existing directory, so Create fails there.
bool PlainDirectory::Create(const std::string &name, Directory *parent)   // 0x492ef0
{
	Close();
	if (!Directory::Create(name, parent))
		return false;
	if (!os::CreateDir(m_name)) {
		Close();
		return false;
	}
	return Open(name, parent);
}

bool PlainDirectory::Open(const std::string &name, Directory *parent)   // 0x492f50
{
	Close();
	if (!Directory::Open(name, parent))
		return false;
	m_openedFrom = parent;
	return true;
}

bool PlainDirectory::Close()   // 0x4934e0
{
	m_openedFrom = nullptr;
	return Directory::Close();
}

bool PlainDirectory::CreateSubdir(const std::string &n) { return os::CreateDir(m_name + "\\" + n); }   // 0x492f80
bool PlainDirectory::RemoveDir(const std::string &n) { return os::RemoveDir(m_name + "\\" + n); }      // 0x4932e0
bool PlainDirectory::DeleteFile(const std::string &n) { return os::DeleteFile(m_name + "\\" + n); }    // 0x493370

// Quirk kept: returns the CRT rename result unchanged, i.e. true on FAILURE (FILES_AND_SAVES 2).
bool PlainDirectory::Rename(const std::string &a, const std::string &b)   // 0x493400
{
	bool ok = os::Rename(m_name + "\\" + a, m_name + "\\" + b);
	return !ok;
}

std::unique_ptr<FindFile> PlainDirectory::FindFirst(const std::string &pattern)   // 0x4934f0
{
	std::unique_ptr<PlainFind> f(new PlainFind);
	if (!os::List(m_name, pattern, f->entries))
		return nullptr;
	return std::unique_ptr<FindFile>(f.release());
}

bool PlainDirectory::FindNext(FindFile &f)   // 0x493600
{
	PlainFind *pf = dynamic_cast<PlainFind *>(&f);
	if (!pf) return false;
	return ++pf->index < pf->entries.size();
}

// Quirk kept: searches "*.*" in the process current directory (the port's current root), not in this directory.
bool PlainDirectory::Enumerate(const EnumerateFn &fn)   // 0x493680
{
	PlainFind f;
	if (!os::List(".", "*.*", f.entries))
		return false;
	for (f.index = 0; f.index < f.entries.size(); f.index++)
		fn(f);
	return true;
}

// The traversal of DeleteSubdirTree: files are deleted (a failure stops it); sub-directories are entered but, as
// in the original call (flags 0, 0, true, true, 0 at 0x493010), never removed, so a tree with sub-directories is
// emptied of files and the final RemoveDir then fails. Depth limit 100 as in CDirectoryTraverserT.
bool PlainDirectory::DeleteTree(PlainDirectory &d, int depth)
{
	std::unique_ptr<FindFile> h = d.FindFirst("*.*");
	if (!h)
		return true;
	do {
		std::string name = h->Name();
		if (h->IsDirectory()) {
			if (name != "." && name != "..") {
				if (depth + 1 >= 100)
					return false;
				PlainDirectory sub;
				sub.Open(name, &d);
				if (!DeleteTree(sub, depth + 1))
					return false;
			}
		} else if (!d.DeleteFile(name)) {
			return false;
		}
	} while (d.FindNext(*h));
	return true;
}

bool PlainDirectory::DeleteSubdirTree(const std::string &name)   // 0x493010
{
	if (!IsOpen()) return false;
	PlainDirectory d;
	if (!d.Open(name, this)) return false;
	if (!DeleteTree(d, 0)) return false;
	if (!d.Close()) return false;
	return RemoveDir(name);
}

} // namespace pb
