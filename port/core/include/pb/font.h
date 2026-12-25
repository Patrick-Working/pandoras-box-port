// pb/font.h -- milestone M3: TrueType fonts for pbwin's text calls (docs/PORT_M3.md), rendered with FreeType and tuned
// so that every metric equals what Windows GDI gives for the same LOGFONT (owner decision 2026-12-02: the game's own
// BKANT.TTF from the owner's data, FreeType, GDI metrics).
//
// What the game asks for (docs/understanding/TEXT_AND_FONTS.md 3.3, the CreateFontA sites in src_tu/): face "Book
// Antiqua" (LANGENU string 0x1f), negative pixel heights 12, 14, 16, 17, 18, 24, 40, 55 and the list boxes' item
// height, weights 0 / 500 / 700 (strings 0x20 / 0x22 / 0x26), DEFAULT_CHARSET, ANTIALIASED_QUALITY, DEFAULT_PITCH.
// The shipped BKANT.TTF is Regular only, so GDI synthesised the bold.
//
// How GDI's numbers are reproduced (each rule measured against the system GDI by tests/m3_test.cpp; PORT_M3.md):
//  * size: lfHeight < 0 -> ppem = -lfHeight (the em height); lfHeight > 0 -> the largest ppem whose cell height
//    (ascent + descent) fits; 0 -> GDI's default height;
//  * ascent / descent: the font's VDMX record for the ppem (yMax, -yMin), else the OS/2 Windows ascent / descent scaled;
//  * advance widths: the TrueType hinted advance (hdmx table where it has the ppem, else the bytecode-hinted advance) =
//    FreeType's TrueType interpreter version 35 (the Windows 9x rasteriser's behaviour), rounded to whole pixels;
//    GetTextExtentPoint32 = the sum of the advances (GDI's TextOut and extents do not kern);
//  * synthetic bold (a regular face asked for weight >= 600): every advance one pixel wider and the glyph emboldened;
//  * characters: Windows-1252 byte -> Unicode -> the font's Unicode cmap; a character the font lacks uses glyph 0.
#ifndef PB_FONT_H
#define PB_FONT_H
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace font {

// A LOGFONTA, reduced to what the realisation uses.
struct Request {
	int32_t height = 0, width = 0, escapement = 0, orientation = 0, weight = 0;
	uint8_t italic = 0, underline = 0, strikeOut = 0, charSet = 0, outPrecision = 0, clipPrecision = 0, quality = 0,
		pitchAndFamily = 0;
	std::string faceName;
};

// TEXTMETRICA's fields.
struct Metrics {
	int32_t height = 0, ascent = 0, descent = 0, internalLeading = 0, externalLeading = 0, aveCharWidth = 0,
		maxCharWidth = 0, weight = 0, overhang = 0, digitizedAspectX = 96, digitizedAspectY = 96;
	uint8_t firstChar = 0, lastChar = 0, defaultChar = 0, breakChar = 0, italic = 0, underlined = 0, struckOut = 0,
		pitchAndFamily = 0, charSet = 0;
};

// One rendered character: coverage level 0..16 per pixel (0 = background, 16 = full text colour; GDI's 4 x 4
// oversampled grey levels), placed relative to the pen position on the baseline (left = x offset of column 0,
// top = rows above the baseline of row 0).
struct Glyph {
	int32_t left = 0, top = 0, width = 0, rows = 0;
	int32_t advance = 0;                  // whole pixels (the GDI advance width)
	std::vector<uint8_t> coverage;        // width * rows
};

class Face;   // a registered TrueType file (FreeType face)

// A font as GDI realised it for a DC: the face, the size, the simulations, the metrics; glyphs cached per byte.
class Realized {
public:
	~Realized();
	const Metrics &TextMetrics() const { return m_tm; }
	const std::string &FaceName() const { return m_faceName; }     // GetTextFaceA
	int Ppem() const { return m_ppem; }
	bool Antialiased() const { return m_aa; }
	bool SyntheticBold() const { return m_bold; }
	int Advance(uint8_t ch);                                          // GetCharWidth32A of one Windows-1252 byte
	// the glyph antialiased (when the font is: Antialiased()) or as GDI draws it on palette surfaces (mono, 0 / 255)
	const Glyph &GlyphOf(uint8_t ch, bool allowAntialias = true);
	// underline / strike-out rectangles relative to the baseline (y down), from the font's post / OS/2 tables
	void UnderlinePos(int &top, int &thickness) const { top = m_ulTop; thickness = m_ulThick; }
	void StrikeoutPos(int &top, int &thickness) const { top = m_soTop; thickness = m_soThick; }
	// TXT1 (pb/text_view.h): the same character smooth, without hinting, for an output with SX x SY pixels to one of the game: 256 levels, its left
	// edge PHASE (0 .. 1) of an output pixel right of the pen. False: nothing to draw
	struct Smooth { int left = 0, top = 0, width = 0, rows = 0; std::vector<uint8_t> level; };
	bool SmoothOf(uint8_t ch, double sx, double sy, double phase, Smooth &out);
	double NaturalAdvance(uint8_t ch);                                // in pixels of the game, not rounded, the bold one with its extra
private:
	friend std::shared_ptr<Realized> Realize(const Request &r);
	Realized() = default;
	void Render(uint8_t ch, bool aa, Glyph &g);
	std::shared_ptr<Face> m_face;          // null: no font file at all (nothing drawn, zero widths)
	std::string m_faceName;
	Metrics m_tm;
	int m_ppem = 0;
	bool m_aa = false, m_bold = false, m_italic = false;
	int m_ulTop = 0, m_ulThick = 1, m_soTop = 0, m_soThick = 1;
	bool m_haveAdv[256] = {};
	int m_adv[256] = {};
	bool m_haveGlyph[2][256] = {};
	Glyph m_glyph[2][256];                 // [0] mono, [1] antialiased
	void *m_size = nullptr;                // FT_Size of this ppem
	void *m_smooth = nullptr;              // (TXT1) FT_Size of m_smoothX x m_smoothY
	long m_smoothX = 0, m_smoothY = 0;
};

// ---- the font table (AddFontMemResourceEx / AddFontResourceEx: process-private)
// Registers every face of a TrueType file (copied). Returns the number of faces added (0: not a usable font) and a
// handle for RemoveMemFont.
int AddMemFont(const uint8_t *data, size_t size, uintptr_t *handle);
bool RemoveMemFont(uintptr_t handle);
// The family used when a request names a face that is not registered (GDI's font substitution). PORT: GDI picked a
// system font here; the port uses this family (empty = the first registered face). docs/PORT_M3.md "missing font".
void SetSubstitute(const std::string &family);
std::vector<std::string> Families();
void Reset();                              // forget every registered font (tests)

// Text smoothing (M5, the owner's choice; a setting): Grey = what Windows 10 GDI draws for ANTIALIASED_QUALITY (grey
// levels up to 8 and from 18 pixels per em: M3's measured default); None = Windows 98 with its default FontSmoothing 0
// (and Windows 95 without Plus!): no grey levels at any size, the mono glyphs of M3. pbwin realises a font at every
// call, so a change applies to the next drawing (the cache is cleared on a change).
enum class Smoothing { None, Grey };
void SetSmoothing(Smoothing s);
Smoothing GetSmoothing();

// The port's start-up: registers the game's own BKANT.TTF ("data:\BKANT.TTF", the CD's DATA folder; the original's
// installer put it into the system, the exe never loads it) and returns the number of faces registered. Missing font
// (docs/PORT_M3.md): GDI substituted another face (measured on Windows 10: "Arial" for the game's request); here the
// files of `fallbacks` (pb::os paths or host paths given by the platform layer) are tried in order and the first one
// that loads becomes the substitute for every face name; with none, text measures zero and draws nothing.
int LoadGameFonts(const std::vector<std::string> &fallbacks = {});

// CreateFont's realisation (cached per request).
std::shared_ptr<Realized> Realize(const Request &r);

// Windows-1252 byte -> Unicode as MultiByteToWideChar(1252) maps it (the five undefined bytes map to U+0081 etc.).
uint16_t Cp1252ToUnicode(uint8_t c);
} // namespace font
} // namespace pb
#endif
