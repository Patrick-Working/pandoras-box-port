// pb/text_view.h -- TXT1 (docs/PORT_TEXT.md): the texts of the game as the WIDE view shows them: smooth, at the output's own resolution, each at the
// place, in the width and the colour the game gave it. Made from the notes of the frame (pb/text_notes.h) and from the pixels that are shown. No SDL.
//
// A note counts where the shown pixels are still those the text left there. There PLAIN has what lay under the letters, and the smooth letters are drawn
// over it; everywhere else (covered, or drawn in a way that is not followed) the picture stays as it is and nothing is drawn.
#ifndef PB_TEXT_VIEW_H
#define PB_TEXT_VIEW_H
#include "pb/housing_art.h"
#include "pb/text_notes.h"

#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace pb {
namespace housing {

// LST2 (pb/text_strip.h): the rows of the frame, between the columns LEFT and RIGHT, that are shown by another way: here nothing is done for them
struct Middle {
	int left = 0, right = 0;
	int edge = 0;                                                // so wide a part beside it, left and right, changes with it at every step
	Rect box{0, 0, 0, 0}, text{0, 0, 0, 0};                      // the box it is in and the text in that: nothing behind them is seen through them
	std::vector<std::pair<int, int>> rows;                       // from, to; one below the other
	bool Any() const { return !rows.empty(); }
	bool Holds(const Rect &r) const;                             // all of it
	bool operator==(const Middle &o) const { return left == o.left && right == o.right && rows == o.rows; }
	Middle Less(int n) const;                                    // N pixels less at every edge
	std::vector<Rect> Beside(int w, int h) const;                // the rest of a frame of W x H, in parts that do not overlap
	// the output's pixels whose middle lies in R of the frame, which lies at R * KX - OX
	static Rect Out(const Rect &r, double kx, double ky, double ox, double oy, int w, int h);
};

class TextView {
public:
	static constexpr int kW = 800, kH = 600;
	struct Item {
		std::shared_ptr<const TextRun> run;
		int x = 0, y = 0;                                        // the pen at the start, the baseline; pixels of the frame
		Rect box;
		std::vector<uint8_t> seen;                               // per pixel of the box: it is to be seen here
		bool Seen(int px, int py) const { return PtIn(px, py) && seen[(size_t)(py - box.top) * (size_t)(box.right - box.left) + (size_t)(px - box.left)]; }
		bool PtIn(int px, int py) const { return px >= box.left && px < box.right && py >= box.top && py < box.bottom; }
		bool Same(const Item &o) const { return x == o.x && y == o.y && box.left == o.box.left && box.top == o.box.top && box.right == o.box.right && box.bottom == o.box.bottom && (run == o.run || run->Same(*o.run)) && seen == o.seen; }
	};
	using Items = std::vector<std::shared_ptr<const Item>>;
	// THE ONE PLACE where a text gets another size or place than the game gave it: how far it is moved (pixels of the frame) and how much larger it is
	// drawn, from its pen and baseline. Now all stay as they are. (A larger one also needs room: SEEN of its item is what it may cover.)
	struct Fit { double dx = 0, dy = 0, size = 1; };
	static Fit FitOf(const Item &i);

	// SHOWN: kW x kH pixels, X1R5G5B5, as the window shows them; NOTES: where they come from, the lowest first
	// MIDDLE: the texts that lie wholly in it are left out, and PLAIN is not told what lies under them (the caller does)
	void Read(const std::vector<uint16_t> &shown, const std::vector<std::shared_ptr<const TextNotes>> &notes, const Middle &middle = Middle());
	std::vector<uint16_t> &PlainToFill() { return m_plain; }
	// which pixels of N, in the part IN of it, are still what the text left there: PX as they are, STRIDE from row to row; false: none of its letters
	static bool SeenIn(const TextNote &n, const Rect &in, const uint16_t *px, ptrdiff_t stride, bool through, std::vector<uint8_t> &seen);
	const std::vector<uint16_t> &Plain() const { return m_plain; }   // SHOWN without the texts that are drawn smooth
	const Items &Now() const { return m_items; }

	// a picture of the texts: the point F of the frame lies at F * KX - OX
	struct Eye { int w = 0, h = 0; double kx = 1, ky = 1, ox = 0, oy = 0; bool operator==(const Eye &o) const { return w == o.w && h == o.h && kx == o.kx && ky == o.ky && ox == o.ox && oy == o.oy; } };
	struct Canvas { Picture px; Eye eye; Items drawn; Middle middle; };         // R G B A, alpha 0 where there is none
	bool Paint(Canvas &c, const Eye &eye, Rect &changed);        // only what is another than last time; false: nothing
	bool Paint(Canvas &c, const Eye &eye, std::vector<Rect> &changed, const Middle &middle);   // in parts; nothing in MIDDLE
	// one line of a text, whole, not cut by anything; INK: of each of them, in PX
	void PaintLine(Picture &px, const Eye &eye, const Items &items, std::vector<Rect> &ink);
	void Forget() { m_items.clear(); m_plain.clear(); }

	enum { kNone, kStays, kMissing, kAside, kThrough, kDouble, kTwice };   // (tests) planted errors: texts that are gone stay; every fourth is lost; drawn two pixels
	int Plant = 0;                                               // beside; also where something lies over them; the old letters stay under them; one is drawn twice

private:
	struct Glyph { font::Realized::Smooth s; bool any = false; };
	using Key = std::tuple<const font::Realized *, int, long, long, int>;
	const Glyph &GlyphOf(const std::shared_ptr<font::Realized> &f, uint8_t ch, double sx, double sy, int phase);
	void Draw(Picture &px, const Eye &eye, const Item &i, const Rect &to, Rect *ink = nullptr);
	std::vector<uint16_t> m_plain;
	Items m_items;
	std::map<Key, Glyph> m_glyphs;
	std::set<std::shared_ptr<font::Realized>> m_fonts;           // (kept alive while their letters are)
	std::vector<int> m_fx, m_fy;                                 // of the canvas being drawn: the pixel of the frame under each of its columns and rows
};

} // namespace housing
} // namespace pb
#endif
