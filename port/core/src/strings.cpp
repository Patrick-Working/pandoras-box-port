// strings.cpp -- PE RT_STRING reader and the game's five string modules.
#include "pb/strings.h"
#include "pb/disk.h"
#include "pb/le.h"
#include "pb/text.h"

#include <functional>

namespace pb {

namespace {

struct Section { uint32_t va, vsize, rawSize, rawPtr; };

bool RvaToOffset(const std::vector<Section> &secs, uint32_t rva, uint32_t &off)
{
	for (const Section &s : secs) {
		uint32_t span = s.vsize > s.rawSize ? s.vsize : s.rawSize;
		if (rva >= s.va && rva - s.va < span) {
			uint32_t d = rva - s.va;
			if (d >= s.rawSize) return false;          // in the zero-filled tail of the section
			off = s.rawPtr + d;
			return true;
		}
	}
	return false;
}

} // namespace

bool PeStringTable::LoadImage(const std::vector<uint8_t> &image, std::string *error)
{
	m_strings.clear();
	m_lang = 0;
	auto fail = [&](const char *why) { if (error) *error = why; m_strings.clear(); return false; };
	ByteReader r(image.data(), image.size());
	uint16_t mz = 0;
	uint32_t peOff = 0, sig = 0;
	if (!r.U16(0, mz) || mz != 0x5A4D) return fail("no MZ header");
	if (!r.U32(0x3C, peOff) || !r.U32(peOff, sig) || sig != 0x00004550) return fail("no PE signature");
	uint16_t nsec = 0, optSize = 0, magic = 0;
	if (!r.U16(peOff + 6, nsec) || !r.U16(peOff + 20, optSize)) return fail("truncated file header");
	size_t opt = (size_t)peOff + 24;
	if (!r.U16(opt, magic)) return fail("truncated optional header");
	size_t ddBase, nddOff;
	if (magic == 0x10B) { ddBase = opt + 96; nddOff = opt + 92; }
	else if (magic == 0x20B) { ddBase = opt + 112; nddOff = opt + 108; }
	else return fail("unknown optional header");
	uint32_t ndd = 0, resRva = 0, resSize = 0;
	if (!r.U32(nddOff, ndd) || ndd < 3) return fail("no resource directory entry");
	if (!r.U32(ddBase + 16, resRva) || !r.U32(ddBase + 20, resSize)) return fail("truncated data directory");
	if (resRva == 0) return fail("no resources");
	std::vector<Section> secs;
	size_t sb = opt + optSize;
	for (uint16_t i = 0; i < nsec; i++) {
		Section s;
		size_t o = sb + (size_t)i * 40;
		if (!r.U32(o + 8, s.vsize) || !r.U32(o + 12, s.va) || !r.U32(o + 16, s.rawSize) || !r.U32(o + 20, s.rawPtr))
			return fail("truncated section table");
		secs.push_back(s);
	}
	uint32_t base = 0;
	if (!RvaToOffset(secs, resRva, base)) return fail("resource directory outside the sections");

	// one IMAGE_RESOURCE_DIRECTORY: its entries (id, offset)
	struct Ent { uint32_t id, off; };
	auto entries = [&](uint32_t dirOff, std::vector<Ent> &out) {
		out.clear();
		uint16_t nn = 0, ni = 0;
		if (!r.U16((size_t)base + dirOff + 12, nn) || !r.U16((size_t)base + dirOff + 14, ni)) return false;
		for (uint32_t i = 0; i < (uint32_t)nn + ni; i++) {
			Ent e;
			size_t o = (size_t)base + dirOff + 16 + (size_t)i * 8;
			if (!r.U32(o, e.id) || !r.U32(o + 4, e.off)) return false;
			out.push_back(e);
		}
		return true;
	};
	std::vector<Ent> types, blocks, langs;
	if (!entries(0, types)) return fail("bad resource root");
	bool sawString = false;
	m_menus.clear();
	for (const Ent &t : types) {   // RT_MENU (4): the raw templates by id (M9: the drop-down menu 0x69 of LANGENU)
		if ((t.id & 0x80000000u) || t.id != 4 || !(t.off & 0x80000000u)) continue;
		std::vector<Ent> ids, ls;
		if (!entries(t.off & 0x7FFFFFFFu, ids)) continue;
		for (const Ent &m : ids) {
			if ((m.id & 0x80000000u) || !(m.off & 0x80000000u) || !entries(m.off & 0x7FFFFFFFu, ls) || ls.empty()) continue;
			uint32_t dataRva = 0, dataSize = 0, p = 0;
			if (ls[0].off & 0x80000000u) continue;
			if (!r.U32((size_t)base + ls[0].off, dataRva) || !r.U32((size_t)base + ls[0].off + 4, dataSize)) continue;
			if (!RvaToOffset(secs, dataRva, p) || !r.Has(p, dataSize)) continue;
			m_menus[m.id].assign(image.begin() + p, image.begin() + p + dataSize);
		}
	}
	for (const Ent &t : types) {
		if ((t.id & 0x80000000u) || t.id != 6 || !(t.off & 0x80000000u)) continue;   // RT_STRING
		sawString = true;
		if (!entries(t.off & 0x7FFFFFFFu, blocks)) return fail("bad RT_STRING directory");
		for (const Ent &b : blocks) {
			if ((b.id & 0x80000000u) || !(b.off & 0x80000000u) || b.id == 0) continue;
			if (!entries(b.off & 0x7FFFFFFFu, langs) || langs.empty()) return fail("bad string block");
			// One language per block in the shipped files (0x409). LoadStringA would pick by the thread's
			// language; the port takes the first entry.
			const Ent &l = langs[0];
			if (l.off & 0x80000000u) return fail("unexpected nesting");
			if (!m_lang) m_lang = (uint16_t)l.id;
			uint32_t dataRva = 0, dataSize = 0, p = 0;
			if (!r.U32((size_t)base + l.off, dataRva) || !r.U32((size_t)base + l.off + 4, dataSize))
				return fail("bad data entry");
			if (!RvaToOffset(secs, dataRva, p) || !r.Has(p, dataSize)) return fail("string block outside the file");
			uint32_t end = p + dataSize;
			for (uint32_t i = 0; i < 16; i++) {
				uint16_t n = 0;
				if (p + 2 > end || !r.U16(p, n)) return fail("truncated string block");
				p += 2;
				if ((uint64_t)p + 2u * n > end) return fail("string past its block");
				if (n) {
					std::u16string s;
					s.reserve(n);
					for (uint16_t k = 0; k < n; k++) s.push_back((char16_t)LeU16(image.data() + p + 2u * k));
					m_strings[(b.id - 1) * 16 + i] = s;
				}
				p += 2u * n;
			}
		}
	}
	if (!sawString) return fail("no RT_STRING resources");
	return true;
}

bool PeStringTable::LoadFile(const std::string &gamePath, std::string *error)
{
	DiskFile f;
	if (!f.Open(gamePath, nullptr, true)) {
		if (error) *error = "cannot open " + gamePath;
		return false;
	}
	std::vector<uint8_t> image(f.Size());
	f.Seek(0, kSeekBegin);
	if (!image.empty() && !f.Read(image.data(), (uint32_t)image.size())) {
		if (error) *error = "cannot read " + gamePath;
		return false;
	}
	return LoadImage(image, error);
}

bool PeStringTable::GetUtf16(uint32_t id, std::u16string &out) const
{
	auto it = m_strings.find(id);
	if (it == m_strings.end()) { out.clear(); return false; }
	out = it->second;
	return true;
}

bool PeStringTable::Get(uint32_t id, std::string &out) const   // CStr::LoadString 0x514130 / StrLoadString 0x514360
{
	std::u16string w;
	if (!GetUtf16(id, w)) { out.clear(); return false; }
	out = Utf16ToCp1252(w);
	return true;
}

// a MENU template (MENUITEMTEMPLATEHEADER, then items: u16 flags [u16 id unless MF_POPUP] UTF-16 text; MF_END 0x80 ends
// a level): the items of the popup number `popup` (0 = the first), in order
bool PeStringTable::GetMenuItems(uint32_t menuId, int popup, std::vector<MenuItem> &out) const
{
	out.clear();
	auto it = m_menus.find(menuId);
	if (it == m_menus.end() || it->second.size() < 4) return false;
	const std::vector<uint8_t> &d = it->second;
	size_t p = 4 + LeU16(d.data() + 2);
	auto u16 = [&](uint16_t &v) { if (p + 2 > d.size()) return false; v = LeU16(d.data() + p); p += 2; return true; };
	auto text = [&](std::string &s) {
		std::u16string w;
		uint16_t c;
		while (u16(c) && c) w.push_back((char16_t)c);
		s = Utf16ToCp1252(w);
	};
	int pop = -1;
	// one level: items until the one with MF_END; a popup's items follow it as a nested level
	std::function<bool(int, bool)> level = [&](int depth, bool keep) -> bool {
		for (;;) {
			uint16_t fl = 0, id = 0;
			if (!u16(fl)) return false;
			bool isPopup = (fl & 0x10) != 0;
			if (!isPopup && !u16(id)) return false;
			std::string s;
			text(s);
			if (keep && depth == 1) out.push_back(MenuItem{id, fl, s});
			if (isPopup) {
				if (depth == 0) pop++;
				if (depth > 8 || !level(depth + 1, depth == 0 && pop == popup)) return false;
			}
			if (fl & 0x80) return true;
		}
	};
	level(0, false);
	return !out.empty();
}

size_t PeStringTable::UnmappableCount() const
{
	size_t n = 0;
	for (auto &kv : m_strings) {
		bool lossy = false;
		Utf16ToCp1252(kv.second, &lossy);
		if (lossy) n++;
	}
	return n;
}

// ---------------------------------------------------------------- StringTables

static bool LoadFromDirs(PeStringTable &t, const std::vector<std::string> &dirs, const std::string &name, std::string &where)
{
	for (const std::string &d : dirs) {
		std::string path = d.empty() ? name : d + "\\" + name;
		DiskFile probe;
		if (!probe.Open(path, nullptr, true))
			continue;
		probe.Close();
		where = path;
		return t.LoadFile(path);
	}
	return false;
}

bool StringTables::Load(const std::vector<std::string> &searchDirs, const std::string &exeName)
{
	m_error.clear();
	m_errorId = 0;
	if (!exeName.empty()
		&& !LoadFromDirs(m_tables[(int)StringModule::Exe], searchDirs, exeName, m_paths[(int)StringModule::Exe])) {
		m_error = "executable " + exeName + " not found or without string resources";
		return false;
	}
	struct Dll { StringModule m; const char *file; uint32_t msg; };
	static const Dll dlls[4] = {
		{StringModule::Lang, "langenu.dll", 0x424},
		{StringModule::State, "statenu.dll", 0x425},
		{StringModule::Puz, "puzenu.dll", 0x426},
		{StringModule::Name, "nameenu.dll", 0x427},
	};
	bool langLoaded = false;
	for (const Dll &d : dlls) {
		if (LoadFromDirs(m_tables[(int)d.m], searchDirs, d.file, m_paths[(int)d.m])) {
			if (d.m == StringModule::Lang) langLoaded = true;
			continue;
		}
		m_errorId = d.msg;
		// CStr((const char *)id, g_005ba530): LANGENU's handle, still NULL (= the executable) when LANGENU failed
		Get(langLoaded ? StringModule::Lang : StringModule::Exe, d.msg, m_error);
		if (m_error.empty()) m_error = std::string(d.file) + " not found";
		return false;
	}
	return true;
}

bool StringTables::Get(StringModule m, uint32_t id, std::string &out) const
{
	return m_tables[(int)m].Get(id, out);
}

const PeStringTable &StringTables::Table(StringModule m) const { return m_tables[(int)m]; }
std::string StringTables::FoundPath(StringModule m) const { return m_paths[(int)m]; }

} // namespace pb
