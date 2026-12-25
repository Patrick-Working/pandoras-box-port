// help.cpp -- pb/help.h: the MediaView 2.0 title reader and the topic layout / paint (milestone M7, D-help).
// Format: docs/HELP_FORMAT.md (HELP1's decoding of the owner's files); layout rules: HELP_FORMAT.md section 3 (measured
// on the retail game's pictures). No MediaView code or data is in the port.
#include "pb/help.h"
#include "pb/os_files.h"
#include "pb/surface.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace pb {
namespace help {
using namespace pbwin;

uint32_t ContextHash(const std::string &name)
{
	uint32_t h = 0;
	for (unsigned char c : name) {
		int u = (c >= 'a' && c <= 'z') ? c - 32 : c;
		int v = u == '0' ? 10 : u - '0';
		h = h * 43u + (uint32_t)v;
	}
	return h;
}

int FontDesc::Ppem() const
{
	int pt = height < 0 ? -height : height;
	if (zoom != 1) return (int)std::lround(pt * 4 / 3. * zoom);
	return (pt * 96 * 2 + 72) / (72 * 2);   // round(pt * 4 / 3)
}

namespace {

uint32_t U32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t U16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

// A bounded reader: every read past the end sets `bad` (the record is then refused, never read out of bounds).
struct Rd {
	const uint8_t *p;
	size_t n, i = 0;
	bool bad = false;
	Rd(const uint8_t *d, size_t len) : p(d), n(len) {}
	bool Have(size_t k) { if (i + k > n) { bad = true; return false; } return true; }
	uint8_t B() { return Have(1) ? p[i++] : 0; }
	uint16_t W() { if (!Have(2)) return 0; uint16_t v = U16(p + i); i += 2; return v; }
	uint32_t D() { if (!Have(4)) return 0; uint32_t v = U32(p + i); i += 4; return v; }
	uint32_t Varint() {
		uint32_t v = 0;
		for (int sh = 0; sh < 35; sh += 7) {
			uint8_t c = B();
			v |= (uint32_t)(c & 0x7f) << sh;
			if (!(c & 0x80) || bad) return v;
		}
		bad = true;
		return v;
	}
	// WinHelp compressed numbers: clong (lsb 0: u16 >> 1 - 0x4000; 1: u32 >> 1 - 0x40000000), cushort (lsb 0: u8 >> 1;
	// 1: u16 >> 1), csshort (cushort - 0x40 / - 0x4000)
	int32_t CLong() {
		if (!Have(1)) return 0;
		if (p[i] & 1) return (int32_t)(D() >> 1) - 0x40000000;
		return (int32_t)(W() >> 1) - 0x4000;
	}
	uint32_t CUShort() {
		if (!Have(1)) return 0;
		if (p[i] & 1) return W() >> 1;
		return B() >> 1;
	}
	int32_t CSShort() {
		if (!Have(1)) return 0;
		if (p[i] & 1) return (int32_t)(W() >> 1) - 0x4000;
		return (int32_t)(B() >> 1) - 0x40;
	}
};

void Border(Rd &r)
{
	uint16_t fl = r.W();
	if (fl & 0xc0) r.i += 10;
	if (fl & 1)
		for (uint16_t bit : {2, 4, 8, 0x10})
			if (fl & bit) r.i += 10;
	if (r.i > r.n) r.bad = true;
}

ParaInfo ReadPara(Rd &r)
{
	ParaInfo pi;
	pi.textOffset = r.CLong();
	uint16_t w = r.W(), bits = r.W();
	pi.align = (bits >> 10) & 3;
	if (bits & 1) r.CLong();
	if (bits & 2) pi.spaceBefore = r.CSShort();
	if (bits & 4) pi.spaceAfter = r.CSShort();
	if (bits & 8) pi.lineSpacing = r.CSShort();
	if (bits & 0x10) pi.leftIndent = r.CSShort();
	if (bits & 0x20) pi.rightIndent = r.CSShort();
	if (bits & 0x40) pi.firstIndent = r.CSShort();
	if (bits & 0x80) pi.tabInterval = r.CSShort();
	if (bits & 0x100) Border(r);
	if (bits & 0x200) {
		int32_t n = r.CSShort();
		for (int32_t k = 0; k < n && !r.bad; k++) {
			uint32_t pos = r.CUShort();
			if (pos & 0x4000) r.CUShort();
			pi.tabs.push_back((int32_t)(pos & 0x3fff));
		}
	}
	if (w & 1) r.CSShort();
	return pi;
}

struct Cmd { int op; int arg; std::string obj; };

// the formatting commands up to and including 0xFF
bool ReadCommands(Rd &r, std::vector<Cmd> &out)
{
	for (;;) {
		uint8_t op = r.B();
		if (r.bad) return false;
		if (op >= 0x60 && op <= 0x6f) out.push_back({0x60, op & 0xf, {}});
		else if (op == 0x70) out.push_back({0x60, r.B(), {}});
		else if (op == 0x80) out.push_back({0x60, r.W(), {}});
		else if (op == 0x81 || op == 0x82 || op == 0x83 || op == 0x89 || op == 0x8b || op == 0x8c) out.push_back({op, 0, {}});
		else if (op == 0x85) { r.W(); out.push_back({op, 0, {}}); }
		else if (op == 0x86 || op == 0x87 || op == 0x88) {
			uint8_t typ = r.B();
			int32_t size = r.CLong();
			if (typ > 0x10) r.CUShort();
			if (size < 0 || !r.Have((size_t)size)) return false;
			std::string arg;
			if (typ == 5 && size > 6) {   // embedded window: 6 bytes, then "class\0class\0argument\0"
				const char *s = (const char *)r.p + r.i + 6;
				size_t len = (size_t)size - 6, k = 0;
				std::vector<std::string> parts;
				while (k < len) {
					size_t e = k;
					while (e < len && s[e]) e++;
					if (e > k) parts.emplace_back(s + k, e - k);
					k = e + 1;
				}
				if (!parts.empty()) arg = parts.back();
			}
			r.i += (size_t)size;
			out.push_back({0x86, typ, arg});
		} else if (op == 0x20 || op == 0x21 || op == 0x22) {
			r.i += op == 0x20 ? 4 : op == 0x21 ? 2 : 6;
			if (r.i > r.n) { r.bad = true; return false; }
			out.push_back({op, 0, {}});
		} else if (op == 0xff) return true;
		else return false;   // an unknown command: the record is refused
	}
}

// strings (NUL-terminated) paired with commands: string i precedes command i, the last string precedes 0xFF
bool Pair(const std::vector<Cmd> &cmds, const uint8_t *t, size_t tn, std::vector<Item> &items)
{
	std::vector<std::string> strs;
	size_t k = 0;
	while (k < tn) {
		size_t e = k;
		while (e < tn && t[e]) e++;
		if (e >= tn) return false;   // not terminated
		strs.emplace_back((const char *)t + k, e - k);
		k = e + 1;
	}
	if (strs.size() != cmds.size() + 1) return false;
	int font = -1;
	for (size_t i = 0; i < strs.size(); i++) {
		if (!strs[i].empty()) items.push_back(Item{Item::Text, strs[i], font});
		if (i >= cmds.size()) break;
		const Cmd &c = cmds[i];
		switch (c.op) {
		case 0x60: font = c.arg; break;
		case 0x81: items.push_back(Item{Item::LineBreak, {}, font}); break;
		case 0x82: items.push_back(Item{Item::ParEnd, {}, font}); break;
		case 0x83: items.push_back(Item{Item::Tab, {}, font}); break;
		case 0x8b: items.push_back(Item{Item::Nbsp, {}, font}); break;
		case 0x8c: items.push_back(Item{Item::NbHyphen, {}, font}); break;
		case 0x86: items.push_back(Item{Item::Object, c.obj, font}); break;
		default: items.push_back(Item{Item::Other, {}, font}); break;
		}
	}
	return true;
}

bool ReadRecord(const uint8_t *c, size_t cn, const uint8_t *t, size_t tn, Record &rec)
{
	Rd r(c, cn);
	rec.type = r.B();
	int32_t size = r.CLong();
	uint32_t tlen = r.CUShort();
	if (r.bad || tlen != tn || size < 0 || (size_t)size != cn - r.i) return false;
	if (rec.type == 0x20) {
		rec.info = ReadPara(r);
		std::vector<Cmd> cmds;
		if (r.bad || !ReadCommands(r, cmds)) return false;
		if (!Pair(cmds, t, tn, rec.items)) return false;
	} else if (rec.type == 0x23) {
		rec.columns = r.B();
		r.B();
		rec.tw2 = r.W(); rec.tw4 = r.W(); rec.tw6 = r.W();
		for (int k = 0; k < rec.columns && !r.bad; k++) {
			int a = r.W(), b = r.W();
			rec.colAB.push_back({a, b});
			Border(r);
		}
		size_t used = 0;
		for (;;) {
			int16_t col = (int16_t)r.W();
			if (r.bad) return false;
			if (col == -1) break;
			Cell cell;
			cell.column = col;
			uint8_t ctyp = r.B();
			int32_t csize = r.CLong();
			uint32_t ctlen = r.CUShort();
			size_t start = r.i;
			cell.info = ReadPara(r);
			std::vector<Cmd> cmds;
			if (r.bad || ctyp != 0x20 || !ReadCommands(r, cmds) || (int32_t)(r.i - start) != csize) return false;
			size_t off = (size_t)cell.info.textOffset;
			if (off + ctlen > tn) return false;
			if (!Pair(cmds, t + off, ctlen, cell.items)) return false;
			used += ctlen;
			rec.cells.push_back(std::move(cell));
		}
		if (used != tn) return false;
	} else {
		return false;
	}
	return !r.bad && r.i == cn;
}

} // namespace

bool Title::Open(const std::string &gamePath)
{
	std::vector<uint8_t> b;
	if (!os::ReadWhole(gamePath, b)) {
		error = "cannot read " + gamePath;
		m_data.clear();
		return false;
	}
	return Parse(std::move(b));
}

bool Title::Parse(std::vector<uint8_t> b)
{
	m_data.clear();
	m_dir.clear();
	m_fonts.clear();
	if (b.size() < 0x30 || U32(b.data()) != 0x01045F3Fu) { error = "not a MediaView 2.0 title"; return false; }
	uint64_t dirOff = U32(b.data() + 4) | (uint64_t)U32(b.data() + 8) << 32;
	uint64_t fsize = U32(b.data() + 0x14) | (uint64_t)U32(b.data() + 0x18) << 32;
	if (fsize != b.size() || dirOff + 0x30 + 12 > b.size()) { error = "title header: sizes"; return false; }
	const uint8_t *d = b.data() + dirOff;
	if (U16(d) != 0x293B) { error = "directory: not a B-tree"; return false; }
	uint16_t nlevels = U16(d + 22 + 20);
	if (nlevels != 1) { error = "directory: more than one level"; return false; }
	uint16_t psize = U16(d + 4);
	Rd r(d + 0x30, std::min<size_t>(psize, b.size() - dirOff - 0x30));
	r.W();
	uint16_t n = r.W();
	r.D(); r.D();
	for (unsigned k = 0; k < n && !r.bad; k++) {
		uint8_t len = r.B();
		if (!r.Have(len)) break;
		std::string name((const char *)r.p + r.i, len);
		r.i += len;
		uint32_t off = r.Varint(), size = r.Varint();
		r.B();
		if ((uint64_t)off + size > b.size()) { error = "directory entry outside the file: " + name; return false; }
		m_dir[name] = {off, size};
	}
	if (r.bad) { error = "directory: truncated"; return false; }
	m_data = std::move(b);
	// |FONT: u16 faces, descriptors, face offset, descriptor offset; faces 32 bytes; descriptors 44 bytes
	const uint8_t *f;
	size_t fn;
	if (File("|FONT", f, fn) && fn >= 8) {
		uint16_t nf = U16(f), nd = U16(f + 2), fo = U16(f + 4), dof = U16(f + 6);
		std::vector<std::string> faces;
		for (unsigned k = 0; k < nf && fo + 32u * (k + 1) <= fn; k++) {
			std::string s((const char *)f + fo + 32 * k, strnlen((const char *)f + fo + 32 * k, 32));
			size_t comma = s.find(',');
			faces.push_back(comma == std::string::npos ? s : s.substr(0, comma));
		}
		for (unsigned k = 0; k < nd && dof + 44u * (k + 1) <= fn; k++) {
			const uint8_t *o = f + dof + 44 * k;
			FontDesc fd;
			int16_t face = (int16_t)U16(o);
			fd.face = face >= 0 && (size_t)face < faces.size() ? faces[(size_t)face] : std::string();
			fd.height = (int32_t)U32(o + 14);
			fd.weight = (int32_t)U32(o + 30);
			fd.italic = o[34];
			fd.underline = o[35];
			fd.strikeOut = o[36];
			fd.charSet = o[37];
			fd.pitchFamily = o[41];
			m_fonts.push_back(fd);
		}
	}
	if (m_fonts.empty()) { error = "no |FONT table"; m_data.clear(); return false; }
	return true;
}

bool Title::File(const std::string &name, const uint8_t *&p, size_t &n) const
{
	auto it = m_dir.find(name);
	if (it == m_dir.end()) return false;
	p = m_data.data() + it->second.first;
	n = it->second.second;
	return true;
}

bool Title::Bitmap(const std::string &arg, int &w, int &h, std::vector<uint32_t> *rgb) const
{
	std::string name = !arg.empty() && arg[0] == '!' ? arg.substr(1) : arg;   // "!name" = a baggage file of the title
	const uint8_t *p = nullptr;
	size_t n = 0;
	if (!File(name, p, n)) {
		for (auto &kv : m_dir) {   // the directory's spelling may differ in case
			if (kv.first.size() != name.size()) continue;
			bool eq = true;
			for (size_t i = 0; i < name.size() && eq; i++) eq = std::tolower((unsigned char)kv.first[i]) == std::tolower((unsigned char)name[i]);
			if (eq) { File(kv.first, p, n); break; }
		}
	}
	if (!p || n < 54 || p[0] != 'B' || p[1] != 'M') return false;
	uint32_t off = U32(p + 10);
	int32_t bw = (int32_t)U32(p + 18), bh = (int32_t)U32(p + 22);
	uint16_t bpp = U16(p + 28);
	if (bpp != 24 || bw <= 0 || bw > 4096 || bh == 0 || bh > 4096 || bh < -4096) return false;
	w = bw;
	h = bh < 0 ? -bh : bh;
	if (!rgb) return true;
	size_t stride = ((size_t)w * 3 + 3) & ~(size_t)3;
	if (off + stride * (size_t)h > n) return false;
	rgb->assign((size_t)w * (size_t)h, 0);
	for (int y = 0; y < h; y++) {
		const uint8_t *row = p + off + stride * (size_t)(bh < 0 ? y : h - 1 - y);   // bottom-up unless the height is negative
		for (int x = 0; x < w; x++)
			(*rgb)[(size_t)y * (size_t)w + (size_t)x] = (uint32_t)row[x * 3 + 2] | (uint32_t)row[x * 3 + 1] << 8 | (uint32_t)row[x * 3] << 16;
	}
	return true;
}

std::vector<std::string> Title::FileNames() const
{
	std::vector<std::string> v;
	for (auto &kv : m_dir) v.push_back(kv.first);
	return v;
}

bool Title::FindTopic(const std::string &context, Topic &out) const
{
	out = Topic();
	out.context = context;
	out.hash = ContextHash(context);
	char nm[16];
	std::snprintf(nm, sizeof nm, ">%08X", out.hash);
	const uint8_t *p;
	size_t n;
	if (!File(nm, p, n)) { error = "no topic " + context; return false; }
	// 2 bytes key, 0x0C header, 0x0B body {0x04 commands, 0x05 text}, 0x0F
	Rd r(p, n);
	r.B(); r.B();
	if (r.B() != 0x0c) { error = "topic header"; return false; }
	uint32_t hl = r.Varint();
	if (!r.Have(hl)) { error = "topic header size"; return false; }
	Rd h(p + r.i, hl);
	r.i += hl;
	std::vector<std::pair<uint32_t, uint32_t>> pairs;   // per record: text bytes, command bytes
	while (h.i < h.n && !h.bad) {
		uint8_t op = h.B();
		if (op >= 0x20) {
			uint8_t len = h.B();
			if (!h.Have(len)) break;
			if (op == 0x23) {
				Rd v(h.p + h.i, len);
				uint32_t a = v.Varint(), bb = v.Varint();
				if (v.bad || v.i != len) { error = "record pair"; return false; }
				pairs.push_back({a, bb});
			}
			h.i += len;
		} else {
			h.Varint();
		}
	}
	if (h.bad) { error = "topic header truncated"; return false; }
	if (r.B() != 0x0b) { error = "topic body"; return false; }
	uint32_t bl = r.Varint();
	if (!r.Have(bl)) { error = "topic body size"; return false; }
	Rd body(p + r.i, bl);
	r.i += bl;
	if (r.B() != 0x0f || r.i != n) { error = "topic end"; return false; }
	if (body.B() != 4) { error = "command block"; return false; }
	uint32_t cl = body.Varint();
	if (!body.Have(cl)) { error = "command block size"; return false; }
	const uint8_t *cmd = body.p + body.i;
	body.i += cl;
	if (body.B() != 5) { error = "text block"; return false; }
	uint32_t tl = body.Varint();
	if (!body.Have(tl) || body.i + tl != body.n) { error = "text block size"; return false; }
	const uint8_t *txt = body.p + body.i;
	size_t ct = 0, cc = 0;
	for (auto &pr : pairs) {
		if (ct + pr.first > tl || cc + pr.second > cl) { error = "record outside the blocks"; return false; }
		Record rec;
		if (!ReadRecord(cmd + cc, pr.second, txt + ct, pr.first, rec)) {
			error = "record " + std::to_string(out.records.size()) + " does not decode";
			return false;
		}
		out.records.push_back(std::move(rec));
		ct += pr.first;
		cc += pr.second;
	}
	if (ct != tl || cc != cl) { error = "blocks not consumed"; return false; }
	return true;
}

// ================================================================ layout
namespace {

// Ascent / descent of the faces MediaView asked GDI for that are not the game's own BKANT.TTF (the help titles name
// Arial, Times New Roman, Symbol and MS Sans Serif for spacer lines and the bullet; no text is drawn in them except the
// Symbol bullet). Font facts of the Windows core fonts (their VDMX records from 8 pixels per em, below that the OS/2
// Windows ascent / descent scaled and rounded, the rule measured on the retail pictures), ppem 1..24. A port without
// these system fonts keeps the same line heights.
struct HostFace { const char *name; uint8_t m[24][2]; };
const HostFace kHost[] = {
	{"Arial", {{1, 0}, {2, 0}, {3, 1}, {4, 1}, {5, 1}, {5, 1}, {6, 1}, {8, 2}, {9, 3}, {10, 3}, {11, 3}, {12, 3}, {13, 3},
		{13, 3}, {14, 3}, {15, 3}, {15, 4}, {17, 4}, {18, 4}, {19, 4}, {19, 5}, {20, 5}, {21, 5}, {21, 6}}},
	{"Times New Roman", {{1, 0}, {2, 0}, {3, 1}, {4, 1}, {4, 1}, {5, 1}, {6, 2}, {8, 2}, {10, 2}, {10, 2}, {11, 3}, {12, 3},
		{12, 3}, {13, 3}, {13, 4}, {15, 4}, {15, 4}, {16, 4}, {16, 5}, {17, 5}, {18, 5}, {20, 5}, {20, 6}, {21, 6}}},
	{"Symbol", {{1, 0}, {2, 0}, {3, 1}, {4, 1}, {5, 1}, {6, 1}, {7, 2}, {8, 2}, {9, 2}, {10, 2}, {11, 2}, {12, 3}, {13, 3},
		{14, 3}, {15, 4}, {16, 4}, {17, 4}, {18, 4}, {19, 4}, {20, 4}, {22, 5}, {22, 5}, {23, 5}, {24, 6}}},
	{"MS Sans Serif", {{1, 0}, {2, 0}, {3, 1}, {4, 1}, {5, 1}, {6, 1}, {6, 1}, {7, 2}, {10, 2}, {11, 2}, {11, 2}, {13, 2},
		{13, 3}, {14, 3}, {15, 3}, {16, 4}, {16, 4}, {18, 4}, {19, 5}, {20, 5}, {20, 5}, {21, 5}, {23, 6}, {23, 6}}},
};
// Book Antiqua (BKANT.TTF, OS/2 usWinAscent 1967 / usWinDescent 578, 2048 units) below 8 pixels per em: scaled and rounded
const uint8_t kBkantSmall[7][2] = {{1, 0}, {2, 1}, {3, 1}, {4, 1}, {5, 1}, {6, 2}, {7, 2}};

const HostFace *Host(const std::string &face)
{
	for (const HostFace &h : kHost)
		if (face == h.name) return &h;
	return nullptr;
}

bool IsSymbol(const FontDesc &f) { return f.charSet == 2; }

// the measuring DC: a memory DC on a 1 x 1 surface
HDC MeasureDC()
{
	static pb::Surface s(1, 1, 16);
	static HDC dc = CreateSurfaceDC(s);
	return dc;
}

HFONT MakeFont(const FontDesc &f)
{
	return CreateFontA(-f.Ppem(), 0, 0, 0, f.weight, f.italic, f.zoom == 1 ? f.underline : 0, f.strikeOut, f.charSet == 2 ? 0 : f.charSet,
		0, 0, 0, f.pitchFamily, f.face.c_str());
}

// The Symbol bullet (0xB7 in the Symbol font at 12 pixels per em, the only Symbol character the titles use): a round
// dot of 4 x 4 pixels with the corners off, 6 rows above the baseline at the pen position, advance 5 (measured on the
// retail pictures: Windows 98's Symbol glyph; a port without the system font draws the same dot).
const int kBulletAdvance = 5;

} // namespace

FontMetrics MetricsOf(const FontDesc &f)
{
	FontMetrics m;
	int ppem = f.Ppem();
	if (f.zoom != 1 && Host(f.face)) {                          // (UIX1: the table ends at 24)
		FontDesc one = f;
		one.zoom = 1;
		m = MetricsOf(one);
		m.ascent = (int)std::lround(m.ascent * f.zoom);
		m.descent = (int)std::lround(m.descent * f.zoom);
		return m;
	}
	if (const HostFace *h = Host(f.face)) {
		int k = std::min(std::max(ppem, 1), 24) - 1;
		m.ascent = h->m[k][0];
		m.descent = h->m[k][1];
		return m;
	}
	if (ppem < 8) {
		int k = std::max(ppem, 1) - 1;
		m.ascent = kBkantSmall[k][0];
		m.descent = kBkantSmall[k][1];
		return m;
	}
	HDC dc = MeasureDC();
	HFONT font = MakeFont(f);
	HGDIOBJ old = SelectObject(dc, font);
	TEXTMETRICA tm;
	GetTextMetricsA(dc, &tm);
	SelectObject(dc, old);
	DeleteObject(font);
	m.ascent = tm.tmAscent;
	m.descent = tm.tmDescent;
	return m;
}

int TextWidth(const FontDesc &f, const std::string &s)
{
	if (s.empty()) return 0;
	if (IsSymbol(f)) return (int)std::lround(kBulletAdvance * f.zoom) * (int)s.size();
	HDC dc = MeasureDC();
	HFONT font = MakeFont(f);
	HGDIOBJ old = SelectObject(dc, font);
	SIZE sz;
	GetTextExtentPoint32A(dc, s.data(), (int)s.size(), &sz);
	SelectObject(dc, old);
	DeleteObject(font);
	return sz.cx;
}

namespace {

int Px(int32_t twips, double zoom) { return zoom == 1 ? twips / 15 : (int)(twips / 15. * zoom); }   // 96 dpi, truncated (547 -> 36)

// The view wraps a line when a word would pass (view width - 3); centred lines use the full width (measured on the retail
// pictures: HELP_FORMAT.md 3 found the wrap width 431..434 in a 435-pixel view, the titles fix the centring width at 435).
const int kWrapSlack = 3;

// PORT14: an inline picture (obj) is a piece / word of the picture's width whose height stands on the baseline (measured on the retail
// picture of the city tip "cityqh", build/BASE4/run/C_m3_city.png: hintsmll.bmp 27 x 22 at rows 252..273, the bold "Hints" after it with
// its baseline at 274 (its glyphs' last row 273), the next line's top 277: the line is 22 + 3 = 25 px, the picture raising the ascent)
struct Piece { bool tab; std::string text; int font; bool obj = false; int ow = 0, oh = 0; };
struct Word { std::string text; int font; int w, wv; bool tab; int tabTo; bool obj = false; int oh = 0; };

struct Layouter {
	const Title &t;
	int width;
	Layout out;
	int y = 0;
	std::map<int, FontMetrics> mcache;
	std::map<std::pair<int, std::string>, int> wcache;

	const FontDesc &F(int i) {
		static FontDesc none;
		return i >= 0 && (size_t)i < t.Fonts().size() ? t.Fonts()[(size_t)i] : none;
	}
	int Px(int32_t twips) const { return help::Px(twips, t.Zoom()); }
	FontMetrics M(int i) {
		auto it = mcache.find(i);
		if (it != mcache.end()) return it->second;
		return mcache[i] = MetricsOf(F(i));
	}
	int W(int i, const std::string &s) {
		auto key = std::make_pair(i, s);
		auto it = wcache.find(key);
		if (it != wcache.end()) return it->second;
		return wcache[key] = TextWidth(F(i), s);
	}

	// one line: height from the fonts of its non-blank words (else all words, else the paragraph's end font)
	void Emit(std::vector<Word> &line, int emptyFont, int x0, const ParaInfo &pi, int left, int right) {
		std::vector<int> fonts;
		for (auto &w : line) if (!w.tab && !w.obj && w.text.find_first_not_of(' ') != std::string::npos) fonts.push_back(w.font);
		if (fonts.empty()) for (auto &w : line) if (!w.tab && !w.obj) fonts.push_back(w.font);
		bool objOnly = false;   // PORT14: a line of pictures only has no font: the pictures' height, no descent (measured: "free" 72)
		for (auto &w : line) if (w.obj) objOnly = fonts.empty();
		if (fonts.empty() && !objOnly) fonts.push_back(emptyFont);
		int asc = 0, dsc = 0;
		for (int f : fonts) { asc = std::max(asc, M(f).ascent); dsc = std::max(dsc, M(f).descent); }
		for (auto &w : line) if (w.obj) asc = std::max(asc, w.oh);   // PORT14: a picture stands on the baseline
		int lw = 0;
		for (auto &w : line) lw += w.tab ? W(w.font, "\t") : w.w;
		if (!line.empty() && !line.back().tab) {   // trailing spaces do not count
			const Word &l = line.back();
			size_t e = l.text.find_last_not_of(' ');
			std::string tail = e == std::string::npos ? l.text : l.text.substr(e + 1);
			lw -= W(l.font, tail);
		}
		if (pi.align == 2) {
			// centred in the FULL view width (lines wrap 3 pixels earlier, kWrapSlack); trailing spaces count as one space
			// (measured: ten of the eleven retail titles fit only with the full width, Overlap's "Overlap      " only with
			// one space counted)
			if (!line.empty() && !line.back().tab) {
				const Word &l = line.back();
				if (!l.text.empty() && l.text.back() == ' ') lw += W(l.font, " ");
			}
			int d = width + kWrapSlack - right - left - lw;
			x0 = left + (d >= 0 ? d / 2 : -((-d + 1) / 2));   // floor division
		}
		Line ln;
		ln.top = y;
		ln.baseline = y + asc;
		ln.height = asc + dsc;
		ln.x0 = x0;
		ln.width = lw;
		int x = x0;
		for (auto &w : line) {
			if (w.tab) { x = w.tabTo; continue; }
			if (w.obj) { ln.pics.push_back(Pic{x, w.w, w.oh, w.text}); x += w.w; continue; }   // PORT14
			if (!ln.runs.empty() && ln.runs.back().font == w.font && ln.runs.back().x + W(w.font, ln.runs.back().text) == x)
				ln.runs.back().text += w.text;
			else
				ln.runs.push_back(Run{x, w.font, w.text, IsSymbol(F(w.font))});
			x += w.w;
		}
		out.lines.push_back(std::move(ln));
		y += asc + dsc;
	}

	void Para(const std::vector<Piece> &cur, int endFont, const ParaInfo &pi) {
		int sb = Px(pi.spaceBefore), sa = Px(pi.spaceAfter);
		int left = Px(pi.leftIndent), first = Px(pi.firstIndent), right = Px(pi.rightIndent);
		int deftab = Px(pi.tabInterval ? pi.tabInterval : 720);
		y += sb;
		int x = left + first, x0 = x;
		std::vector<Word> line;
		auto blankLine = [&]() {
			for (auto &w : line) if (!w.tab && w.text.find_first_not_of(' ') != std::string::npos) return false;
			return true;
		};
		for (const Piece &pc : cur) {
			if (pc.tab) {
				int nx = -1;
				for (int32_t ts : pi.tabs) if (Px(ts) > x) { nx = Px(ts); break; }
				if (nx < 0) nx = deftab > 0 ? (x / deftab + 1) * deftab : x;
				line.push_back(Word{"\t", pc.font, 0, 0, true, nx});
				x = nx;
				continue;
			}
			if (pc.obj) {   // PORT14: the picture as one word of its width
				if (x + pc.ow > width - right && !blankLine()) {
					Emit(line, pc.font, x0, pi, left, right);
					line.clear();
					x = left;
					x0 = left;
				}
				line.push_back(Word{pc.text, pc.font, pc.ow, pc.ow, false, 0, true, pc.oh});
				x += pc.ow;
				continue;
			}
			// words keep their trailing spaces ("a b" -> "a ", "b")
			size_t k = 0;
			const std::string &s = pc.text;
			while (k < s.size()) {
				size_t e = s.find(' ', k);
				e = e == std::string::npos ? s.size() : e + 1;
				std::string word = s.substr(k, e - k);
				k = e;
				size_t ne = word.find_last_not_of(' ');
				std::string vis = ne == std::string::npos ? std::string() : word.substr(0, ne + 1);
				int w = W(pc.font, word), wv = W(pc.font, vis);
				if (x + wv > width - right && !blankLine()) {
					Emit(line, pc.font, x0, pi, left, right);
					line.clear();
					x = left;
					x0 = left;
				}
				line.push_back(Word{word, pc.font, w, wv, false, 0});
				x += w;
			}
		}
		Emit(line, endFont, x0, pi, left, right);
		y += sa;
	}

	void Items(const std::vector<Item> &items, const ParaInfo &pi) {
		std::vector<Piece> cur;
		int font = -1;
		for (const Item &it : items) {
			switch (it.kind) {
			case Item::Text: cur.push_back(Piece{false, it.text, it.font}); break;
			case Item::Nbsp: cur.push_back(Piece{false, "\xa0", it.font}); break;
			case Item::NbHyphen: cur.push_back(Piece{false, "-", it.font}); break;
			case Item::Tab: font = it.font; cur.push_back(Piece{true, {}, font}); break;
			case Item::ParEnd:
			case Item::LineBreak:   // (not used by the titles: treated as a paragraph end)
				font = it.font;
				Para(cur, font, pi);
				cur.clear();
				break;
			case Item::Object: {   // PORT14: an MVIMAGE picture (a missing one takes no room)
				int w = 0, h = 0;
				if (t.Bitmap(it.text, w, h)) cur.push_back(Piece{false, it.text, it.font, true, (int)std::ceil(w * t.Zoom()), (int)std::ceil(h * t.Zoom())});
				break;
			}
			default: break;
			}
		}
		// PORT14: a table cell's last paragraph ends with the record (no 0x82): laid out with its font
		if (!cur.empty()) {
			Para(cur, font >= 0 ? font : cur.back().font, pi);
			cur.clear();
		}
		// the record's closing (empty) string counts as a zero-height paragraph: its spacing still applies
		y += Px(pi.spaceBefore) + Px(pi.spaceAfter);
	}
};

} // namespace

Layout LayoutTopic(const Title &t, const Topic &topic, int width)
{
	Layouter L{t, width - kWrapSlack, Layout(), 0, {}, {}};
	for (const Record &r : topic.records) {
		if (r.type == 0x20) {
			L.Items(r.items, r.info);
			continue;
		}
		// PORT14 (PORT: MediaView's table layout is vendor code, not read; this is MEASURED on the exe's pictures of the "free" and "hint"
		// boxes, build/BLD12/ref_newyork/run/k04_after.png and build/BLD14/ref_cairo/run/q03_after.png, docs/PORT_M14.md): one row; the
		// table starts at w2 twips; column k starts a_k / 32767 of the view width after the previous column's end and is b_k / 32767 wide
		// (each value truncated to pixels); every column lays its cells out as paragraphs at its own x; the row is as tall as its tallest
		// column.
		// W: the view width less one (434 of 435): the only width that puts all four measured column starts (free 106 / 189, hint 144 /
		// 219, view pixels) where the exe has them with each value truncated; 435 puts the third columns one pixel right
		int W = width - 1, nc = (int)r.colAB.size();
		auto px = [&](int u) { return (int)((int64_t)u * W / 32767); };
		std::vector<int> cx, cw;
		int x = Px(r.tw2, t.Zoom());
		for (int k = 0; k < nc; k++) {
			x += px(r.colAB[(size_t)k].first);
			cx.push_back(x);
			cw.push_back(px(r.colAB[(size_t)k].second));
			x += cw.back();
		}
		std::vector<Layouter> sub;
		for (int k = 0; k < nc; k++) sub.push_back(Layouter{t, cw[(size_t)k] - kWrapSlack, Layout(), 0, {}, {}});
		for (const Cell &c : r.cells)
			if (c.column >= 0 && c.column < nc) sub[(size_t)c.column].Items(c.items, c.info);
		int rowTop = L.y, rowH = 0;
		for (int k = 0; k < nc; k++) {
			rowH = std::max(rowH, sub[(size_t)k].y);
			for (Line ln : sub[(size_t)k].out.lines) {
				ln.top += rowTop;
				ln.baseline += rowTop;
				ln.x0 += cx[(size_t)k];
				for (Run &ru : ln.runs) ru.x += cx[(size_t)k];
				for (Pic &pc : ln.pics) pc.x += cx[(size_t)k];
				L.out.lines.push_back(std::move(ln));
			}
		}
		L.y = rowTop + rowH;
	}
	L.out.height = L.y;
	L.out.width = width;
	return L.out;
}

void PaintTopic(HDC dc, const Title &t, const Layout &l, int ox, int oy)
{
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, 0x000000);
	UINT oldAlign = SetTextAlign(dc, TA_BASELINE | TA_LEFT);
	std::map<int, HFONT> fonts;
	HGDIOBJ old = nullptr;
	for (const Line &ln : l.lines) {
		for (const Run &r : ln.runs) {
			if (r.text.find_first_not_of(' ') == std::string::npos) continue;
			const FontDesc &f = t.Fonts()[(size_t)r.font];
			if (r.symbol) {
				// the bullet dot (see kBulletAdvance); other Symbol characters are not used by the titles
				int x = ox + r.x;
				for (unsigned char c : r.text) {
					if (c == 0xb7 && f.zoom != 1) {                // (UIX1: the same dot, round by rows)
						const int n = (int)std::lround(4 * f.zoom), top = oy + ln.baseline - (int)std::lround(6 * f.zoom);
						HBRUSH black = CreateSolidBrush(0x000000);
						for (int k = 0; k < n; k++) {
							const double q = k + .5 - n / 2., half = std::sqrt(std::max(0., n * n / 4. - q * q));
							RECT a{x + (int)std::lround(n / 2. - half), top + k, x + (int)std::lround(n / 2. + half), top + k + 1};
							FillRect(dc, &a, black);
						}
						DeleteObject(black);
					} else if (c == 0xb7) {
						int top = oy + ln.baseline - 6;
						HBRUSH black = CreateSolidBrush(0x000000);
						RECT a{x + 1, top, x + 3, top + 4}, b{x, top + 1, x + 4, top + 3};
						FillRect(dc, &a, black);
						FillRect(dc, &b, black);
						DeleteObject(black);
					}
					x += (int)std::lround(kBulletAdvance * f.zoom);
				}
				continue;
			}
			HFONT &h = fonts[r.font];
			if (!h) h = MakeFont(f);
			HGDIOBJ prev = SelectObject(dc, h);
			if (!old) old = prev;
			SetTextColor(dc, f.color);
			if (f.underline && f.zoom != 1) {                      // (UIX1: the smooth letters of the wide view have no line of their own)
				HBRUSH b = CreateSolidBrush(f.color);
				const int y = oy + ln.baseline + (int)std::lround(1.5 * f.zoom);
				RECT a{ox + r.x, y, ox + r.x + TextWidth(f, r.text.substr(0, r.text.find_last_not_of(' ') + 1)), y + (int)std::lround(f.zoom * .8)};
				FillRect(dc, &a, b);
				DeleteObject(b);
			}
			TextOutA(dc, ox + r.x, oy + ln.baseline, r.text.data(), (int)r.text.size());
		}
	}
	if (old) SelectObject(dc, old);
	for (auto &kv : fonts) DeleteObject(kv.second);
	SetTextAlign(dc, oldAlign);
}

} // namespace help
} // namespace pb
