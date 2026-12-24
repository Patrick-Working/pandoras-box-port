// pb/text_layout.h -- TextLayout (src_tu/tu113_textlayout.cpp, TU 113): the word wrapper of the About panel, the message
// and success dialogs, the story screen and the puzzle tips (TEXT_AND_FONTS 3.5). Milestone M3.
//
// Wrap 0x4f7370 is "equivalent" in match/status.csv (proven against the exe); this port follows that text exactly, on
// pbwin's GDI calls (GetTextExtentPoint32A of each word with the font that is selected at that moment, LPtoDP).
// Pass 1 cuts the text into runs: words (ended by a space, CR, a "%b" / "%B" bold toggle, a DBCS lead byte or the end),
// CR breaks and DBCS pairs; after each separator the white space (GetStringTypeExA C1_SPACE, stopping at a CR) is
// skipped. Pass 2 fills lines: a run goes to a new line when x + its width + the following space (only if the byte
// after it is a space; the bold space when the line is bold so far) exceeds the width; a CR ends the line.
// ORIGINAL QUIRKS kept: the last line's width excludes its last run; a run wider than the width alone produces an
// empty line record before it (first > last); the fit test adds the bold space when the LINE is bold so far, the
// width sum adds the bold space when the RUN is bold.
// PORT: two original crashes are guarded: "%b" without a bold font (the original dereferenced a null font object;
// here the regular font stays selected) and a first run wider than the width (the original read runs[-1].end: here
// the empty line ends at first - 1).
#ifndef PB_TEXT_LAYOUT_H
#define PB_TEXT_LAYOUT_H
#include "pb/win.h"

#include <string>
#include <vector>

namespace pb {

struct TlLine {          // 0x1c bytes in the original
	int first = 0, last = 0;        // byte offsets, inclusive
	int width = 0, height = 0;
	bool bold = false;              // the line holds a %b run
	int firstRun = 0, lastRun = 0;
	int Len() const { return last - first + 1; }
};

struct TlRun {           // 0x10 bytes
	int start = 0, end = 0, width = 0;
	bool brk = false, bold = false;
};

class TextLayout {
public:
	TextLayout();                                                       // 0x4f7110
	void SetText(const std::string &s) { m_text = s; }                  // 0x4f72c0
	void SetFonts(pbwin::HFONT regular, pbwin::HFONT bold) { m_font = regular; m_boldFont = bold; }   // +0x00 / +0x04
	bool Wrap(pbwin::HDC dc, int width);                                // 0x4f7370
	int MaxLineHeight() const;                                          // 0x4f72d0
	void SkipSpaces(size_t &cur) const;                                 // 0x4f72f0 (a byte offset as the cursor)
	int GetLineCount() const { return (int)m_lines.size(); }
	int GetLineLength(int i) const { return m_lines[i].Len(); }
	int GetLineStart(int i) const { return m_lines[i].first; }
	const std::vector<TlLine> &Lines() const { return m_lines; }
	const std::vector<TlRun> &Runs() const { return m_runs; }
	const std::string &Text() const { return m_text; }
	int WrapWidth() const { return m_wrapWidth; }                        // +0x2c
	int LineHeight() const { return m_lineHeight; }                      // +0x30
private:
	pbwin::HFONT m_font = nullptr, m_boldFont = nullptr;
	std::vector<TlLine> m_lines;
	std::vector<TlRun> m_runs;
	std::string m_text;
	int m_wrapWidth = 0;
	int m_lineHeight = 0;
};

} // namespace pb
#endif
