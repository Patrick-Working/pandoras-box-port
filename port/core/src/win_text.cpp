// win_text.cpp -- pbwin's GDI text calls (pb/win.h "text"), milestone M3. Fonts come from pb/font.h (FreeType with GDI's
// metrics); the pixels are drawn into the DC's surface the way GDI draws antialiased text into a DIB section: each
// pixel of the text colour is mixed into the destination by the glyph's coverage (docs/PORT_M3.md has the measured
// rules and the remaining pixel differences). The rules not visible in the game's code come from the Win32
// documentation and from the system GDI (tests/m3_test.cpp compares every call with it).
#include "pb/font.h"
#include "pb/os_files.h"
#include "pb/surface_gdi.h"
#include "pb/text.h"
#include "pb/text_notes.h"
#include "win_internal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <set>

namespace pbwin {

using namespace detail;
using pb::font::Realized;

namespace {

struct FontTable {
	std::set<HFONT> live;
	std::set<HFONT> pendingDelete;          // deleted while selected: freed when deselected
	HFONT__ stockSystem;
	std::map<std::string, uintptr_t> fileFonts;   // AddFontResourceExA path -> handle
	FontTable()
	{
		stockSystem.kind = OBJ_FONT;
		stockSystem.stock = true;
		// PORT: the stock SYSTEM_FONT was a raster font ("System", 16 pixels, bold); here the same request goes through
		// the font table (the game always selects its own fonts before drawing)
		stockSystem.lf.lfHeight = 16;
		stockSystem.lf.lfWeight = FW_BOLD;
		std::strcpy(stockSystem.lf.lfFaceName, "System");
	}
};

FontTable &FT()
{
	static FontTable t;
	return t;
}

HFONT FontOf(HDC dc)
{
	return dc && dc->font ? dc->font : &FT().stockSystem;
}

std::shared_ptr<Realized> RealizedOf(HFONT f)
{
	pb::font::Request r;
	const LOGFONTA &lf = f->lf;
	r.height = lf.lfHeight;
	r.width = lf.lfWidth;
	r.escapement = lf.lfEscapement;
	r.orientation = lf.lfOrientation;
	r.weight = lf.lfWeight;
	r.italic = lf.lfItalic;
	r.underline = lf.lfUnderline;
	r.strikeOut = lf.lfStrikeOut;
	r.charSet = lf.lfCharSet;
	r.outPrecision = lf.lfOutPrecision;
	r.clipPrecision = lf.lfClipPrecision;
	r.quality = lf.lfQuality;
	r.pitchAndFamily = lf.lfPitchAndFamily;
	r.faceName.assign(lf.lfFaceName, strnlen(lf.lfFaceName, LF_FACESIZE));
	return pb::font::Realize(r);
}

// A string's width is the sum of its characters' advance widths (no kerning). Control characters take the default
// glyph's width, as GDI without a language pack measured them (Windows 9x). PORT_M3.md: Windows 2000 and later route a
// string that also holds a byte >= 0x80 through the language pack (LPK / Uniscribe), where C0 / C1 control characters
// become zero-width; the game measures and draws its multi-line texts line by line after TextLayout::Wrap, so no
// control character reaches TextOutA with such a string.
int TextWidth(Realized &rf, const char *s, int n)
{
	int w = 0;
	for (int i = 0; i < n; i++) w += rf.Advance((uint8_t)s[i]);
	return w;
}

// the pixel rectangles a drawing may touch (surface coordinates): the DC's clip (or the surface), cut by `limit`
std::vector<RECT> ClipRects(HDC dc, const RECT *limit)
{
	std::vector<RECT> out;
	RECT whole{0, 0, dc->surface.Width(), dc->surface.Height()};
	auto add = [&](RECT r) {
		r = pb::RectIntersect(r, whole);
		if (limit) r = pb::RectIntersect(r, *limit);
		if (!pb::RectEmpty(r)) out.push_back(r);
	};
	if (dc->clipped)
		for (const RECT &r : dc->clip.Rects()) add(r);
	else
		add(whole);
	return out;
}

// GDI's mixing of antialiased text (measured on the system GDI, docs/PORT_M3.md): per channel, with the coverage level
// k = 0..16 turned into a weight w(k) = (k / 16) ^ (1 / 2.33):
//   text channel >= background:  out = bg + floor((fg - bg) * w(k))
//   text channel <  background:  out = fg + floor((bg - fg) * w(16 - k))
// (the darker side is treated as the one "drawn"; this reproduces every measured level within the rounding limits).
// PORT_M3.md: this is Windows 10's GDI; Windows 9x font smoothing is not available as a reference here.
struct Weights {
	double w[17];
	Weights() { for (int k = 0; k <= 16; k++) w[k] = std::pow(k / 16.0, 1.0 / 2.33); }
};
const Weights &W()
{
	static Weights t;
	return t;
}

inline uint32_t Mix(uint32_t bg, uint32_t fg, int k)   // k = 0..16
{
	if (fg >= bg) return bg + (uint32_t)std::floor((double)(fg - bg) * W().w[k]);
	return fg + (uint32_t)std::floor((double)(bg - fg) * W().w[16 - k]);
}

void BlendPixel(pb::Surface &s, int x, int y, COLORREF fg, int k)
{
	if (k <= 0) return;
	int depth = s.Depth();
	if (depth <= 8) {   // palette surfaces: GDI draws text without antialiasing, nearest colour of the table
		if (k >= 8) pb::gdi::WritePixel(s, x, y, pb::gdi::ColorToPixel(s, fg));
		return;
	}
	if (k >= 16) {
		pb::gdi::WritePixel(s, x, y, SolidPixel(s, fg));
		return;
	}
	if (depth == 16) {   // X1R5G5B5: mixed in 5-bit units, the text colour truncated to 5 bits first (measured)
		uint32_t v = pb::gdi::ReadPixel(s, x, y);
		uint32_t r = Mix((v >> 10) & 31, pb::RedOf(fg) >> 3, k), g = Mix((v >> 5) & 31, pb::GreenOf(fg) >> 3, k),
			b = Mix(v & 31, pb::BlueOf(fg) >> 3, k);
		pb::gdi::WritePixel(s, x, y, r << 10 | g << 5 | b);
		return;
	}
	COLORREF bg = pb::gdi::PixelToColor(s, pb::gdi::ReadPixel(s, x, y));
	COLORREF c = pb::Rgb(Mix(pb::RedOf(bg), pb::RedOf(fg), k), Mix(pb::GreenOf(bg), pb::GreenOf(fg), k),
		Mix(pb::BlueOf(bg), pb::BlueOf(fg), k));
	pb::gdi::WritePixel(s, x, y, pb::gdi::ColorToPixel(s, c));
}

void FillSurfaceRect(HDC dc, const RECT &r, COLORREF c, const RECT *limit)
{
	pb::Region drawn;
	for (const RECT &cr : ClipRects(dc, limit)) {
		RECT i = pb::RectIntersect(r, cr);
		if (pb::RectEmpty(i)) continue;
		uint32_t v = SolidPixel(dc->surface, c);
		for (int y = i.top; y < i.bottom; y++)
			for (int x = i.left; x < i.right; x++) pb::gdi::WritePixel(dc->surface, x, y, v);
		pb::textnotes::Wiped(dc->surface, i);
		drawn.Add(i);
	}
	if (dc->screen && !drawn.Empty()) MarkScreenDirty(drawn);
}

// Draw n characters with the pen starting at (penX, baseline) in SURFACE coordinates. dx: per-character advances
// (ExtTextOut) or null. Returns the drawn width.
int DrawGlyphs(HDC dc, const std::shared_ptr<Realized> &own, int penX, int baseline, const char *s, int n, const int *dx, const RECT *limit)
{
	Realized &rf = *own;
	pb::Surface &surf = dc->surface;
	if (!surf.HasPixels()) return 0;
	std::vector<RECT> clips = ClipRects(dc, limit);
	bool aa = surf.Depth() > 8;
	pb::Region drawn;
	// TXT1 (pb/text_notes.h): the WIDE view draws the letters again, smooth; what is drawn here stays as it is
	std::unique_ptr<pb::textnotes::Drawing> note;
	if (pb::textnotes::On() && aa) {
		auto run = std::make_shared<pb::TextRun>();
		run->text.assign(s, (size_t)n);
		run->font = own;
		run->color = pb::gdi::PixelToColor(surf, SolidPixel(surf, dc->textColor));   // (as it is shown)
		const pb::font::Metrics &tm = rf.TextMetrics();
		int pen = penX, l = penX, r = penX;
		for (int i = 0; i < n; i++) {
			const pb::font::Glyph &g = rf.GlyphOf((uint8_t)s[i], aa);
			run->pen.push_back(pen - penX);
			l = std::min(l, pen + g.left);
			pen += dx ? dx[i] : g.advance;
			r = std::max(r, std::max(pen, pen + g.left + g.width - g.advance));
		}
		run->pen.push_back(pen - penX);
		if (run->text.find_first_not_of(" \r\n\t") != std::string::npos)
			note.reset(new pb::textnotes::Drawing(surf, std::move(run), penX, baseline, RECT{l - 2, baseline - tm.ascent - 1, r + 2, baseline + tm.descent + 1}, clips));
	}
	int x = penX;
	for (int i = 0; i < n; i++) {
		const pb::font::Glyph &g = rf.GlyphOf((uint8_t)s[i], aa);
		int gx = x + g.left, gy = baseline - g.top;
		RECT gr{gx, gy, gx + g.width, gy + g.rows};
		for (const RECT &cr : clips) {
			RECT r = pb::RectIntersect(gr, cr);
			if (pb::RectEmpty(r)) continue;
			for (int py = r.top; py < r.bottom && !pb::textnotes::Blank; py++)
				for (int px = r.left; px < r.right; px++)
					BlendPixel(surf, px, py, dc->textColor, g.coverage[(size_t)(py - gy) * g.width + (px - gx)]);
			drawn.Add(r);
		}
		x += dx ? dx[i] : g.advance;
	}
	if (note) note->Done();
	if (dc->screen && !drawn.Empty()) MarkScreenDirty(drawn);
	return x - penX;
}

// TextOut / ExtTextOut: alignment, the opaque background box, then the glyphs. (x, y) logical.
BOOL TextCore(HDC dc, int x, int y, UINT options, const RECT *rect, const char *s, int n, const int *dx)
{
	if (!dc || n < 0) return 0;
	HFONT f = FontOf(dc);
	std::shared_ptr<Realized> rf = RealizedOf(f);
	const pb::font::Metrics &tm = rf->TextMetrics();
	int width = 0;
	if (dx) for (int i = 0; i < n; i++) width += dx[i];
	else width = TextWidth(*rf, s, n);
	UINT align = dc->textAlign;
	bool updateCp = (align & TA_UPDATECP) != 0;
	if (updateCp) { x = dc->cp.x; y = dc->cp.y; }
	int left;
	switch (align & 6) {
	case TA_RIGHT: left = x - width; break;
	case TA_CENTER:
		// Windows 10 (M3, measured): an odd width puts the extra pixel left of x. Windows 98 (M5, the retail main menu:
		// every centred label lies one pixel further right): left = x - width / 2
		left = Win98TextRules() ? x - width / 2 : x - (width + 1) / 2;
		break;
	default: left = x; break;
	}
	int baseline;
	switch (align & 24) {
	case TA_BASELINE: baseline = y; break;
	case TA_BOTTOM: baseline = y - tm.descent; break;
	default: baseline = y + tm.ascent; break;
	}
	if (updateCp) {
		if ((align & 6) == TA_LEFT) dc->cp.x = x + width;
		else if ((align & 6) == TA_RIGHT) dc->cp.x = x - width;
	}
	int ox = dc->origin.x, oy = dc->origin.y;
	RECT lim;
	const RECT *limit = nullptr;
	if (rect && (options & ETO_CLIPPED)) {
		lim = RECT{rect->left + ox, rect->top + oy, rect->right + ox, rect->bottom + oy};
		limit = &lim;
	}
	if (rect && (options & ETO_OPAQUE))
		FillSurfaceRect(dc, RECT{rect->left + ox, rect->top + oy, rect->right + ox, rect->bottom + oy}, dc->bkColor, limit);
	if (dc->bkMode == OPAQUE && n > 0) {
		// the background box: the advance box widened to the glyphs' ink where it overhangs (measured: a 'W' with a
		// negative left bearing extends the box to the left)
		int boxL = left, boxR = left + width, pen = left;
		bool aa = dc->surface.Depth() > 8;
		for (int i = 0; i < n; i++) {
			const pb::font::Glyph &g = rf->GlyphOf((uint8_t)s[i], aa);
			if (g.width > 0 && g.rows > 0) {
				boxL = std::min(boxL, pen + g.left);
				boxR = std::max(boxR, pen + g.left + g.width);
			}
			pen += dx ? dx[i] : g.advance;
		}
		FillSurfaceRect(dc, RECT{boxL + ox, baseline - tm.ascent + oy, boxR + ox, baseline + tm.descent + oy},
			dc->bkColor, limit);
	}
	if (n > 0) DrawGlyphs(dc, rf, left + ox, baseline + oy, s, n, dx, limit);
	if (tm.underlined || tm.struckOut) {
		int t, th;
		if (tm.underlined) {
			rf->UnderlinePos(t, th);
			FillSurfaceRect(dc, RECT{left + ox, baseline + t + oy, left + width + ox, baseline + t + th + oy}, dc->textColor, limit);
		}
		if (tm.struckOut) {
			rf->StrikeoutPos(t, th);
			FillSurfaceRect(dc, RECT{left + ox, baseline + t + oy, left + width + ox, baseline + t + th + oy}, dc->textColor, limit);
		}
	}
	return 1;
}

} // namespace

// ---------------------------------------------------------------- fonts

HFONT CreateFontIndirectA(const LOGFONTA *lf)
{
	if (!lf) return nullptr;
	HFONT f = new HFONT__();
	f->kind = OBJ_FONT;
	f->lf = *lf;
	FT().live.insert(f);
	return f;
}

HFONT CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
	DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily,
	const char *face)
{
	LOGFONTA lf;
	lf.lfHeight = height;
	lf.lfWidth = width;
	lf.lfEscapement = escapement;
	lf.lfOrientation = orientation;
	lf.lfWeight = weight;
	lf.lfItalic = (BYTE)italic;
	lf.lfUnderline = (BYTE)underline;
	lf.lfStrikeOut = (BYTE)strikeOut;
	lf.lfCharSet = (BYTE)charSet;
	lf.lfOutPrecision = (BYTE)outPrecision;
	lf.lfClipPrecision = (BYTE)clipPrecision;
	lf.lfQuality = (BYTE)quality;
	lf.lfPitchAndFamily = (BYTE)pitchAndFamily;
	if (face) {
		std::strncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
		lf.lfFaceName[LF_FACESIZE - 1] = 0;
	}
	return CreateFontIndirectA(&lf);
}

HGDIOBJ GetStockObject(int index)
{
	if (index == SYSTEM_FONT || index == ANSI_VAR_FONT || index == DEFAULT_GUI_FONT) return &FT().stockSystem;
	return GetStockGdiObject(index);   // M5: brushes and pens (win_gdi.cpp)
}

static bool SelectedAnywhere(HFONT f)
{
	for (auto &dc : S().dcs)
		if (dc->font == f) return true;
	return false;
}

HGDIOBJ SelectObjectPenBrush(HDC dc, HGDIOBJ obj);   // win_gdi.cpp (M5)

HGDIOBJ SelectObject(HDC dc, HGDIOBJ obj)
{
	if (dc && obj && (obj->kind == OBJ_PEN || obj->kind == OBJ_BRUSH)) return SelectObjectPenBrush(dc, obj);
	if (!dc || !obj || obj->kind != OBJ_FONT) return nullptr;
	HFONT f = static_cast<HFONT>(obj);
	if (!f->stock && !FT().live.count(f)) return nullptr;
	HFONT old = FontOf(dc);
	dc->font = f->stock ? nullptr : f;
	if (FT().pendingDelete.count(old) && !SelectedAnywhere(old)) {
		FT().pendingDelete.erase(old);
		FT().live.erase(old);
		delete old;
		return nullptr;   // PORT: the caller's previous font was already deleted
	}
	return old;
}

BOOL DeletePenBrush(HGDIOBJ obj);   // win_gdi.cpp (M5)

BOOL DeleteObject(HGDIOBJ obj)
{
	if (!obj) return 0;
	if (obj->stock) return 1;
	if (obj->kind == OBJ_PEN || obj->kind == OBJ_BRUSH) return DeletePenBrush(obj);
	if (obj->kind != OBJ_FONT) return 0;
	HFONT f = static_cast<HFONT>(obj);
	if (!FT().live.count(f)) return 0;
	if (SelectedAnywhere(f)) {   // Win32: the object goes when it is no longer selected
		FT().pendingDelete.insert(f);
		return 1;
	}
	FT().live.erase(f);
	delete f;
	return 1;
}

int GetObjectA(HGDIOBJ obj, int size, void *out)
{
	if (!obj || obj->kind != OBJ_FONT) return 0;
	HFONT f = static_cast<HFONT>(obj);
	if (!out) return (int)sizeof(LOGFONTA);
	int n = std::min(size, (int)sizeof(LOGFONTA));
	std::memcpy(out, &f->lf, (size_t)n);
	return n;
}

// ---------------------------------------------------------------- DC text state

COLORREF SetTextColor(HDC dc, COLORREF c) { if (!dc) return 0xFFFFFFFF; COLORREF o = dc->textColor; dc->textColor = c & 0xFFFFFF; return o; }
COLORREF GetTextColor(HDC dc) { return dc ? dc->textColor : 0xFFFFFFFF; }
COLORREF SetBkColor(HDC dc, COLORREF c) { if (!dc) return 0xFFFFFFFF; COLORREF o = dc->bkColor; dc->bkColor = c & 0xFFFFFF; return o; }
COLORREF GetBkColor(HDC dc) { return dc ? dc->bkColor : 0xFFFFFFFF; }
int SetBkMode(HDC dc, int mode)
{
	if (!dc || (mode != TRANSPARENT && mode != OPAQUE)) return 0;
	int o = dc->bkMode;
	dc->bkMode = mode;
	return o;
}
int GetBkMode(HDC dc) { return dc ? dc->bkMode : 0; }
UINT SetTextAlign(HDC dc, UINT align) { if (!dc) return 0xFFFFFFFF; UINT o = dc->textAlign; dc->textAlign = align & 31; return o; }
UINT GetTextAlign(HDC dc) { return dc ? dc->textAlign : 0xFFFFFFFF; }
BOOL MoveToEx(HDC dc, int x, int y, POINT *old)
{
	if (!dc) return 0;
	if (old) *old = dc->cp;
	dc->cp.x = x;
	dc->cp.y = y;
	return 1;
}
BOOL GetCurrentPositionEx(HDC dc, POINT *p)
{
	if (!dc || !p) return 0;
	*p = dc->cp;
	return 1;
}

// ---------------------------------------------------------------- drawing and measuring

std::function<bool(HDC, int, int, const char *, int)> g_textOutHook;

BOOL TextOutA(HDC dc, int x, int y, const char *s, int n)
{
	if (n < 0 || (n > 0 && !s)) return 0;
	if (g_textOutHook && g_textOutHook(dc, x, y, s, n)) return 1;
	return TextCore(dc, x, y, 0, nullptr, s, n, nullptr);
}

BOOL ExtTextOutA(HDC dc, int x, int y, UINT options, const RECT *rect, const char *s, UINT n, const int *dx)
{
	if (n > 0 && !s) return 0;
	return TextCore(dc, x, y, options, rect, s, (int)n, dx);
}

BOOL GetTextExtentPoint32A(HDC dc, const char *s, int n, SIZE *size)
{
	if (!dc || !size || n < 0 || (n > 0 && !s)) return 0;
	std::shared_ptr<Realized> rf = RealizedOf(FontOf(dc));
	size->cx = TextWidth(*rf, s, n);
	size->cy = rf->TextMetrics().height;
	return 1;
}

BOOL GetTextExtentPointA(HDC dc, const char *s, int n, SIZE *size)
{
	return GetTextExtentPoint32A(dc, s, n, size);   // equal for TrueType fonts (checked against GDI, PORT_M3.md)
}

BOOL GetTextMetricsA(HDC dc, TEXTMETRICA *tm)
{
	if (!dc || !tm) return 0;
	std::shared_ptr<Realized> rf = RealizedOf(FontOf(dc));
	const pb::font::Metrics &m = rf->TextMetrics();
	tm->tmHeight = m.height; tm->tmAscent = m.ascent; tm->tmDescent = m.descent;
	tm->tmInternalLeading = m.internalLeading; tm->tmExternalLeading = m.externalLeading;
	tm->tmAveCharWidth = m.aveCharWidth; tm->tmMaxCharWidth = m.maxCharWidth; tm->tmWeight = m.weight;
	tm->tmOverhang = m.overhang; tm->tmDigitizedAspectX = m.digitizedAspectX; tm->tmDigitizedAspectY = m.digitizedAspectY;
	tm->tmFirstChar = m.firstChar; tm->tmLastChar = m.lastChar; tm->tmDefaultChar = m.defaultChar;
	tm->tmBreakChar = m.breakChar; tm->tmItalic = m.italic; tm->tmUnderlined = m.underlined;
	tm->tmStruckOut = m.struckOut; tm->tmPitchAndFamily = m.pitchAndFamily; tm->tmCharSet = m.charSet;
	return 1;
}

int GetTextFaceA(HDC dc, int size, char *out)
{
	if (!dc) return 0;
	std::shared_ptr<Realized> rf = RealizedOf(FontOf(dc));
	const std::string &name = rf->FaceName();
	if (!out) return (int)name.size() + 1;
	if (size <= 0) return 0;
	int n = std::min((int)name.size(), size - 1);
	std::memcpy(out, name.data(), (size_t)n);
	out[n] = 0;
	return n;
}

BOOL GetCharWidth32A(HDC dc, UINT first, UINT last, int *widths)
{
	if (!dc || !widths || first > last || last > 255) return 0;
	std::shared_ptr<Realized> rf = RealizedOf(FontOf(dc));
	for (UINT c = first; c <= last; c++) widths[c - first] = rf->Advance((uint8_t)c);
	return 1;
}

BOOL LPtoDP(HDC dc, POINT *, int) { return dc ? 1 : 0; }
BOOL DPtoLP(HDC dc, POINT *, int) { return dc ? 1 : 0; }

// ---------------------------------------------------------------- DrawTextA (subset, see win.h)

int DrawTextA(HDC dc, const char *s, int n, RECT *rect, UINT format)
{
	if (!dc || !rect) return 0;
	if (n < 0) n = s ? (int)std::strlen(s) : 0;
	std::shared_ptr<Realized> rf = RealizedOf(FontOf(dc));
	const pb::font::Metrics &tm = rf->TextMetrics();
	// prefix processing: "&&" -> "&", "&x" -> "x"
	std::string text;
	for (int i = 0; i < n; i++) {
		char c = s[i];
		if (!(format & DT_NOPREFIX) && c == '&') {
			if (i + 1 < n) { text += s[++i]; }
			continue;
		}
		text += c;
	}
	int lineH = tm.height + ((format & DT_EXTERNALLEADING) ? tm.externalLeading : 0);
	int maxW = rect->right - rect->left;
	// split into lines; calcW = the width DT_CALCRECT counts for the line
	struct DtLine { std::string text; int calcW; };
	std::vector<DtLine> lines;
	auto plain = [&](const std::string &t) { lines.push_back(DtLine{t, TextWidth(*rf, t.data(), (int)t.size())}); };
	if (format & DT_SINGLELINE) {
		std::string one;   // CR and LF take no room on a single line (measured)
		for (char c : text)
			if (c != '\r' && c != '\n') one += c;
		plain(one);
	} else {
		std::string cur;
		auto flushWords = [&](const std::string &para) {
			if (!(format & DT_WORDBREAK)) { plain(para); return; }
			// break at spaces: a line takes words while they fit; the spaces at a break are not drawn; a word wider
			// than the rectangle stands on its own line
			size_t i = 0;
			std::string line;
			while (i <= para.size()) {
				size_t j = para.find(' ', i);
				if (j == std::string::npos) j = para.size();
				std::string word = para.substr(i, j - i);
				std::string cand = line.empty() ? word : line + " " + word;
				if (!line.empty() && TextWidth(*rf, cand.data(), (int)cand.size()) > maxW) {
					// DT_CALCRECT counts the space at the break when it still fits; the alignment does not (measured)
					int w = TextWidth(*rf, line.data(), (int)line.size());
					int ws = w + rf->Advance(' ');
					lines.push_back(DtLine{line, ws <= maxW ? ws : w});
					line = word;
				} else {
					line = cand;
				}
				i = j + 1;
				if (j == para.size()) break;
			}
			plain(line);
		};
		for (size_t i = 0; i < text.size(); i++) {
			char c = text[i];
			if (c == '\r' || c == '\n') {
				flushWords(cur);
				cur.clear();
				if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') i++;
				continue;
			}
			cur += c;
		}
		flushWords(cur);
	}
	int total = lineH * (int)lines.size();
	if (format & DT_CALCRECT) {
		int w = 0;
		for (auto &l : lines) w = std::max(w, l.calcW);
		rect->right = rect->left + w;   // the widest line, also with DT_WORDBREAK (measured)
		rect->bottom = rect->top + total;
		return total;
	}
	int y = rect->top;
	if (format & DT_SINGLELINE) {
		if (format & DT_VCENTER) y = (rect->top + rect->bottom - lineH) / 2;
		else if (format & DT_BOTTOM) y = rect->bottom - lineH;
	}
	UINT oldAlign = dc->textAlign;
	dc->textAlign = TA_TOP | TA_LEFT;
	RECT clip = *rect;
	for (auto &dl : lines) {
		const std::string &l = dl.text;
		int w = TextWidth(*rf, l.data(), (int)l.size());
		int x = rect->left;
		// centred as TA_CENTER at the middle of the rectangle (an odd remainder goes left, also for lines wider than it)
		if (format & DT_CENTER) x = (rect->left + rect->right) / 2 - (w + 1) / 2;
		else if (format & DT_RIGHT) x = rect->right - w;
		TextCore(dc, x, y, (format & DT_NOCLIP) ? 0u : (UINT)ETO_CLIPPED, &clip, l.data(), (int)l.size(), nullptr);
		y += lineH;
	}
	dc->textAlign = oldAlign;
	if ((format & DT_SINGLELINE) && (format & (DT_VCENTER | DT_BOTTOM))) return y - rect->top;
	return total;
}

// ---------------------------------------------------------------- private fonts

void *AddFontMemResourceEx(const void *data, DWORD size, void *, DWORD *numFonts)
{
	uintptr_t h = 0;
	int n = pb::font::AddMemFont((const uint8_t *)data, size, &h);
	if (numFonts) *numFonts = (DWORD)n;
	return n ? (void *)h : nullptr;
}

BOOL RemoveFontMemResourceEx(void *handle)
{
	return pb::font::RemoveMemFont((uintptr_t)handle) ? 1 : 0;
}

int AddFontResourceExA(const char *path, DWORD, void *)
{
	if (!path) return 0;
	pb::os::OsFile f;
	if (!f.Open(path, pb::os::OpenMode::ReadOnly)) return 0;
	int64_t size = f.Seek(0, 2);
	if (size <= 0 || f.Seek(0, 0) < 0) return 0;
	std::vector<uint8_t> data((size_t)size);
	if (f.Read(data.data(), data.size()) != data.size()) return 0;
	uintptr_t h = 0;
	int n = pb::font::AddMemFont(data.data(), data.size(), &h);
	if (n) FT().fileFonts[pb::UpperCp1252(path)] = h;
	return n;
}

BOOL RemoveFontResourceExA(const char *path, DWORD, void *)
{
	if (!path) return 0;
	auto it = FT().fileFonts.find(pb::UpperCp1252(path));
	if (it == FT().fileFonts.end()) return 0;
	pb::font::RemoveMemFont(it->second);
	FT().fileFonts.erase(it);
	return 1;
}

// ---------------------------------------------------------------- locale (Windows-1252, LOCALE_SYSTEM_DEFAULT)

// GetStringTypeExA(CT_CTYPE1) of a Windows-1252 byte: the Unicode properties of the character it maps to.
static WORD CType1(uint8_t b)
{
	// the bytes where the system's tables differ from the general rules below (measured on the system: C1_DEFINED
	// 0x200, which Windows 9x did not have, is left out)
	switch (b) {
	case 0x80: case 0x88: case 0x98: case 0x99: return 0;                               // euro, circumflex, tilde, TM
	case 0xAA: case 0xB5: case 0xBA: return C1_LOWER | C1_PUNCT | C1_ALPHA;             // ordinals, micro
	case 0xAD: return C1_CNTRL | C1_PUNCT;                                              // soft hyphen
	case 0xB2: case 0xB3: case 0xB9: return C1_DIGIT | C1_PUNCT;                        // superscript digits
	}
	uint16_t u = pb::font::Cp1252ToUnicode(b);
	WORD t = 0;
	if (u < 0x20 || (u >= 0x7f && u < 0xa0)) t |= C1_CNTRL;
	if ((u >= 0x09 && u <= 0x0d) || u == 0x20 || u == 0xa0 || u == 0x85) t |= C1_SPACE;
	if (u == 0x09 || u == 0x20 || u == 0xa0) t |= C1_BLANK;
	if (u >= '0' && u <= '9') t |= C1_DIGIT;
	if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F')) t |= C1_XDIGIT;
	bool upper = (u >= 'A' && u <= 'Z') || (u >= 0xc0 && u <= 0xde && u != 0xd7) || u == 0x160 || u == 0x152 ||
		u == 0x17d || u == 0x178;
	bool lower = (u >= 'a' && u <= 'z') || (u >= 0xdf && u <= 0xff && u != 0xf7) || u == 0x161 || u == 0x153 ||
		u == 0x17e || u == 0x192 || u == 0xaa || u == 0xba || u == 0xb5;
	if (upper) t |= C1_UPPER | C1_ALPHA;
	if (lower) t |= C1_LOWER | C1_ALPHA;
	if (u == 0x2c6 || u == 0x2dc) t |= C1_ALPHA;   // modifier letters
	bool punct = (u > 0x20 && u < 0x7f && !(t & (C1_ALPHA | C1_DIGIT))) ||
		(u >= 0xa1 && u <= 0xbf && u != 0xaa && u != 0xba && u != 0xb5) || u == 0xd7 || u == 0xf7 ||
		(u >= 0x2000 && u < 0x2100) || u == 0x20ac || u == 0x2122;
	if (punct) t |= C1_PUNCT;
	return t;
}

BOOL GetStringTypeExA(DWORD, DWORD infoType, const char *s, int n, WORD *types)
{
	if (!s || !types || infoType != CT_CTYPE1) return 0;
	if (n < 0) n = (int)std::strlen(s) + 1;
	for (int i = 0; i < n; i++) types[i] = CType1((uint8_t)s[i]);
	return 1;
}

BOOL IsDBCSLeadByte(BYTE) { return 0; }

char *CharNextA(const char *p)
{
	if (!p) return nullptr;
	return const_cast<char *>(*p ? p + 1 : p);
}

char *CharPrevA(const char *start, const char *p)
{
	if (!p) return nullptr;
	return const_cast<char *>(p > start ? p - 1 : start);
}

} // namespace pbwin
