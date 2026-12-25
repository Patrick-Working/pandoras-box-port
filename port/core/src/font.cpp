// font.cpp -- pb/font.h: TrueType fonts with FreeType, metrics as Windows GDI computes them (docs/PORT_M3.md).
#include "pb/font.h"
#include "pb/le.h"
#include "pb/os_files.h"
#include "pb/text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include FT_BITMAP_H
#include FT_DRIVER_H
#include FT_MODULE_H
#include FT_OUTLINE_H
#include FT_SIZES_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_TAGS_H

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <tuple>

namespace pb {
namespace font {

// ---------------------------------------------------------------- the face table

namespace {

uint16_t Be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
int16_t Be16s(const uint8_t *p) { return (int16_t)Be16(p); }

struct VdmxEntry { int ppem, yMax, yMin; };

} // namespace

class Face {
public:
	std::vector<uint8_t> bytes;
	FT_Face ft = nullptr;
	uintptr_t handle = 0;
	std::string family;
	int upem = 2048;
	int winAscent = 0, winDescent = 0, xAvgCharWidth = 0, weightClass = 400, advanceWidthMax = 0;
	int hheaAscender = 0, hheaDescender = 0, hheaLineGap = 0;
	int ulPos = 0, ulThick = 0, soPos = 0, soSize = 0;
	int firstChar = 0x20, lastChar = 0xff;
	int xMin = 0, xMax = 0;            // head bounding box
	int familyBits = 0;                // FF_ROMAN etc. (TEXTMETRIC tmPitchAndFamily high nibble)
	bool italic = false, fixedPitch = false;
	std::vector<VdmxEntry> vdmx;       // the 1:1 (or catch-all) ratio group, by ppem
	std::vector<std::pair<int, int>> gasp;   // {rangeMaxPPEM, behaviour}
	bool hasGasp = false;
	std::map<int, std::vector<uint8_t>> hdmx;   // ppem -> advance per glyph
	std::vector<uint8_t> ltsh;                  // per glyph: the first ppem from which the advance scales linearly
	~Face() { if (ft) FT_Done_Face(ft); }
	// GDI's advance width of a glyph at a ppem (before the synthetic bold pixel): the hdmx record of that size, else the
	// linearly scaled advance (rounded) when the LTSH table says the glyph is linear from this size on, else the
	// advance the TrueType instructions produce (FreeType, interpreter version 35)
	int Advance(FT_UInt gi, int ppem, int hinted) const
	{
		auto h = hdmx.find(ppem);
		if (h != hdmx.end() && gi < h->second.size()) return h->second[gi];
		if (gi < ltsh.size() && ppem >= ltsh[gi]) {
			FT_Fixed a = 0;
			if (FT_Get_Advance(ft, gi, FT_LOAD_NO_SCALE, &a) == 0)
				return (int)(((long long)a * ppem * 2 + upem) / (2LL * upem));
		}
		return hinted;
	}
	bool VdmxFor(int ppem, int &yMax, int &yMin) const
	{
		for (const VdmxEntry &e : vdmx)
			if (e.ppem == ppem) { yMax = e.yMax; yMin = e.yMin; return true; }
		return false;
	}
	bool LoadTable(FT_ULong tag, std::vector<uint8_t> &out) const
	{
		FT_ULong len = 0;
		if (FT_Load_Sfnt_Table(ft, tag, 0, nullptr, &len) || !len) return false;
		out.resize(len);
		return FT_Load_Sfnt_Table(ft, tag, 0, out.data(), &len) == 0;
	}
};

namespace {

struct Lib {
	FT_Library ft = nullptr;
	std::mutex lock;
	std::vector<std::shared_ptr<Face>> faces;
	uintptr_t nextHandle = 1;
	std::string substitute;
	Smoothing smoothing = Smoothing::Grey;   // M5: owner setting (none = Windows 98 default look)
	std::map<std::tuple<std::string, int, int, int, int, int, int>, std::shared_ptr<Realized>> cache;
	Lib()
	{
		if (FT_Init_FreeType(&ft) == 0) {
			// The Windows 9x / NT 4 TrueType rasteriser hinted in both directions with the font's bytecode and took
			// the advance widths from that hinting (or the hdmx table): FreeType's interpreter version 35.
			FT_UInt v = TT_INTERPRETER_VERSION_35;
			FT_Property_Set(ft, "truetype", "interpreter-version", &v);
		}
	}
	~Lib()
	{
		cache.clear();
		faces.clear();
		if (ft) FT_Done_FreeType(ft);
	}
};

Lib &L()
{
	static Lib lib;
	return lib;
}

void ParseVdmx(Face &f)
{
	std::vector<uint8_t> t;
	if (!f.LoadTable(TTAG_VDMX, t) || t.size() < 6) return;
	int numRatios = Be16(&t[4]);
	size_t ratBase = 6, offBase = 6 + 4 * (size_t)numRatios;
	if (offBase + 2 * (size_t)numRatios > t.size()) return;
	for (int i = 0; i < numRatios; i++) {
		const uint8_t *r = &t[ratBase + 4 * i];
		int xRatio = r[1], yStart = r[2], yEnd = r[3];
		// a 1:1 device (x / y = 1) matches {x, yStart..yEnd} when yStart <= x <= yEnd; xRatio 0 matches every aspect
		bool match = xRatio == 0 || (yStart <= xRatio && xRatio <= yEnd);
		if (!match) continue;
		size_t g = Be16(&t[offBase + 2 * i]);
		if (g + 4 > t.size()) return;
		int recs = Be16(&t[g]);
		for (int k = 0; k < recs && g + 4 + 6 * (size_t)k + 6 <= t.size(); k++) {
			const uint8_t *e = &t[g + 4 + 6 * k];
			f.vdmx.push_back(VdmxEntry{Be16(e), Be16s(e + 2), Be16s(e + 4)});
		}
		return;
	}
}

void ParseGasp(Face &f)
{
	std::vector<uint8_t> t;
	if (!f.LoadTable(TTAG_gasp, t) || t.size() < 4) return;
	int n = Be16(&t[2]);
	for (int i = 0; i < n && 4 + 4 * (size_t)i + 4 <= t.size(); i++)
		f.gasp.push_back({Be16(&t[4 + 4 * i]), Be16(&t[6 + 4 * i])});
	f.hasGasp = true;
}

int RoundDiv(long long a, long long b)   // a / b rounded half away from zero (b > 0)
{
	return (int)(a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b));
}

} // namespace

uint16_t Cp1252ToUnicode(uint8_t c)
{
	std::u16string u = Cp1252ToUtf16(std::string(1, (char)c));
	if (u.size() == 1 && !(u[0] == u'?' && c != '?')) return u[0];
	return c;   // the five bytes 1252 leaves undefined: MultiByteToWideChar maps them to U+0081, U+008D, ...
}

int AddMemFont(const uint8_t *data, size_t size, uintptr_t *handle)
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	if (!l.ft || !data || size < 12) return 0;
	auto f = std::make_shared<Face>();
	f->bytes.assign(data, data + size);
	if (FT_New_Memory_Face(l.ft, f->bytes.data(), (FT_Long)f->bytes.size(), 0, &f->ft)) return 0;
	if (!FT_IS_SFNT(f->ft) || !FT_IS_SCALABLE(f->ft)) return 0;
	f->family = f->ft->family_name ? f->ft->family_name : "";
	f->upem = f->ft->units_per_EM;
	const TT_OS2 *os2 = (const TT_OS2 *)FT_Get_Sfnt_Table(f->ft, FT_SFNT_OS2);
	const TT_HoriHeader *hh = (const TT_HoriHeader *)FT_Get_Sfnt_Table(f->ft, FT_SFNT_HHEA);
	const TT_Postscript *post = (const TT_Postscript *)FT_Get_Sfnt_Table(f->ft, FT_SFNT_POST);
	if (os2 && os2->version != 0xFFFF) {
		f->winAscent = os2->usWinAscent;
		f->winDescent = os2->usWinDescent;
		f->xAvgCharWidth = os2->xAvgCharWidth;
		f->weightClass = os2->usWeightClass;
		f->soPos = os2->yStrikeoutPosition;
		f->soSize = os2->yStrikeoutSize;
		f->firstChar = os2->usFirstCharIndex;
		f->lastChar = os2->usLastCharIndex;
		f->italic = (os2->fsSelection & 1) != 0;
	}
	if (hh) {
		f->advanceWidthMax = hh->advance_Width_Max;
		f->hheaAscender = hh->Ascender;
		f->hheaDescender = hh->Descender;
		f->hheaLineGap = hh->Line_Gap;
		if (!f->winAscent) { f->winAscent = hh->Ascender; f->winDescent = -hh->Descender; }
	}
	if (post) {
		f->ulPos = post->underlinePosition;
		f->ulThick = post->underlineThickness;
	}
	const TT_Header *head = (const TT_Header *)FT_Get_Sfnt_Table(f->ft, FT_SFNT_HEAD);
	if (head) {
		f->xMin = head->xMin;
		f->xMax = head->xMax;
	}
	f->fixedPitch = post && post->isFixedPitch;
	// the family of tmPitchAndFamily from the OS/2 class (and the PANOSE family / serif style when the class says nothing)
	if (os2 && os2->version != 0xFFFF) {
		int cls = (os2->sFamilyClass >> 8) & 0xff;
		if ((cls >= 1 && cls <= 5) || cls == 7) f->familyBits = 0x10;        // FF_ROMAN
		else if (cls == 8) f->familyBits = 0x20;                             // FF_SWISS
		else if (cls == 10) f->familyBits = 0x40;                            // FF_SCRIPT
		else if (cls == 12) f->familyBits = 0x50;                            // FF_DECORATIVE
		else if (os2->panose[0] == 3) f->familyBits = 0x40;
		else if (os2->panose[0] == 4 || os2->panose[0] == 5) f->familyBits = 0x50;
		else if (os2->panose[0] == 2) f->familyBits = (os2->panose[1] >= 11 && os2->panose[1] <= 13) ? 0x20 : 0x10;
	}
	ParseVdmx(*f);
	ParseGasp(*f);
	{
		std::vector<uint8_t> t;
		if (f->LoadTable(FT_MAKE_TAG('h', 'd', 'm', 'x'), t) && t.size() >= 8) {
			int nrec = Be16(&t[2]);
			uint32_t recSize = (uint32_t)t[4] << 24 | (uint32_t)t[5] << 16 | (uint32_t)t[6] << 8 | t[7];
			size_t ng = (size_t)f->ft->num_glyphs;
			for (int i = 0; i < nrec; i++) {
				size_t o = 8 + (size_t)i * recSize;
				if (o + 2 + ng > t.size()) break;
				f->hdmx[t[o]] = std::vector<uint8_t>(t.begin() + o + 2, t.begin() + o + 2 + ng);
			}
		}
		if (f->LoadTable(FT_MAKE_TAG('L', 'T', 'S', 'H'), t) && t.size() >= 4)
			f->ltsh.assign(t.begin() + 4, t.end());
	}
	f->handle = l.nextHandle++;
	if (handle) *handle = f->handle;
	l.faces.push_back(f);
	l.cache.clear();
	return 1;
}

static bool ReadFontFile(const std::string &path, std::vector<uint8_t> &out)
{
	os::OsFile f;
	if (!f.Open(path, os::OpenMode::ReadOnly)) return false;
	int64_t size = f.Seek(0, 2);
	if (size <= 0 || size > (64 << 20) || f.Seek(0, 0) < 0) return false;
	out.resize((size_t)size);
	return f.Read(out.data(), out.size()) == out.size();
}

int LoadGameFonts(const std::vector<std::string> &fallbacks)
{
	std::vector<uint8_t> d;
	if (ReadFontFile("data:\\BKANT.TTF", d)) {
		int n = AddMemFont(d.data(), d.size(), nullptr);
		if (n) return n;
	}
	for (const std::string &p : fallbacks) {
		if (!ReadFontFile(p, d)) continue;
		uintptr_t h = 0;
		if (AddMemFont(d.data(), d.size(), &h)) {
			Lib &l = L();
			std::lock_guard<std::mutex> g(l.lock);
			for (auto &f : l.faces)
				if (f->handle == h) l.substitute = f->family;
			l.cache.clear();
			return 1;
		}
	}
	return 0;
}

bool RemoveMemFont(uintptr_t handle)
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	auto it = std::find_if(l.faces.begin(), l.faces.end(), [handle](const std::shared_ptr<Face> &f) { return f->handle == handle; });
	if (it == l.faces.end()) return false;
	l.faces.erase(it);
	l.cache.clear();   // realised fonts keep their face alive
	return true;
}

void SetSubstitute(const std::string &family)
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	l.substitute = family;
	l.cache.clear();
}

std::vector<std::string> Families()
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	std::vector<std::string> v;
	for (auto &f : l.faces) v.push_back(f->family);
	return v;
}

void Reset()
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	l.cache.clear();
	l.faces.clear();
	l.substitute.clear();
}

void SetSmoothing(Smoothing s)
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	if (l.smoothing != s) {
		l.smoothing = s;
		l.cache.clear();   // realised fonts carry the decision (fonts created earlier keep their realisation)
	}
}

Smoothing GetSmoothing()
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	return l.smoothing;
}

// ---------------------------------------------------------------- realisation

Realized::~Realized()
{
	if (m_size) FT_Done_Size((FT_Size)m_size);
	if (m_smooth) FT_Done_Size((FT_Size)m_smooth);
}

static void CellFor(const Face &f, int ppem, int &asc, int &desc)
{
	int yMax, yMin;
	if (f.VdmxFor(ppem, yMax, yMin)) {
		asc = yMax;
		desc = -yMin;
		return;
	}
	// no VDMX record: the Windows ascent / descent scaled (GDI rounds both up to whole pixels)
	asc = (int)std::ceil((double)f.winAscent * ppem / f.upem);
	desc = (int)std::ceil((double)f.winDescent * ppem / f.upem);
}

std::shared_ptr<Realized> Realize(const Request &r)
{
	Lib &l = L();
	std::lock_guard<std::mutex> g(l.lock);
	auto key = std::make_tuple(UpperCp1252(r.faceName), r.height, r.width, r.weight, (int)r.italic, (int)r.quality,
		(int)r.charSet);
	auto it = l.cache.find(key);
	if (it != l.cache.end()) return it->second;

	std::shared_ptr<Realized> rf(new Realized());
	std::shared_ptr<Face> face;
	for (auto &f : l.faces)
		if (EqualNoCase(f->family, r.faceName)) { face = f; break; }
	if (!face) {   // GDI's substitution (PORT: the configured substitute family, else the first registered face)
		for (auto &f : l.faces)
			if (!l.substitute.empty() && EqualNoCase(f->family, l.substitute)) { face = f; break; }
		if (!face && !l.faces.empty()) face = l.faces.front();
	}
	rf->m_face = face;
	Metrics &tm = rf->m_tm;
	tm.weight = r.weight == 0 ? 400 : r.weight;
	tm.italic = r.italic ? 1 : 0;
	tm.underlined = r.underline ? 1 : 0;
	tm.struckOut = r.strikeOut ? 1 : 0;
	tm.charSet = 0;   // ANSI_CHARSET: what DEFAULT_CHARSET resolves to on a Windows-1252 system
	if (!face) {
		// PORT: no font file registered at all: an empty font (nothing drawn, zero advances), cell from the height
		int px = r.height < 0 ? -r.height : r.height > 0 ? r.height : 16;
		rf->m_ppem = px;
		tm.ascent = (px * 4 + 2) / 5;
		tm.descent = px - tm.ascent;
		tm.height = px;
		l.cache[key] = rf;
		return rf;
	}
	rf->m_faceName = face->family;
	// ---- the size
	int ppem;
	if (r.height < 0) ppem = -r.height;
	else if (r.height > 0) {
		// a cell height (not used by the game): the first em height whose cell reaches the request, one less when it
		// is taller. PORT: below the VDMX range GDI's cells for positive heights are not reproduced (PORT_M3.md).
		ppem = 1;
		for (int p = 1; p <= r.height; p++) {
			int a, d;
			CellFor(*face, p, a, d);
			if (a + d >= r.height) {
				ppem = (a + d == r.height || p == 1) ? p : p - 1;
				break;
			}
			ppem = p;
		}
	} else {
		ppem = 12;   // PORT: GDI's default for lfHeight 0 is not reproduced (the game never asks for it)
	}
	rf->m_ppem = ppem;
	int asc, desc;
	CellFor(*face, ppem, asc, desc);
	tm.ascent = asc;
	tm.descent = desc;
	tm.height = asc + desc;
	tm.internalLeading = tm.height - ppem;
	int extLead = face->hheaLineGap - ((face->winAscent + face->winDescent) - (face->hheaAscender - face->hheaDescender));
	tm.externalLeading = extLead > 0 ? RoundDiv((long long)extLead * ppem, face->upem) : 0;
	tm.aveCharWidth = RoundDiv((long long)face->xAvgCharWidth * ppem, face->upem);
	tm.maxCharWidth = RoundDiv((long long)(face->xMax - face->xMin) * ppem, face->upem);   // the head box, not hhea
	// synthetic bold: weight >= FW_SEMIBOLD on a face below it; GDI then reports 700, otherwise the face's own weight
	rf->m_bold = tm.weight >= 600 && face->weightClass < 600;
	tm.weight = rf->m_bold ? 700 : face->weightClass;
	if (rf->m_bold) {
		tm.aveCharWidth += 1;
		tm.maxCharWidth += 1;
	}
	rf->m_italic = r.italic && !face->italic;
	// Windows-1252 range of the face as GDI reports it for an ANSI realisation
	tm.firstChar = 0x1e;
	tm.lastChar = 0xff;
	tm.defaultChar = 0x1f;
	tm.breakChar = 0x20;
	// TMPF_VECTOR | TMPF_TRUETYPE | TMPF_FIXED_PITCH (set = variable pitch) and the face's family
	tm.pitchAndFamily = (uint8_t)(0x02 | 0x04 | (face->fixedPitch ? 0 : 0x01) | face->familyBits);
	tm.overhang = 0;
	// ---- antialiasing: ANTIALIASED_QUALITY (and the ClearType qualities, drawn as grey here) when the size allows it:
	// the face's gasp table (GASP_DOGRAY), or without one GDI's default range, grey up to 8 and from 18 pixels per em
	// (measured: BKANT.TTF has no gasp table; sizes 9..17 are drawn without antialiasing)
	rf->m_aa = r.quality == 4 || r.quality == 5 || r.quality == 6;
	// M5 (owner setting): Windows 98 with its default FontSmoothing = 0 drew ANTIALIASED_QUALITY text without grey
	// levels at every size (the retail main menu, build/BASE1); Smoothing::None reproduces that look
	if (l.smoothing == Smoothing::None) rf->m_aa = false;
	if (rf->m_aa) {
		if (face->hasGasp) {
			bool gray = false;
			for (auto &gr : face->gasp)
				if (ppem <= gr.first) { gray = (gr.second & 2) != 0; break; }
			rf->m_aa = gray;
		} else {
			rf->m_aa = ppem <= 8 || ppem >= 18;
		}
	}
	// ---- underline / strike-out
	auto sc = [&](int v) { return RoundDiv((long long)v * ppem, face->upem); };
	rf->m_ulTop = -sc(face->ulPos);
	rf->m_ulThick = std::max(1, sc(face->ulThick));
	rf->m_soTop = -sc(face->soPos);
	rf->m_soThick = std::max(1, sc(face->soSize));
	FT_Size sz = nullptr;
	if (FT_New_Size(face->ft, &sz) == 0) {
		FT_Activate_Size(sz);
		FT_Set_Pixel_Sizes(face->ft, 0, (FT_UInt)ppem);
		rf->m_size = sz;
	}
	l.cache[key] = rf;
	return rf;
}

static FT_UInt GlyphIndex(FT_Face ft, uint8_t ch)
{
	uint16_t u = Cp1252ToUnicode(ch);
	FT_UInt gi = FT_Get_Char_Index(ft, u);
	if (gi) return gi;
	// GDI's stand-ins for characters older fonts lack (the shipped BKANT.TTF has no U+00B7 MIDDLE DOT: GDI shows its
	// U+2219 BULLET OPERATOR, measured)
	switch (u) {
	case 0x00B7: gi = FT_Get_Char_Index(ft, 0x2219); break;
	}
	return gi;
}

int Realized::Advance(uint8_t ch)
{
	if (m_haveAdv[ch]) return m_adv[ch];
	int a = 0;
	if (m_face && m_size) {
		std::lock_guard<std::mutex> g(L().lock);
		FT_Activate_Size((FT_Size)m_size);
		FT_Face ft = m_face->ft;
		FT_UInt gi = GlyphIndex(ft, ch);
		// FT_LOAD_COMPUTE_METRICS: the instructions' own advance (hdmx is applied by Face::Advance where GDI uses it)
		if (FT_Load_Glyph(ft, gi, FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_MONO | FT_LOAD_COMPUTE_METRICS) == 0)
			a = m_face->Advance(gi, m_ppem, (int)((ft->glyph->advance.x + 32) >> 6));
		if (m_bold) a += 1;
	}
	m_adv[ch] = a;
	m_haveAdv[ch] = true;
	return a;
}

const Glyph &Realized::GlyphOf(uint8_t ch, bool allowAntialias)
{
	int k = (allowAntialias && m_aa) ? 1 : 0;
	if (!m_haveGlyph[k][ch]) {
		Render(ch, k == 1, m_glyph[k][ch]);
		m_haveGlyph[k][ch] = true;
	}
	return m_glyph[k][ch];
}

void Realized::Render(uint8_t ch, bool aa, Glyph &gl)
{
	gl = Glyph();
	gl.advance = Advance(ch);
	if (!m_face || !m_size) return;
	std::lock_guard<std::mutex> g(L().lock);
	FT_Activate_Size((FT_Size)m_size);
	FT_Face ft = m_face->ft;
	// (FT_LOAD_TARGET_NORMAL for the grey glyphs gave the same pixels: interpreter 35 hints alike for both)
	if (FT_Load_Glyph(ft, GlyphIndex(ft, ch), FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_MONO)) return;
	if (ft->glyph->format != FT_GLYPH_FORMAT_OUTLINE || ft->glyph->outline.n_points == 0) return;
	// the hinted outline (26.6, origin on the baseline), oversampled 4 x 4 and scan-converted in mono, then each pixel's
	// level = the number of set sub-pixels (GDI's GGO_GRAY4 levels 0..16); without antialiasing the 1x mono bitmap.
	// Synthetic bold ORs the sub-pixel bitmap with itself one whole pixel to the right (tried and rejected, docs/PORT_M3.md:
	// a max of neighbouring grey levels, shifts of 1 or 2 sub-pixels, FreeType's outline emboldening)
	FT_Outline &src = ft->glyph->outline;
	FT_BBox cb;
	FT_Outline_Get_CBox(&src, &cb);
	int x0 = (int)std::floor(cb.xMin / 64.0), x1 = (int)std::ceil(cb.xMax / 64.0);
	int y0 = (int)std::floor(cb.yMin / 64.0), y1 = (int)std::ceil(cb.yMax / 64.0);
	int extra = m_bold ? 1 : 0;
	int w = x1 - x0 + extra, h = y1 - y0;
	if (w <= 0 || h <= 0) return;
	int ss = aa ? 4 : 1;
	FT_Outline o;
	if (FT_Outline_New(L().ft, src.n_points, src.n_contours, &o)) return;
	FT_Outline_Copy(&src, &o);
	FT_Outline_Translate(&o, -x0 * 64, -y0 * 64);
	if (ss != 1) {
		FT_Matrix m{(FT_Fixed)ss << 16, 0, 0, (FT_Fixed)ss << 16};
		FT_Outline_Transform(&o, &m);
	}
	int bw = (x1 - x0) * ss, bh = h * ss;
	int pitch = (bw + 7) / 8;
	std::vector<uint8_t> mono((size_t)pitch * bh, 0);
	FT_Bitmap bm;
	FT_Bitmap_Init(&bm);
	bm.rows = (unsigned)bh;
	bm.width = (unsigned)bw;
	bm.pitch = pitch;
	bm.buffer = mono.data();
	bm.num_grays = 2;
	bm.pixel_mode = FT_PIXEL_MODE_MONO;
	FT_Outline_Get_Bitmap(L().ft, &o, &bm);
	FT_Outline_Done(L().ft, &o);
	auto bit = [&](int x, int y) -> int {   // y from the top of the sub-pixel bitmap
		if (x < 0 || x >= bw || y < 0 || y >= bh) return 0;
		return (mono[(size_t)y * pitch + x / 8] >> (7 - x % 8)) & 1;
	};
	gl.left = x0;
	gl.top = y1;
	gl.width = w;
	gl.rows = h;
	gl.coverage.assign((size_t)w * h, 0);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			int n = 0;
			for (int sy = 0; sy < ss; sy++)
				for (int sx = 0; sx < ss; sx++) {
					int px = x * ss + sx, py = y * ss + sy;
					int b = bit(px, py);
					if (!b && m_bold) b = bit(px - ss, py);   // synthetic bold: ORed with itself one pixel right
					n += b;
				}
			// levels 0..16 (GDI's GGO_GRAY4 scale); GDI never shows level 1 (measured: a pixel with one sub-pixel set
			// stays background), mono glyphs are 0 / 16
			int lv = ss == 1 ? n * 16 : n;
			gl.coverage[(size_t)y * w + x] = (uint8_t)(lv == 1 ? 0 : lv);
		}
}

// ---------------------------------------------------------------- TXT1: smooth, at the size of the output

constexpr double kBold = .9;                 // pixels of the game a bold letter is wider (GDI: 1, on its one-pixel stems)
constexpr double kThick = .18;               // and every letter a little: the game's stems are whole pixels, the font's own would look thin beside them

double Realized::NaturalAdvance(uint8_t ch)
{
	if (!m_face) return 0;
	std::lock_guard<std::mutex> g(L().lock);
	FT_Fixed a = 0;
	if (FT_Get_Advance(m_face->ft, GlyphIndex(m_face->ft, ch), FT_LOAD_NO_SCALE, &a)) return Advance(ch);
	return (double)a * m_ppem / m_face->upem + (m_bold ? kBold : 0);
}

bool Realized::SmoothOf(uint8_t ch, double sx, double sy, double phase, Smooth &out)
{
	out = Smooth();
	if (!m_face) return false;
	std::lock_guard<std::mutex> g(L().lock);
	FT_Face ft = m_face->ft;
	const long w = std::lround(m_ppem * sx * 64), h = std::lround(m_ppem * sy * 64);
	if (w < 64 || h < 64 || w > 64 * 2000 || h > 64 * 2000) return false;
	if (!m_smooth) {
		FT_Size z = nullptr;
		if (FT_New_Size(ft, &z)) return false;
		m_smooth = z;
		m_smoothX = m_smoothY = 0;
	}
	FT_Activate_Size((FT_Size)m_smooth);
	if (w != m_smoothX || h != m_smoothY) {
		if (FT_Set_Char_Size(ft, w, h, 72, 72)) return false;
		m_smoothX = w;
		m_smoothY = h;
	}
	if (FT_Load_Glyph(ft, GlyphIndex(ft, ch), FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING) || ft->glyph->format != FT_GLYPH_FORMAT_OUTLINE || !ft->glyph->outline.n_points) return false;
	FT_Outline &o = ft->glyph->outline;
	FT_Outline_EmboldenXY(&o, std::lround((kThick + (m_bold ? kBold : 0)) * sx * 64), std::lround(kThick / 2 * sy * 64));
	FT_Outline_Translate(&o, std::lround(phase * 64), 0);
	if (FT_Render_Glyph(ft->glyph, FT_RENDER_MODE_NORMAL)) return false;
	const FT_Bitmap &b = ft->glyph->bitmap;
	if (!b.width || !b.rows || b.pitch < 0) return false;
	out.left = ft->glyph->bitmap_left;
	out.top = ft->glyph->bitmap_top;
	out.width = (int)b.width;
	out.rows = (int)b.rows;
	out.level.resize((size_t)b.width * b.rows);
	for (unsigned y = 0; y < b.rows; y++) std::copy_n(b.buffer + (size_t)y * (size_t)b.pitch, b.width, out.level.begin() + (ptrdiff_t)((size_t)y * b.width));
	return true;
}

} // namespace font
} // namespace pb
