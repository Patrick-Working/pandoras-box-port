// pb/help.h -- milestone M7: the quick help, first-visit tips and the hint / free messages. A RUN-TIME READER of the
// owner's MediaView 2.0 titles (help\pandora.m20, help\message.m20) and a layout / paint engine on the port's text calls
// that draws a topic the way MediaView drew it inside the game's CMediaDialog (D-help, docs/PORT_PLAN.md).
//
// The format is the one docs/HELP_FORMAT.md describes (container: magic 0x01045F3F, a one-leaf B-tree directory; one
// internal file ">XXXXXXXX" per topic named by the WinHelp context hash; |FONT; topic records 0x20 paragraph group /
// 0x23 table with the WinHelp compressed numbers). Nothing of the help text is part of the port: everything is read
// from the owner's files when a tip is shown. No MediaView code is ported (a vendor library): the layout follows the
// rules measured on the retail game's pictures (HELP_FORMAT.md section 3, checked again by tests/m7_compare.py).
#ifndef PB_HELP_H
#define PB_HELP_H
#include "pb/win.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pb {
namespace help {

// WinHelp context hash (h = h * 43 + v(c), v = toupper(c) - '0', '0' -> 10), the name of a topic's internal file
uint32_t ContextHash(const std::string &name);

struct FontDesc {               // a |FONT descriptor (44 bytes): the face and a LOGFONT body
	std::string face;           // "Book Antiqua" (the ",0" suffix of the face table cut off)
	int32_t height = 0;         // points, negative
	int32_t weight = 400;
	uint8_t italic = 0, underline = 0, strikeOut = 0, charSet = 0, pitchFamily = 0;
	double zoom = 1;            // PORT (UIX1): Title::SetZoom
	uint32_t color = 0;         // PORT (UIX1): a COLORREF (the titles: all black)
	int Ppem() const;           // round(|height| * 96 / 72): 9 pt -> 12, 14 pt -> 19
};

struct ParaInfo {               // the paragraph info of a record or table cell (twips)
	int align = 0;              // 0 left, 1 right, 2 centre, 3 justify
	int32_t textOffset = 0;
	int32_t spaceBefore = 0, spaceAfter = 0, lineSpacing = 0, leftIndent = 0, rightIndent = 0, firstIndent = 0;
	int32_t tabInterval = 0;    // 0 = not given (the default 720)
	std::vector<int32_t> tabs;  // explicit stops
};

struct Item {
	enum Kind { Text, Tab, ParEnd, LineBreak, Nbsp, NbHyphen, Object, Other };
	Kind kind = Text;
	std::string text;           // Text: Windows-1252 bytes; Object: the embedded window's argument ("!hint.bmp")
	int font = -1;              // the font active there (-1 = none yet)
};

struct Cell { int column = 0; ParaInfo info; std::vector<Item> items; };

struct Record {
	int type = 0x20;            // 0x20 paragraph group, 0x23 table
	ParaInfo info;              // 0x20
	std::vector<Item> items;    // 0x20
	int columns = 0;            // 0x23
	std::vector<Cell> cells;    // 0x23
	// PORT14: the table header's three u16 (w2 = the table's left in twips by the measured layout; w4, w6 not used) and per column
	// (a, b): the gap before the column and its width, both in 1/32767 of the view width (measured, docs/PORT_M14.md)
	int tw2 = 0, tw4 = 0, tw6 = 0;
	std::vector<std::pair<int, int>> colAB;
};

struct Topic {
	std::string context;        // the name asked for
	uint32_t hash = 0;
	std::vector<Record> records;
};

class Title {
public:
	// reads the whole file through pb::os (game path, e.g. "data:\HELP\PANDORA.M20"); false: missing or not a title
	bool Open(const std::string &gamePath);
	bool Parse(std::vector<uint8_t> bytes);
	// the topic of a context name ("direct", "imageqh"); false (and `error`) when it is absent or does not decode
	bool FindTopic(const std::string &context, Topic &out) const;
	bool HasFile(const std::string &name) const { return m_dir.count(name) != 0; }
	std::vector<std::string> FileNames() const;
	// PORT14: an embedded MVIMAGE window's picture, the baggage file of its argument ("!hint.bmp" -> "hint.bmp", a 24-bit BMP): its
	// size and (rgb != nullptr) its pixels as COLORREFs, top row first; false when the file is missing or not a 24-bit BMP
	bool Bitmap(const std::string &arg, int &w, int &h, std::vector<uint32_t> *rgb = nullptr) const;
	const std::vector<FontDesc> &Fonts() const { return m_fonts; }
	bool IsOpen() const { return !m_data.empty(); }
	// PORT (UIX1): letters, indents, spaces and pictures of its topics ZOOM times larger (the wide view); before a topic is laid out
	void SetZoom(double zoom) { m_zoom = zoom; for (FontDesc &f : m_fonts) f.zoom = zoom; }
	double Zoom() const { return m_zoom; }
	void SetFonts(std::vector<FontDesc> f) { m_fonts = std::move(f); SetZoom(m_zoom); }   // PUN1: for a topic that comes from no title (ui_eula.cpp)
	mutable std::string error;
private:
	bool File(const std::string &name, const uint8_t *&p, size_t &n) const;
	std::vector<uint8_t> m_data;
	std::map<std::string, std::pair<size_t, size_t>> m_dir;   // internal file -> offset, size
	std::vector<FontDesc> m_fonts;
	double m_zoom = 1;
};

// ---- layout (pixels; the rules of HELP_FORMAT.md 3, measured on the retail pictures)
struct Run { int x = 0; int font = 0; std::string text; bool symbol = false; };
// PORT14: an inline picture (command 0x86, an MVIMAGE embedded window): a box of the picture's size standing on the baseline
struct Pic { int x = 0, w = 0, h = 0; std::string arg; };
struct Line {
	int top = 0, baseline = 0, height = 0;   // relative to the topic's top
	int x0 = 0;                              // first pen position
	int width = 0;                           // without trailing spaces (centring)
	std::vector<Run> runs;
	std::vector<Pic> pics;                   // PORT14
};
struct Layout {
	std::vector<Line> lines;
	int height = 0;                          // the topic's height (MediaView's reported size)
	int width = 0;                           // the view width (lines wrap 3 pixels earlier; centred lines use all of it)
};

// The font engine's view of a help font (pbwin CreateFontA of the face at -ppem, weight, italic).
struct FontMetrics { int ascent = 0, descent = 0; };
FontMetrics MetricsOf(const FontDesc &f);
int TextWidth(const FontDesc &f, const std::string &s);

Layout LayoutTopic(const Title &t, const Topic &topic, int width);
// draws the laid-out lines, transparent, in black, with `ox` / `oy` the topic's origin in the DC
void PaintTopic(pbwin::HDC dc, const Title &t, const Layout &l, int ox, int oy);

} // namespace help
} // namespace pb
#endif
