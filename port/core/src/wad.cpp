// wad.cpp -- pb/wad.h: the WAD archive (CWadTab, TU 52), its directories (CWADDirectory, TU 50) and files (CSubFile,
// TU 53). Every function follows the matched source line by line; differences are marked PORT.
#include "pb/wad.h"
#include "pb/os_files.h"
#include "pb/text.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace pb {

namespace {

uint32_t Le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
void PutLe(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

uint8_t *Slot(uint8_t *b, unsigned i) { return b + 4 + i * kWadEntry; }
bool SlotFree(const uint8_t *b, unsigned i) { return b[4 + i * kWadEntry + 0x54] != 0; }

// the name stored in a slot (strncpy 0x40: a 64-character name has no NUL)
std::string SlotName(const uint8_t *s) { return std::string((const char *)s, strnlen((const char *)s, 0x40)); }

// strncpy(dst, src, 0x40): copies up to 0x40 bytes and pads the rest of the 0x40 with NULs
void CopyName(uint8_t *dst, const std::string &src)
{
	size_t n = std::min<size_t>(src.size(), 0x40);
	std::memcpy(dst, src.data(), n);
	std::memset(dst + n, 0, 0x40 - n);
}

// EVT2: host paths (lower case) of the archives open writable now (WadArchive::HeldOpen)
std::vector<std::string> &HeldPaths()
{
	static std::vector<std::string> v;
	return v;
}
std::string HostKey(const std::string &gamePath)
{
	std::string s = os::Resolve(gamePath).path.string();
	for (char &c : s) c = (char)std::tolower((unsigned char)c);
	return s;
}
void Hold(const std::string &gamePath) { HeldPaths().push_back(HostKey(gamePath)); }
void Unhold(const std::string &gamePath)
{
	auto &v = HeldPaths();
	auto it = std::find(v.begin(), v.end(), HostKey(gamePath));
	if (it != v.end()) v.erase(it);
}

} // namespace

bool WadArchive::HeldOpen(const std::string &hostPath)
{
	std::string s = hostPath;
	for (char &c : s) c = (char)std::tolower((unsigned char)c);
	auto &v = HeldPaths();
	return std::find(v.begin(), v.end(), s) != v.end();
}

void WadEntry::Get(const uint8_t *p)
{
	std::memcpy(name, p, 0x40);
	indexBlock = Le(p + 0x40);
	firstBlock = Le(p + 0x44);
	lastBlock = Le(p + 0x48);
	length = Le(p + 0x4c);
	flags = Le(p + 0x50);
}

void WadEntry::Put(uint8_t *p) const
{
	std::memcpy(p, name, 0x40);
	PutLe(p + 0x40, indexBlock);
	PutLe(p + 0x44, firstBlock);
	PutLe(p + 0x48, lastBlock);
	PutLe(p + 0x4c, length);
	PutLe(p + 0x50, flags);
}

// ================================================================ WadArchive (CWadTab)
WadArchive::WadArchive()   // 0x48f650: freeHead and nextBlock 0; the rest of block 0 is the object's memory (PORT: zeros)
{
	std::memset(m_header, 0, sizeof m_header);
}

WadArchive::~WadArchive()   // 0x48f6f0
{
	if (IsOpen()) Close();
	m_objs.clear();
}

uint32_t WadArchive::Hdr(int word) const { return Le(m_header + 4 * word); }
void WadArchive::SetHdr(int word, uint32_t v) { PutLe(m_header + 4 * word, v); }
bool WadArchive::WriteHeader() { return WriteBlock(m_header, 0); }

WadDirectory *WadArchive::Create(const std::string &gamePath, int, bool fresh)   // 0x48f7c0
{
	// CDiskFile::Create: OPEN_ALWAYS, read / write; an existing file keeps its bytes (no truncation)
	if (!os::IsWritable(gamePath)) return nullptr;
	m_path = gamePath;
	if (fresh || !os::ReadWhole(gamePath, m_image)) m_image.clear();
	m_open = true;
	m_readOnly = false;
	m_changed = true;   // the file exists from here on (the original created it on the disk at once)
	SetHdr(5, 2);       // nextBlock
	SetHdr(4, 1);       // rootBlock
	WriteHeader();
	uint8_t zero[kWadBlock] = {};
	WriteBlock(zero, 1);
	WadDirectory *d = new WadDirectory;
	if (!d->CreateRoot(this, Hdr(4))) {
		delete d;
		m_open = false;
		return nullptr;
	}
	m_root = d;
	Hold(m_path);   // EVT2 (HeldOpen)
	return m_root;
}

WadDirectory *WadArchive::Open(const std::string &gamePath, int, bool readOnly)   // 0x48f930
{
	std::vector<uint8_t> img;
	if (!os::ReadWhole(gamePath, img)) return nullptr;
	if (img.size() < kWadBlock) return nullptr;   // ReadBlock(&m_header, 0) fails: a short read
	m_path = gamePath;
	m_image.swap(img);
	m_open = true;
	// CDiskFile::Open (q = 0): read / write, falling back to read-only shared read
	m_readOnly = readOnly || !os::IsWritable(gamePath);
	m_changed = false;
	std::memcpy(m_header, m_image.data(), kWadBlock);
	WadDirectory *d = new WadDirectory;
	if (!d->OpenRoot(this, Hdr(4))) {
		delete d;
		m_open = false;
		m_image.clear();
		return nullptr;
	}
	m_root = d;
	if (!m_readOnly) Hold(m_path);   // EVT2 (HeldOpen)
	return m_root;
}

bool WadArchive::Flush()
{
	if (!m_open || !m_changed || m_readOnly) return true;
	if (!os::ReplaceFile(m_path, m_image.data(), m_image.size())) return false;
	m_changed = false;
	m_commits++;
	return true;
}

bool WadArchive::Close()   // 0x48ff10
{
	if (!m_open) return true;
	CloseObjectsOf(nullptr);
	if (m_headerDirty) WriteHeader();
	WadDirectory *d = m_root;
	m_headerDirty = false;
	m_root = nullptr;
	if (d) {
		d->Close();
		delete d;
	}
	Flush();            // FreeCache's Flush(0) + the CDiskFile's close
	if (!m_readOnly) Unhold(m_path);   // EVT2 (HeldOpen)
	m_open = false;
	m_image.clear();
	m_path.clear();
	return true;
}

bool WadArchive::ReadBlock(void *blk, uint32_t id)   // 0x48fd40 (the cache is invisible in the bytes)
{
	if (!m_open) return false;
	size_t off = (size_t)id * kWadBlock;
	if (off + kWadBlock > m_image.size()) return false;   // ReadFile came back short
	std::memcpy(blk, m_image.data() + off, kWadBlock);
	return true;
}

bool WadArchive::WriteBlock(const void *blk, uint32_t id)   // 0x48fe00
{
	if (!m_open || m_readOnly) return false;
	size_t off = (size_t)id * kWadBlock;
	if (m_image.size() < off + kWadBlock) m_image.resize(off + kWadBlock, 0);   // written past the end: the gap reads 0
	std::memcpy(m_image.data() + off, blk, kWadBlock);
	m_changed = true;
	if (id == 0) m_headerDirty = false;
	return true;
}

uint32_t WadArchive::AllocBlock()   // 0x48fa90
{
	uint8_t buf[kWadBlock];
	if (Hdr(3) == 0) {
		uint32_t blk = Hdr(5);
		std::memset(buf, 0, sizeof buf);
		if (!WriteBlock(buf, blk)) return 0;
		SetHdr(5, blk + 1);
		m_headerDirty = true;
		WriteHeader();
		return blk;
	}
	uint32_t blk = Hdr(3);
	if (!ReadBlock(buf, blk)) {
		// PORT: the original threw (an uncaught runtime_error: the game ended). A free list pointing outside the file
		// (for example block 0 of a reused CWadTab carried into Create) falls back to a new block at the end.
		SetHdr(3, 0);
		return AllocBlock();
	}
	if (!WriteBlock(buf, blk)) return 0;
	SetHdr(3, Le(buf));
	m_headerDirty = true;
	WriteHeader();
	return blk;
}

uint32_t WadArchive::AllocZeroedBlock()   // 0x48eca0
{
	uint32_t blk = AllocBlock();
	if (blk == 0) return 0;
	uint8_t buf[kWadBlock] = {};
	return WriteBlock(buf, blk) ? blk : 0;
}

bool WadArchive::FreeBlock(uint32_t blk)   // 0x48fcc0
{
	uint8_t buf[kWadBlock];
	if (!ReadBlock(buf, blk)) return false;
	PutLe(buf, Hdr(3));
	if (!WriteBlock(buf, blk)) return false;
	SetHdr(3, blk);
	WriteHeader();
	m_headerDirty = true;
	return true;
}

void WadArchive::RegisterFile(SubFile *f, const void *owner) { m_objs.push_back(OpenObj{true, f, nullptr, owner}); }
void WadArchive::RegisterDirectory(WadDirectory *d, const void *owner) { m_objs.push_back(OpenObj{false, nullptr, d, owner}); }

void WadArchive::UnregisterFile(SubFile *f)
{
	for (auto it = m_objs.begin(); it != m_objs.end(); ++it)
		if (it->file == f) { m_objs.erase(it); return; }
}

void WadArchive::UnregisterDirectory(WadDirectory *d)
{
	for (auto it = m_objs.begin(); it != m_objs.end(); ++it)
		if (it->dir == d) { m_objs.erase(it); return; }
}

bool WadArchive::CloseObjectsOf(const void *owner)   // 0x48f260 (owner nullptr = every object)
{
	size_t i = 0;
	while (i < m_objs.size()) {
		OpenObj &p = m_objs[i];
		if (p.isFile) {
			if (!p.file || (owner && owner != p.owner)) { i++; continue; }
			SubFile *f = p.file;
			if (f->Close()) i = 0;
			else i++;   // PORT: the original looped forever on a failed Close (never seen)
		} else {
			if (!p.dir || (owner && owner != p.owner)) { i++; continue; }
			WadDirectory *d = p.dir;
			if (d->Close()) i = 0;
			else i++;
		}
	}
	return true;
}

bool WadArchive::CloseOpenObject(const std::string &name, const void *owner)   // 0x48f4c0
{
	for (size_t i = 0; i < m_objs.size(); i++) {
		OpenObj p = m_objs[i];
		if (owner != p.owner) continue;
		// PORT: the original then cleared the pointer of the entry that moved into this place (the closed object had
		// already removed itself from the list), and dereferenced an empty entry's directory pointer
		if (p.file) {
			if (CompareNoCase(name, p.file->Name()) == 0) return p.file->Close();
		} else if (p.dir) {
			if (CompareNoCase(name, p.dir->Path()) == 0) return p.dir->Close();
		}
	}
	return true;
}

SubFile *WadArchive::FindOpenFile(const std::string &name, const void *owner)   // 0x48f550 (strcmp: case matters)
{
	for (auto &p : m_objs)
		if (p.owner == owner && p.file && p.file->Name() == name) return p.file;
	return nullptr;
}

WadDirectory *WadArchive::FindOpenDirectory(const std::string &name, const void *owner)   // 0x48f5d0
{
	for (auto &p : m_objs)
		if (p.owner == owner && p.dir && p.dir->Path() == name) return p.dir;
	return nullptr;
}

// ================================================================ WadDirectory (CWADDirectory)
class WadFindFile : public FindFile {   // CWADFindFile (vtable 0x5898b0)
public:
	bool IsDirectory() override { return (ent.flags & 1) != 0; }   // 0x48d440
	std::string Name() override { return std::string(ent.name, strnlen(ent.name, 0x40)); }   // 0x48d450
	WadEntry ent;
	int idx = -1;
	uint32_t blk = 0;
};

WadDirectory::~WadDirectory()   // 0x48b5d0
{
	if (IsOpen()) Close();
}

std::unique_ptr<File> WadDirectory::NewMemberFile() { return std::unique_ptr<File>(new SubFile); }

void WadDirectory::ClearDirBlock(uint8_t *b)   // 0x48bb60: free byte, name[0], first, last, length, flags (NOT the
{                                               // index word nor the rest of the name)
	for (unsigned i = 0; i < kWadSlots; i++) {
		uint8_t *s = Slot(b, i);
		s[0x54] = 1;
		s[0] = 0;
		PutLe(s + 0x44, 0);
		PutLe(s + 0x48, 0);
		PutLe(s + 0x4c, 0);
		PutLe(s + 0x50, 0);
	}
}

bool WadDirectory::Create(const std::string &name, Directory *parent)   // 0x48b710
{
	WadDirectory *p = parent && parent->Kind() == DirKind::Wad ? static_cast<WadDirectory *>(parent) : nullptr;
	if (!p || !p->m_tab) return false;   // PORT: the original dereferenced a failed dynamic_cast
	Directory::Create(name, parent);
	m_path = name;
	WadEntry ent;
	m_firstBlock = p->FindOrCreateEntry(name, &ent);
	if (m_firstBlock == 0) return false;
	ent.flags |= 1;
	p->StoreEntry(name, ent);
	m_parentWad = p;
	m_tab = p->m_tab;
	uint8_t b[kWadBlock] = {};   // PORT: a stack block in the original (uninitialised outside ClearDirBlock's fields)
	ClearDirBlock(b);
	PutLe(b, 0);
	if (!m_tab->WriteBlock(b, m_firstBlock)) { m_tab = nullptr; return false; }   // the original threw
	m_tab->RegisterDirectory(this, p);
	m_created = true;
	m_readOnly = false;
	return true;
}

bool WadDirectory::Open(const std::string &name, Directory *parent)   // 0x48b900
{
	Directory::Create(name, parent);
	m_path = name;
	WadDirectory *p = parent && parent->Kind() == DirKind::Wad ? static_cast<WadDirectory *>(parent) : nullptr;
	if (!p || !p->m_tab) return false;
	WadEntry ent;
	unsigned idx;
	uint32_t blk = 0;
	uint8_t b[kWadBlock];
	int r = p->ScanEntry(name, b, &idx, &blk, &ent);   // LookupFirstBlock 0x48c860 (no entry cache: see GetEntry)
	m_firstBlock = r > 0 ? (uint32_t)r : 0;
	if (m_firstBlock == 0) return false;
	if ((ent.flags & 1) == 0) return false;
	m_parentWad = p;
	m_tab = p->m_tab;
	m_created = false;
	m_tab->RegisterDirectory(this, p);
	m_readOnly = p->m_readOnly;
	return true;
}

bool WadDirectory::CreateRoot(WadArchive *tab, uint32_t blk)   // 0x48b9a0
{
	m_firstBlock = blk;
	m_tab = tab;
	m_parentWad = nullptr;
	m_path.clear();
	uint8_t b[kWadBlock] = {};
	ClearDirBlock(b);
	PutLe(b, 0);
	if (!m_tab->WriteBlock(b, m_firstBlock)) { m_tab = nullptr; return false; }
	m_tab->RegisterDirectory(this, nullptr);
	m_created = true;
	m_readOnly = false;
	return true;
}

bool WadDirectory::OpenRoot(WadArchive *tab, uint32_t blk)   // 0x48bb10
{
	m_path.clear();
	m_firstBlock = blk;
	m_parentWad = nullptr;
	m_tab = tab;
	m_created = false;
	tab->RegisterDirectory(this, nullptr);
	m_readOnly = tab->IsReadOnly();
	// PORT: LoadEntryCache 0x48cd30 (read-only archives only: an upper-cased name map and a vector of the entries) is
	// not kept: the scan below finds the same entries in the same order
	return true;
}

int WadDirectory::ScanEntry(const std::string &name, uint8_t *b, unsigned *outIdx, uint32_t *outBlk, WadEntry *outEnt)   // 0x48d2c0
{
	if (!m_tab) return 0;   // PORT: a closed directory
	uint32_t blk = m_firstBlock;
	int guard = 0;
	while (blk != 0) {
		if (!m_tab->ReadBlock(b, blk)) return 0;   // the original threw
		for (unsigned i = 0; i < kWadSlots; i++) {
			if (!SlotFree(b, i) && CompareNoCase(name, SlotName(Slot(b, i))) == 0) {
				*outIdx = i;
				outEnt->Get(Slot(b, i));
				*outBlk = blk;
				return (int)outEnt->firstBlock;
			}
		}
		blk = Le(b);
		if (++guard > 1 << 20) return 0;   // PORT: a looping chain in a damaged file
	}
	return 0;
}

uint32_t WadDirectory::FindEntry(const std::string &name, WadEntry *out)   // 0x48bb90
{
	uint8_t b[kWadBlock];
	unsigned idx;
	uint32_t blk;
	WadEntry tmp;
	int r = ScanEntry(name, b, &idx, &blk, out ? out : &tmp);
	return r == -1 ? 0 : (uint32_t)r;
}

bool WadDirectory::StoreEntry(const std::string &name, const WadEntry &e)   // 0x48bbd0
{
	uint8_t b[kWadBlock];
	unsigned idx;
	uint32_t blk = 0;
	WadEntry old;
	int r = ScanEntry(name, b, &idx, &blk, &old);
	if (r == 0 || r == -1 || blk == 0) return false;
	e.Put(Slot(b, idx));
	return m_tab->WriteBlock(b, blk);
}

bool WadDirectory::GetEntry(const std::string &name, WadEntry *out)   // 0x48bc80
{
	uint8_t b[kWadBlock];
	unsigned idx;
	uint32_t blk = 0;
	WadEntry ent;
	int r = ScanEntry(name, b, &idx, &blk, &ent);
	if (r == 0 || r == -1 || blk == 0) return false;
	out->Get(Slot(b, idx));
	return true;
}

uint32_t WadDirectory::FindOrCreateEntry(const std::string &name, WadEntry *out)   // 0x48c9e0
{
	if (!m_tab || m_tab->IsReadOnly()) return 0;
	if (FindEntry(name, out) != 0) {
		if (!DeleteFile(name)) return 0;
		return FindOrCreateEntry(name, out);
	}
	uint32_t last = m_firstBlock, blk = m_firstBlock;
	uint8_t page[kWadBlock] = {};   // PORT: uninitialised in the original when the chain is empty (never)
	auto fill = [&](uint8_t *e, uint32_t r) {
		e[0x54] = 0;
		CopyName(e, name);
		PutLe(e + 0x44, r);
		PutLe(e + 0x48, r);
		PutLe(e + 0x4c, 0);
		PutLe(e + 0x40, 0);
		PutLe(e + 0x50, 0);
		out->Get(e);
	};
	int guard = 0;
	while (blk != 0) {
		m_tab->ReadBlock(page, blk);
		for (unsigned i = 0; i < kWadSlots; i++) {
			if (SlotFree(page, i)) {
				uint32_t r = m_tab->AllocZeroedBlock();
				if (r == 0) return 0;
				fill(Slot(page, i), r);
				return m_tab->WriteBlock(page, blk) ? r : 0;
			}
		}
		last = blk;
		blk = Le(page);
		if (++guard > 1 << 20) return 0;
	}
	// every slot used: a new directory block chained after the last; it is made from the last block's bytes
	uint32_t nb = m_tab->AllocBlock();
	if (nb == 0) return 0;
	PutLe(page, nb);
	m_tab->WriteBlock(page, last);
	ClearDirBlock(page);
	PutLe(page, 0);
	m_tab->WriteBlock(page, nb);
	uint32_t r = m_tab->AllocZeroedBlock();
	if (r == 0) return 0;
	fill(Slot(page, 0), r);
	return m_tab->WriteBlock(page, nb) ? r : 0;
}

bool WadDirectory::DeleteContents(WadDirectory *dir)   // 0x48be00
{
	WadDirectory sub;
	uint32_t blk = dir->m_firstBlock;
	while (blk) {
		uint8_t b[kWadBlock];
		if (!m_tab->ReadBlock(b, blk)) return false;   // the original threw
		for (unsigned i = 0; i < kWadSlots; i++) {
			if (SlotFree(b, i)) continue;
			WadEntry e;
			e.Get(Slot(b, i));
			std::string nm(e.name, strnlen(e.name, 0x40));
			if (e.flags & 1) {
				if (!m_tab->WriteBlock(b, blk)) return false;
				if (!sub.Open(nm, dir)) return false;
				if (!DeleteContents(&sub)) return false;
				sub.Close();
				if (!dir->DeleteFile(nm)) return false;
				if (!m_tab->ReadBlock(b, blk)) return false;
				Slot(b, i)[0x54] = 1;
			} else {
				if (!m_tab->WriteBlock(b, blk)) return false;
				if (!dir->DeleteFile(nm)) return false;
				if (!m_tab->ReadBlock(b, blk)) return false;
			}
		}
		if (!m_tab->WriteBlock(b, blk)) return false;
		blk = Le(b);
	}
	return true;
}

bool WadDirectory::DeleteSubdirTree(const std::string &name)   // 0x48c500
{
	WadDirectory sub;
	if (!sub.Open(name, this)) return false;
	bool ok = DeleteContents(&sub);
	sub.Close();
	if (ok && !DeleteFile(name)) return false;
	return ok;
}

bool WadDirectory::DeleteFile(const std::string &name)   // 0x48c5e0 (the entry and its block chain)
{
	if (!m_tab) return false;
	if (!m_tab->CloseOpenObject(name, this)) return false;
	unsigned idx;
	uint32_t blk = 0;
	WadEntry ent;
	uint8_t b[kWadBlock];
	int r = ScanEntry(name, b, &idx, &blk, &ent);
	if (r == 0 || r == -1) return false;
	uint8_t *s = Slot(b, idx);
	uint32_t first = Le(s + 0x44);
	s[0x54] = 1;
	PutLe(s + 0x44, 0);
	PutLe(s + 0x40, 0);
	s[0] = 0;
	PutLe(s + 0x48, 0);
	PutLe(s + 0x50, 0);
	PutLe(s + 0x4c, 0);
	if (!m_tab->WriteBlock(b, blk)) return false;
	int guard = 0;
	while (first != 0) {
		uint8_t data[kWadBlock];
		if (!m_tab->ReadBlock(data, first)) return false;
		uint32_t old = first;
		first = Le(data);
		m_tab->FreeBlock(old);
		if (++guard > 1 << 20) break;
	}
	return true;
}

bool WadDirectory::Close()   // 0x48c6f0
{
	if (m_tab) {
		if (m_parentWad) {
			WadEntry e;
			// the original threw when the entry was gone, and warned "Saving Directory without flag set" (MessageBox)
			// when it had lost its directory flag; PORT: neither happens on a consistent archive, nothing is shown
			m_parentWad->GetEntry(m_path, &e);
		}
		WadArchive *t = m_tab;
		t->CloseObjectsOf(this);
		t->UnregisterDirectory(this);
		m_tab = nullptr;
	}
	return true;
}

bool WadDirectory::Rename(const std::string &from, const std::string &to)   // 0x48cc10
{
	if (from == to) return true;
	WadEntry e;
	if (FindEntry(to, &e) != 0) return false;
	SubFile *f = m_tab->FindOpenFile(from, this);
	WadDirectory *dir = f ? nullptr : m_tab->FindOpenDirectory(from, this);
	if (!GetEntry(from, &e)) return false;
	uint8_t nm[0x40];
	CopyName(nm, to);
	std::memcpy(e.name, nm, 0x40);
	if (!StoreEntry(from, e)) return false;
	if (f) f->Rename(to);   // PORT: the original set the open file's name field directly (no second lookup)
	if (dir) dir->m_path = to;
	return true;
}

bool WadDirectory::Enumerate(const EnumerateFn &fn)   // 0x48ced0
{
	uint32_t blk = m_firstBlock;
	while (blk != 0) {
		uint8_t b[kWadBlock];
		if (!m_tab->ReadBlock(b, blk)) break;
		for (unsigned i = 0; i < kWadSlots; i++) {
			if (SlotFree(b, i)) continue;
			WadFindFile ff;
			ff.ent.Get(Slot(b, i));
			fn(ff);
		}
		blk = Le(b);
	}
	return false;
}

std::unique_ptr<FindFile> WadDirectory::FindFirst(const std::string &)   // 0x48cfc0: the pattern is not applied
{                                                                        // (MatchPattern 0x4724c0 is a folded "true")
	std::unique_ptr<WadFindFile> f(new WadFindFile);
	f->idx = -1;
	f->blk = m_firstBlock;
	if (FindNext(*f)) return std::unique_ptr<FindFile>(f.release());
	return nullptr;
}

bool WadDirectory::FindNext(FindFile &file)   // 0x48d040
{
	WadFindFile *ff = dynamic_cast<WadFindFile *>(&file);
	if (!ff || !m_tab) return false;
	bool first = true;
	uint32_t blk = ff->blk;
	while (blk != 0) {
		uint8_t b[kWadBlock];
		if (!m_tab->ReadBlock(b, blk)) return false;   // the original threw
		unsigned i = 0;
		if (first) i = (unsigned)(ff->idx + 1);
		for (; i < kWadSlots; i++) {
			if (!SlotFree(b, i)) {
				ff->idx = (int)i;
				ff->ent.Get(Slot(b, i));
				ff->blk = blk;
				return true;
			}
		}
		first = false;
		blk = Le(b);
	}
	return false;
}

// ================================================================ SubFile (CSubFile)
uint32_t SubFile::Next() const { return Le(m_blk); }
void SubFile::SetNext(uint32_t v) { PutLe(m_blk, v); }

SubFile::~SubFile()   // 0x4903d0
{
	if (IsOpen()) Close();
}

bool SubFile::Create(const std::string &name, Directory *parent)   // 0x490440
{
	if (!File::Create(name, parent)) return false;
	m_wad = parent && parent->Kind() == DirKind::Wad ? static_cast<WadDirectory *>(parent) : nullptr;
	if (!m_wad || !m_wad->Tab()) { m_name.clear(); return false; }
	WadEntry e;
	if (!m_wad->FindOrCreateEntry(name, &e)) {
		m_name.clear();
		return false;
	}
	m_len = e.length;
	m_firstBlock = e.firstBlock;
	m_curBlock = e.firstBlock;
	m_cur = 0;
	m_pos = 0;
	m_lastBlock = e.lastBlock;
	m_lenChanged = false;
	m_tab = m_wad->Tab();
	if (!m_tab->ReadBlock(m_blk, e.firstBlock)) { m_firstBlock = 0; return false; }   // the original threw
	m_dirty = false;
	m_readOnly = false;
	m_tab->RegisterFile(this, m_wad);
	m_hasIndex = false;   // slot 28 ResetIndex 0x490d20
	m_index.clear();
	return true;
}

bool SubFile::Open(const std::string &name, Directory *parent, bool)   // 0x490610
{
	if (!File::Open(name, parent, false)) return false;
	m_wad = parent && parent->Kind() == DirKind::Wad ? static_cast<WadDirectory *>(parent) : nullptr;
	if (!m_wad || !m_wad->Tab()) { m_name.clear(); return false; }
	WadEntry e;
	if (!m_wad->FindEntry(name, &e)) {
		m_name.clear();
		return false;
	}
	m_len = e.length;
	m_firstBlock = e.firstBlock;
	m_curBlock = e.firstBlock;
	m_cur = 0;
	m_pos = 0;
	m_lenChanged = false;
	m_lastBlock = e.lastBlock;
	m_tab = m_wad->Tab();
	if (!m_tab->ReadBlock(m_blk, e.firstBlock)) { m_firstBlock = 0; return false; }
	m_dirty = false;
	m_readOnly = m_tab->IsReadOnly();
	m_tab->RegisterFile(this, m_wad);
	if (!LoadIndex()) {
		m_hasIndex = false;
		m_index.clear();
		WadEntry g;
		if (m_wad->GetEntry(name, &g) && g.indexBlock != 0) {
			g.indexBlock = 0;
			m_wad->StoreEntry(name, g);
		}
	}
	DetectPacking();
	return true;
}

bool SubFile::Close()   // 0x4908f0
{
	if (!m_tab) return true;
	if (m_dirty) {
		m_tab->WriteBlock(m_blk, m_curBlock);
		m_dirty = false;
	}
	WadEntry e;
	if (!SaveIndex()) {
		m_hasIndex = false;
		m_index.clear();
		if (m_wad->GetEntry(m_name, &e) && e.indexBlock != 0) {
			e.indexBlock = 0;
			m_wad->StoreEntry(m_name, e);
		}
	}
	if (m_lenChanged) {
		if (!m_wad->GetEntry(m_name, &e)) return false;
		e.firstBlock = m_firstBlock;
		e.lastBlock = m_lastBlock;
		e.length = m_len;
		// (flags & 1 on a file: a MessageBox in the original; never on a consistent archive)
		e.flags &= ~1u;
		uint8_t nm[0x40];
		CopyName(nm, m_name);
		std::memcpy(e.name, nm, 0x40);
		m_wad->StoreEntry(m_name, e);
		m_lenChanged = false;
	}
	m_tab->UnregisterFile(this);
	m_firstBlock = 0;
	m_name.clear();
	m_tab = nullptr;
	return true;
}

bool SubFile::Sync()
{
	if (!m_tab) return false;
	if (m_dirty) {
		if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
		m_dirty = false;
	}
	if (m_lenChanged) {
		WadEntry e;
		if (!m_wad->GetEntry(m_name, &e)) return false;
		e.firstBlock = m_firstBlock;
		e.lastBlock = m_lastBlock;
		e.length = m_len;
		e.flags &= ~1u;
		uint8_t nm[0x40];
		CopyName(nm, m_name);
		std::memcpy(e.name, nm, 0x40);
		if (!m_wad->StoreEntry(m_name, e)) return false;
		m_lenChanged = false;
	}
	return true;
}

bool SubFile::Delete()   // 0x490850
{
	std::string nm = m_name.substr(0, std::min<size_t>(m_name.size(), 0x40));
	WadDirectory *w = m_wad;
	if (IsOpen() && !Close()) return false;
	return w && w->DeleteFile(nm);
}

bool SubFile::ReadRaw(void *buf, uint32_t n)   // 0x490a50
{
	if (!m_tab) return false;
	uint32_t off = 0, done = 0;
	if (m_len - m_pos < n) return false;
	while (done != n) {
		uint32_t avail = kWadData - m_cur;
		if (avail > n - done) {
			std::memcpy((uint8_t *)buf + off, m_blk + 4 + m_cur, n - done);
			m_pos += n - done;
			m_cur += n - done;
			done = n;
		} else {
			std::memcpy((uint8_t *)buf + off, m_blk + 4 + m_cur, avail);
			m_pos += avail;
			m_cur += avail;
			done += avail;
			off += avail;
			if (m_dirty) {
				if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
				m_dirty = false;
			}
			// quirk kept: at the end of the last block the "next" block 0 is read: block 0 (the header) becomes the
			// current block
			m_curBlock = Next();
			if (!m_tab->ReadBlock(m_blk, m_curBlock)) return false;
			m_dirty = false;
			m_cur = 0;
		}
	}
	return true;
}

bool SubFile::WriteRaw(const void *buf, uint32_t n)   // 0x490b90
{
	if (!m_tab || m_tab->IsReadOnly()) return false;
	uint32_t off = 0, done = 0;
	while (done != n) {
		uint32_t avail = kWadData - m_cur;
		if (avail > n - done) {
			std::memcpy(m_blk + 4 + m_cur, (const uint8_t *)buf + off, n - done);
			m_dirty = true;
			m_pos += n - done;
			m_cur += n - done;
			done = n;
		} else {
			std::memcpy(m_blk + 4 + m_cur, (const uint8_t *)buf + off, avail);
			m_dirty = true;
			m_pos += avail;
			m_cur += avail;
			done += avail;
			off += avail;
			if (Next() == 0) {
				// a full block: the next block is allocated at once (also when nothing more follows)
				uint32_t id = m_tab->AllocBlock();
				if (id == 0) return false;
				SetNext(id);
				if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
				m_dirty = true;
				m_curBlock = Next();
				SetNext(0);
				m_lastBlock = m_curBlock;
				m_lenChanged = true;
				AppendBlockId(m_lastBlock);
			} else {
				if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
				m_curBlock = Next();
				if (!m_tab->ReadBlock(m_blk, m_curBlock)) return false;
				m_dirty = false;
			}
			m_cur = 0;
		}
		if (m_pos > m_len) {
			m_len = m_pos;
			m_lenChanged = true;
		}
	}
	return true;
}

bool SubFile::Seek(int32_t off, int whence)   // 0x491200 (equivalent row)
{
	if (!m_tab) return false;
	uint32_t p;
	switch (whence) {
	case kSeekEnd: p = m_len + (uint32_t)off; break;
	case kSeekCurrent: p = m_pos + (uint32_t)off; break;
	default: p = (uint32_t)off; break;
	}
	if (p > m_len) return false;
	if (m_hasIndex) {
		uint32_t rem = p % kWadData;
		size_t k = p / kWadData;
		if (k >= m_index.size()) return false;   // PORT: the original read past its array
		uint32_t id = m_index[k];
		if (id == m_curBlock) {
			m_pos = p;
			m_cur = rem;
			return true;
		}
		if (m_dirty) {
			if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
			m_dirty = false;
		}
		m_curBlock = id;
		m_pos = p;
		m_cur = rem;
		if (!m_tab->ReadBlock(m_blk, id)) return false;
		m_dirty = false;
		return true;
	}
	if (m_dirty) {
		if (!m_tab->WriteBlock(m_blk, m_curBlock)) return false;
		m_dirty = false;
	}
	uint32_t id = m_firstBlock;
	uint32_t done = 0;
	m_pos = 0;
	m_cur = 0;
	m_curBlock = id;
	m_tab->ReadBlock(m_blk, id);
	m_dirty = false;
	while (done != p) {
		if (p - done >= kWadData) {
			id = Next();
			m_pos += kWadData;
			done += kWadData;
			m_tab->ReadBlock(m_blk, id);
			m_dirty = false;
			m_curBlock = id;
		} else {
			m_curBlock = id;
			m_pos += p - done;
			m_cur = p - done;
			done = p;
		}
	}
	return true;
}

bool SubFile::Rename(const std::string &n)   // 0x4913b0
{
	if (!m_wad || !m_wad->Rename(m_name, n)) return false;
	m_name = n;
	return true;
}

bool SubFile::LoadIndex()   // 0x490d30 (equivalent row)
{
	m_index.clear();
	m_hasIndex = false;
	m_indexDirty = false;
	WadEntry e;
	if (!m_wad->GetEntry(m_name, &e)) return false;   // the original threw
	if (e.indexBlock == 0) return false;
	uint8_t blk[kWadBlock];
	if (!m_tab->ReadBlock(blk, e.indexBlock)) return false;
	uint32_t cap = Le(blk + 4);
	if (cap > (1u << 22)) return false;   // PORT: a damaged count
	m_index.reserve(cap);
	unsigned k = 1;
	int guard = 0;
	while (m_index.size() != cap) {
		for (unsigned j = k; j < 0xff && m_index.size() < cap; j++) m_index.push_back(Le(blk + 4 * (j + 1)));
		if (m_index.size() == cap) break;
		if (!m_tab->ReadBlock(blk, Le(blk))) return false;
		k = 0;
		if (++guard > 1 << 16) return false;
	}
	m_hasIndex = true;
	return true;
}

void SubFile::AppendBlockId(uint32_t blk)   // 0x491150
{
	if (!m_hasIndex) return;
	m_index.push_back(blk);
	m_indexDirty = true;
}

bool SubFile::SaveIndex()   // 0x490f50
{
	if (!m_hasIndex || m_index.empty() || !m_indexDirty) return true;
	WadEntry ent;
	if (!m_wad->GetEntry(m_name, &ent)) return false;
	uint32_t blk = ent.indexBlock;
	if (!blk) {
		blk = m_tab->AllocBlock();
		if (!blk) return false;
	}
	ent.indexBlock = blk;
	uint8_t buf[kWadBlock];
	if (!m_tab->ReadBlock(buf, blk)) return false;
	PutLe(buf + 4, (uint32_t)m_index.size());
	uint32_t prev = blk;
	unsigned j = 1;
	size_t i = 0;
	while (i < m_index.size()) {
		for (unsigned k = j; k < 0xff && i < m_index.size(); k++, i++) PutLe(buf + 4 * (k + 1), m_index[i]);
		if (i != m_index.size()) {
			blk = Le(buf);
			if (!blk) {
				blk = m_tab->AllocBlock();
				if (!blk) return false;
			}
			PutLe(buf, blk);
			if (!m_tab->WriteBlock(buf, prev)) return false;
			if (!m_tab->ReadBlock(buf, blk)) return false;
			prev = blk;
			j = 0;
		} else {
			uint32_t next = Le(buf);
			PutLe(buf, 0);
			if (!m_tab->WriteBlock(buf, prev)) return false;
			// PORT: the original freed the block AFTER each surplus index block and finally block 0 (the header);
			// the port frees the surplus blocks themselves
			int guard = 0;
			while (next && ++guard < 1 << 16) {
				uint8_t nb[kWadBlock];
				if (!m_tab->ReadBlock(nb, next)) break;
				uint32_t after = Le(nb);
				m_tab->FreeBlock(next);
				next = after;
			}
		}
	}
	m_indexDirty = false;
	return m_wad->StoreEntry(m_name, ent);
}

} // namespace pb
