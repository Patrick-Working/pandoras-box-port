// multi.cpp -- MultiDirectory (CMultiDirectory) and MultiFile (CMultiFile), TU 49.
#include "pb/multi.h"
#include "pb/disk.h"
#include "pb/text.h"

namespace pb {

static MultiDirectory *AsMulti(Directory *d)
{
	return d && d->Kind() == DirKind::Multi ? static_cast<MultiDirectory *>(d) : nullptr;
}

// ---------------------------------------------------------------- MultiDirectory

MultiDirectory::~MultiDirectory()   // 0x489550
{
	MultiDirectory::Close();
}

bool MultiDirectory::Create(const std::string &name, Directory *parent)   // 0x489790
{
	m_multi = AsMulti(parent);
	if (!m_multi) {
		Mount &m = m_map[1];
		m.owned.reset(new PlainDirectory);
		m.dir = m.owned.get();
		if (!m.dir->Create(name, nullptr))
			return false;
		SetName(name);
		return true;
	}
	bool any = false;
	if (!Directory::Create(name, parent))
		return false;
	for (auto &kv : m_multi->m_map) {
		Directory *member = kv.second.dir;
		std::unique_ptr<Directory> p;
		if (member->Kind() == DirKind::Plain || member->Kind() == DirKind::Wad)
			p = member->NewSibling();        // a ROF member gets none: archives are read-only
		// PORT: a member that fails is deleted (the original leaked it)
		if (p && p->Create(name, member)) {
			Mount &m = m_map[kv.first];
			m.dir = p.get();
			m.owned = std::move(p);
			any = true;
		}
	}
	return any;
}

bool MultiDirectory::Open(const std::string &name, Directory *parent)   // 0x489b00
{
	if (!Close())
		return false;
	m_multi = AsMulti(parent);
	if (!m_multi) {
		Mount &m = m_map[1];
		m.owned.reset(new PlainDirectory);
		m.dir = m.owned.get();
		if (!m.dir->Open(name, nullptr))
			return false;
		SetName(name);
		return true;
	}
	if (!Directory::Create(name, parent))
		return false;
	// PORT: `any` starts false. The original left it uninitialised; in the game a plain member always opens (no
	// existence check), so the difference never shows there.
	bool any = false;
	for (auto &kv : m_multi->m_map) {
		Directory *member = kv.second.dir;
		DirKind k = member->Kind();
		if (k != DirKind::Plain && k != DirKind::Wad && k != DirKind::Rof)
			continue;
		std::unique_ptr<Directory> p = member->NewSibling();
		if (p && p->Open(name, member)) {
			Mount &m = m_map[kv.first];
			m.dir = p.get();
			m.owned = std::move(p);
			any = true;
		}
	}
	return any;
}

bool MultiDirectory::CreateSubdir(const std::string &name)   // 0x489ea0
{
	for (auto &kv : m_map) kv.second.dir->CreateSubdir(name);
	return true;
}

bool MultiDirectory::DeleteSubdirTree(const std::string &name)   // 0x489ef0
{
	for (auto &kv : m_map) kv.second.dir->DeleteSubdirTree(name);
	return true;
}

// (The matched source of another lane calls this slot "Exists"; it deletes the file in every member.)
bool MultiDirectory::DeleteFile(const std::string &name)   // 0x489f40
{
	for (auto &kv : m_map) kv.second.dir->DeleteFile(name);
	return true;
}

bool MultiDirectory::Rename(const std::string &from, const std::string &to)   // 0x48a050
{
	for (auto &kv : m_map) kv.second.dir->Rename(from, to);
	return true;
}

// PORT: an empty table answers "nothing" (the original stepped back from end() of an empty map).
std::unique_ptr<FindFile> MultiDirectory::FindFirst(const std::string &pattern)   // 0x489f90
{
	if (m_map.empty()) return nullptr;
	return m_map.rbegin()->second.dir->FindFirst(pattern);
}

bool MultiDirectory::FindNext(FindFile &f)   // 0x489fc0
{
	if (m_map.empty()) return false;
	return m_map.rbegin()->second.dir->FindNext(f);
}

bool MultiDirectory::Enumerate(const EnumerateFn &fn)   // 0x48a020
{
	if (m_map.empty()) return false;
	return m_map.rbegin()->second.dir->Enumerate(fn);
}

// Every member is closed, the shared ones (AddDir) too, as in the original; owned members are deleted.
bool MultiDirectory::Close()   // 0x48a0a0
{
	for (auto &kv : m_map) {
		if (kv.second.dir)
			kv.second.dir->Close();
		kv.second.dir = nullptr;
		kv.second.owned.reset();
	}
	m_map.clear();
	return Directory::Close();
}

void MultiDirectory::AddDir(Directory *dir, int key)   // 0x48a130
{
	Mount &m = m_map[key];
	m.owned.reset();
	m.dir = dir;
}

void MultiDirectory::RemoveDir(int key)   // 0x48a1c0
{
	m_map.erase(key);
}

std::string MultiDirectory::FirstDiskDirName(const std::string &name)   // 0x489610
{
	for (auto &kv : m_map) {
		if (kv.second.dir->Kind() != DirKind::Plain)
			continue;
		DiskFile f;
		if (f.Open(name, kv.second.dir, false)) {
			f.Close();
			return kv.second.dir->Name();
		}
	}
	return std::string();
}

// ---------------------------------------------------------------- MultiFile

MultiFile::~MultiFile()   // 0x48a260
{
	if (IsOpen())
		Close();
}

bool MultiFile::Create(const std::string &name, Directory *parent)   // 0x48a2d0
{
	m_dir = AsMulti(parent);
	if (!m_dir) {
		DiskFile f;
		f.Create(name, nullptr);
	} else {
		for (auto &kv : m_dir->Mounts()) {
			Directory *member = kv.second.dir;
			if (member->Kind() != DirKind::Plain && member->Kind() != DirKind::Wad)
				continue;                    // ROF members are skipped
			std::unique_ptr<File> f = member->NewMemberFile();
			if (f) f->Create(name, member);  // created and closed again
		}
	}
	return Open(name, parent, false);
}

bool MultiFile::Open(const std::string &name, Directory *parent, bool readOnly)   // 0x48a4c0
{
	m_pFile.reset();
	m_source = nullptr;
	m_dir = AsMulti(parent);
	if (!m_dir) {
		// quirk kept: a parent that is not a mount table is ignored; the name is opened as a disk path
		std::unique_ptr<File> f(new DiskFile);
		if (!f->Open(name, nullptr, readOnly))
			return false;
		m_pFile = std::move(f);
		return true;
	}
	for (auto &kv : m_dir->Mounts()) {
		Directory *member = kv.second.dir;
		DirKind k = member->Kind();
		if (k != DirKind::Plain && k != DirKind::Wad && k != DirKind::Rof)
			continue;
		std::unique_ptr<File> f = member->NewMemberFile();
		if (f && f->Open(name, member, readOnly)) {
			m_pFile = std::move(f);
			m_source = member;
			return true;
		}
	}
	return false;
}

// PORT: the forwards below check for a missing member file (the original called through a null pointer).
bool MultiFile::ReadRaw(void *buf, uint32_t n) { return m_pFile && m_pFile->Read(buf, n); }   // 0x48a730

bool MultiFile::WriteRaw(const void *buf, uint32_t n)   // 0x48a770
{
	if (!m_pFile) return false;
	if (m_pFile->Packing() != kPackNone)
		return m_pFile->WritePacked(buf, (int)n);
	return m_pFile->WriteRaw(buf, n);
}

bool MultiFile::Close() { return m_pFile ? m_pFile->Close() : false; }                      // 0x48a710
bool MultiFile::Delete() { return m_pFile ? m_pFile->Delete() : false; }                    // 0x48a720
uint32_t MultiFile::Tell() { return m_pFile ? m_pFile->Tell() : 0; }                        // 0x48a7a0
uint32_t MultiFile::Size() { return m_pFile ? m_pFile->Size() : 0; }                        // 0x48a7b0
bool MultiFile::Seek(int32_t off, int origin) { return m_pFile && m_pFile->Seek(off, origin); }   // 0x48a7c0
bool MultiFile::IsOpen() { return m_pFile && m_pFile->IsOpen(); }                           // 0x48a7e0
uint8_t MultiFile::ReadByteAt(int32_t pos) { return m_pFile ? m_pFile->ReadByteAt(pos) : 0; }   // 0x48a920
std::unique_ptr<File> MultiFile::CreateTempSibling() { return m_pFile ? m_pFile->CreateTempSibling() : nullptr; }   // 0x48a930
bool MultiFile::ReadLine(std::string &out, int maxLen) { return m_pFile && m_pFile->ReadLine(out, maxLen); }   // 0x48a940
bool MultiFile::WriteString(const std::string &s) { return m_pFile && m_pFile->WriteString(s); }   // 0x48a960
std::string MultiFile::Name() { return m_pFile ? m_pFile->Name() : std::string(); }         // 0x48a970

bool MultiFile::Rename(const std::string &newName)   // 0x48a7f0
{
	if (!m_pFile || !m_dir) return false;
	std::string s = m_pFile->Name();
	for (auto &kv : m_dir->Mounts())
		if (m_pFile->Parent() != kv.second.dir)
			kv.second.dir->Rename(s, newName);
	return m_pFile->Rename(newName);
}

// ---------------------------------------------------------------- helper

bool OpenNested(MultiDirectory &root, const std::string &dirPath, std::vector<std::unique_ptr<MultiDirectory>> &chain)
{
	chain.clear();
	Directory *prev = &root;
	for (const std::string &comp : SplitGamePath(dirPath)) {
		std::unique_ptr<MultiDirectory> d(new MultiDirectory);
		if (!d->Open(comp, prev))
			return false;
		prev = d.get();
		chain.push_back(std::move(d));
	}
	return true;
}

} // namespace pb
