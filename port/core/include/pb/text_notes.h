// pb/text_notes.h -- TXT1 (docs/PORT_TEXT.md): what the game has written, and where it lies now. For the WIDE view only; switched off (ORIGINAL,
// tests, tools) nothing here is ever made and no call costs more than a look at a pointer.
//
// Every text the game draws ends in pbwin::TextOutA. There a NOTE is laid beside the surface it is drawn into: the string, font, colour, place, and for
// each pixel of its box what stood there before the letters came (UNDER) and what stands there now (WITH). The pixels themselves are drawn as ever.
// A plain copy from one surface to another (BitBlt, also through a mask, also into another depth) takes the notes along, cut to what was copied; what is
// overwritten or filled is taken out of the notes that lay there. All other ways of writing pixels (sprites, blends, a puzzle that writes its rows
// itself) are not told: whoever uses a note compares WITH against the pixels as they are, and what differs is covered.
#ifndef PB_TEXT_NOTES_H
#define PB_TEXT_NOTES_H
#include "pb/font.h"
#include "pb/surface.h"

#include <memory>
#include <string>
#include <vector>

namespace pb {

struct TextRun {                             // one call of TextOut
	std::string text;
	std::shared_ptr<font::Realized> font;
	ColorRef color = 0;
	std::vector<int> pen;                    // where each character starts, from the first one; one more: the end
	bool Same(const TextRun &o) const { return font == o.font && color == o.color && text == o.text && pen == o.pen; }
};

struct TextNote {
	std::shared_ptr<const TextRun> run;
	int x = 0, y = 0;                        // the pen at the start, the baseline; pixels of the surface
	Rect box;                                // its place there, a little more than the letters
	std::vector<uint8_t> seen;               // per pixel of the box: nothing has been laid over it
	std::vector<uint32_t> under, with;       // raw pixels
	int W() const { return box.right - box.left; }
	size_t At(int px, int py) const { return (size_t)(py - box.top) * (size_t)W() + (size_t)(px - box.left); }
};

struct TextNotes { std::vector<TextNote> list; };   // the order in which they were drawn

namespace textnotes {
void SetOn(bool on);
bool On();
extern bool Blank;                           // (tests) the game runs as ever, but no letter is drawn: what every text covers can be seen
// a text is drawn between the two: SURFACE, its box (surface pixels) and the rectangles it is cut to
class Drawing {
public:
	Drawing(Surface &s, std::shared_ptr<const TextRun> run, int x, int y, const Rect &box, const std::vector<Rect> &clips);
	void Done();
private:
	Surface &m_s;
	TextNote m_n;
};
void Wiped(Surface &s, const Rect &r);       // all of R has been written anew
// W x H pixels have been copied from SRC (SX, SY) to DST (X, Y), all inside both; MASKED: only where the mask of SRC lets them through
void Copied(Surface &dst, int x, int y, int w, int h, const Surface &src, int sx, int sy, bool masked);
inline bool Any(const Surface &s) { return s.Data().notes != nullptr; }
std::shared_ptr<TextNotes> Cut(const Surface &s, const Rect &r);   // a copy of the notes in R
} // namespace textnotes
} // namespace pb
#endif
