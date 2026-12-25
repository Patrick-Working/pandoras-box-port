// pb/text_strip.h -- LST2 (docs/PORT_TEXT.md, "A long text that is scrolled"): the long text of the box in front (CScrMediaView), line by line, for the WIDE
// view. While it is scrolled nothing in its middle is looked for, painted or sent anew: each line's letters are painted once (Line::px) and then only laid
// where the line stands. Every picture is the one TextView makes, pixel for pixel. No SDL.
//
// The middle is made of those rows of the frame that show the text exactly as its own surface has it, over nothing but its ground, and that no letter which
// is cut by the box's edge comes near. The rest (the edges, a picture in the text, whatever lies over it) goes the way of all other texts.
#ifndef PB_TEXT_STRIP_H
#define PB_TEXT_STRIP_H
#include "pb/text_view.h"

#include <memory>
#include <vector>

namespace pb {
namespace housing {

class TextStrip {
public:
	struct Text { const Surface *text = nullptr, *tile = nullptr; int off = 0; Rect at, box; };   // rows from OFF on lie at AT (the frame); its ground is TILE, again and again
	static bool InFront(Text &t);                                // false: the box in front has none

	struct Line {
		int y = 0;                                               // its baseline; rows and columns of the text
		Rect box;
		std::vector<const TextNote *> notes;
		bool tried = false, fits = false;                        // it can be drawn so
		Picture px;                                              // its letters, output pixels, from column X on, its baseline at row UP
		int x = 0, up = 0;
		Rect ink;                                                // where there can be some, from column 0 and the baseline on
	};
	struct Put { size_t line; int x, y, from, to; };             // LINE's picture lies at X, Y of the output; its rows FROM to TO are to be seen

	// SHOWN: as TextView::Read has it. True: MIDDLE() is not empty
	bool Look(const Text &t, const std::vector<uint16_t> &shown, const TextView::Eye &eye, TextView &letters);
	const Middle &Now() const { return m_middle; }
	void Ground(std::vector<uint16_t> &plain) const;              // what TextView::Read has left out there
	const std::vector<Put> &Puts() const { return m_puts; }
	const Line &At(size_t i) const { return m_lines[i]; }
	size_t Lines() const { return m_lines.size(); }
	uint32_t Made() const { return m_made; }                     // another number: all lines are others than before
	void Forget();
	bool PlantThrough = false;                                   // (tests) it does not see what lies over it
	static constexpr int kEdge = 4;                              // so far the HD layer's soft edge reaches (sharp_view.cpp: three pixels eaten away, one between)

private:
	void Lines(const Text &t);
	void Try(size_t i, const Text &t, const TextView::Eye &eye, TextView &letters);
	bool Bare(int row, const Text &t);
	Middle m_middle;
	std::vector<Put> m_puts;
	std::shared_ptr<TextNotes> m_notes;                          // (kept: its address stands for the text)
	const TextNote *m_first = nullptr;                           // (and so many from here on: Line::notes point into it)
	size_t m_count = 0;
	const Surface *m_text = nullptr;
	Text m_last;
	Rect m_at;
	TextView::Eye m_eye;
	std::vector<Line> m_lines;
	std::vector<uint8_t> m_rows;                                 // per row of the text: 0 not looked at; 1 only ground under its letters; 2 more
	int m_over = 0, m_under = 0;                                 // the most rows a line has over and under its baseline
	uint32_t m_made = 0;
};

} // namespace housing
} // namespace pb
#endif
