// rof.cpp -- RofDirectory (CROFDirectory, TU 54) and RofFile (CROFFile, TU 55).
#include "pb/rof.h"
#include "pb/disk.h"
#include "pb/le.h"
#include "pb/text.h"
#include <algorithm>
#include <cstring>

namespace pb {

// ---------------------------------------------------------------- RofDirectory

namespace {
class RofFind : public FindFile {
public:
	const RofDirectory *dir = nullptr;
	uint32_t index = 0;                                                            // +0x10c
	bool IsDirectory() override { return (dir->Entry(index).flags & 1) != 0; }    // 0x491ba0
	std::string Name() override { return dir->EntryName(index); }                 // 0x491bc0
};
} // namespace

RofDirectory::~RofDirectory()   // 0x4915d0
{
	RofDirectory::Close();
}

std::unique_ptr<File> RofDirectory::NewMemberFile() { return std::unique_ptr<File>(new RofFile); }

bool RofDirectory::Open(const std::string &name, Directory *parent)   // 0x4916c0
{
	if (parent) {
		// PORT: the original casts without a check and would crash on a parent that is not a ROF directory
		if (parent->Kind() != DirKind::Rof)
			return false;
		m_rof = static_cast<RofDirectory *>(parent);
		RofEntry e;
		if (!m_rof->Lookup(name, e)) {
			m_rof = nullptr;
			return false;
		}
		m_off = e.offset;
		m_file = m_rof->m_file;
	} else {
		m_ownFile.reset(new DiskFile);
		m_ownFile->Open(name, nullptr, true);
		if (!m_ownFile->IsOpen()) {
			m_ownFile.reset();
			return false;
		}
		m_file = m_ownFile.get();
		m_off = 0;
	}
	// PORT: every field is read through little-endian readers, and a block that cannot fit the archive is refused
	// (the original allocated whatever the counts said). On a failure the directory is left closed.
	auto fail = [this]() { Close(); return false; };
	m_file->Seek((int32_t)m_off, kSeekBegin);
	uint8_t head[8];
	if (!m_file->Read(head, 8)) return fail();
	m_count = LeU32(head);
	m_nameLen = LeU32(head + 4);
	uint64_t need = (uint64_t)m_count * 20u + m_nameLen;
	if ((uint64_t)m_off + 8u + need > m_file->Size()) return fail();
	m_file->Seek((int32_t)m_off + 8, kSeekBegin);   // (Size() restores the position; this is only defensive)
	std::vector<uint8_t> raw((size_t)m_count * 20u);
	if (m_count && !m_file->Read(raw.data(), (uint32_t)raw.size())) return fail();
	m_ents.resize(m_count);
	for (uint32_t i = 0; i < m_count; i++) {
		const uint8_t *p = raw.data() + (size_t)i * 20u;
		m_ents[i].offset = LeU32(p);
		m_ents[i].length = LeU32(p + 4);
		m_ents[i].flags = LeU32(p + 8);
		m_ents[i].nameLen = LeU32(p + 12);
		m_ents[i].nameOff = LeU32(p + 16);
	}
	m_nameBlock.assign(m_nameLen, 0);
	if (m_nameLen && !m_file->Read(m_nameBlock.data(), m_nameLen)) return fail();
	m_loaded = true;
	if (m_rof)
		m_rof->m_kids.push_back(this);
	m_path = name;
	BuildNameMap();
	return true;
}

std::string RofDirectory::EntryName(uint32_t i) const
{
	if (i >= m_ents.size()) return std::string();
	uint32_t off = m_ents[i].nameOff;
	if (off >= m_nameBlock.size()) return std::string();
	const char *s = m_nameBlock.data() + off;
	size_t max = m_nameBlock.size() - off;
	size_t n = 0;
	while (n < max && s[n]) n++;
	return std::string(s, n);
}

void RofDirectory::BuildNameMap()   // 0x491e00
{
	for (uint32_t i = 0; i < m_count; i++)
		m_names[EntryName(i)] = m_ents[i];
}

bool RofDirectory::Lookup(const std::string &name, RofEntry &out) const   // 0x491a30
{
	auto it = m_names.find(UpperCp1252(name));
	if (it == m_names.end())
		return false;
	out = it->second;
	return true;
}

// PORT: an empty directory gives no handle. The original returned one positioned on entry 0 of an empty table
// (a read past the allocation); two such directories ship (LEVEL.0\PUZZLE.6.CHIS, LEVEL.0\PUZZLE.8.RUB).
std::unique_ptr<FindFile> RofDirectory::FindFirst(const std::string &)   // 0x491b50
{
	if (!m_loaded || m_count == 0)
		return nullptr;
	std::unique_ptr<RofFind> f(new RofFind);
	f->dir = this;
	f->index = 0;
	return std::unique_ptr<FindFile>(f.release());
}

bool RofDirectory::FindNext(FindFile &f)   // 0x491c20
{
	RofFind *rf = dynamic_cast<RofFind *>(&f);
	if (!rf) return false;
	return ++rf->index < m_count;
}

void RofDirectory::RemoveChild(RofDirectory *d)   // 0x491c60
{
	auto it = std::find(m_kids.begin(), m_kids.end(), d);
	if (it != m_kids.end())
		m_kids.erase(it);
}

bool RofDirectory::Close()   // 0x491cb0
{
	while (!m_kids.empty())
		m_kids.front()->Close();             // each child removes itself from m_kids
	if (!m_rof && m_ownFile) {
		m_ownFile->Close();
		m_ownFile.reset();
	} else if (m_rof) {
		m_rof->RemoveChild(this);
	}
	m_path.clear();
	m_rof = nullptr;
	m_file = nullptr;
	m_kids.clear();
	m_names.clear();
	m_ents.clear();
	m_nameBlock.clear();
	m_count = 0;
	m_nameLen = 0;
	m_loaded = false;
	return true;
}

// ---------------------------------------------------------------- RofFile

bool RofFile::Open(const std::string &name, Directory *parent, bool)   // 0x492c30
{
	if (!parent || parent->Kind() != DirKind::Rof)
		return false;
	m_dir = static_cast<RofDirectory *>(parent);
	if (!m_dir->Lookup(name, m_entry))
		return false;
	File *s = m_dir->ArchiveFile();
	if (!s)
		return false;
	s->Seek((int32_t)m_entry.offset, kSeekBegin);
	// PORT: zero-filled; the original ignored the result of each piece read (a truncated archive gave heap garbage)
	m_data.assign(m_entry.length, 0);
	m_readFailed = false;
	for (uint32_t done = 0; done < m_entry.length;) {
		uint32_t rem = m_entry.length - done;
		uint32_t k = rem < 0x4000 ? rem : 0x4000;
		if (!s->Read(m_data.data() + done, k))
			m_readFailed = true;
		done += k;
	}
	m_loaded = true;
	m_len = m_entry.length;
	DetectPacking();
	return true;
}

bool RofFile::Close()   // 0x492d30
{
	if (IsOpen()) {
		m_data.clear();
		m_data.shrink_to_fit();
		m_loaded = false;
		m_dir = nullptr;
	}
	return true;
}

bool RofFile::Seek(int32_t off, int origin)   // 0x492d60
{
	int64_t pos;
	switch (origin) {
	case kSeekCurrent: pos = (int64_t)(int32_t)m_pos + off; break;
	case kSeekEnd: pos = (int64_t)m_len - off; break;
	default: pos = off; break;
	}
	if (pos < 0 || pos > (int64_t)m_len)
		return false;
	m_pos = (uint32_t)pos;
	return true;
}

bool RofFile::ReadRaw(void *buf, uint32_t n)   // 0x492dc0
{
	if (m_len - m_pos < n)
		return false;
	if (n) std::memcpy(buf, m_data.data() + m_pos, n);
	m_pos += n;
	return true;
}

} // namespace pb
