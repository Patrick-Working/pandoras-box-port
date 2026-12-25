// housing.cpp -- WID1 (docs/PORT_WIDE.md): the housing's layout, pointer and pictures, version 1. See pb/housing.h.
#include "pb/housing.h"
#include "pb/hdui.h"
#include "pb/touch_zones.h"
#include "pb/win.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cmath>

namespace pb {
namespace housing {

namespace {
struct CmdName { Cmd c; const char *n; };
const CmdName kNames[] = {
	{Cmd::Menu, "menu"}, {Cmd::Back, "back"}, {Cmd::Help, "help"}, {Cmd::Magnifier, "magnifier"}, {Cmd::Rotate, "rotate"},
	{Cmd::RotateBack, "rotate-back"}, {Cmd::Flip, "flip"}, {Cmd::ViewLeft, "view-left"}, {Cmd::ViewRight, "view-right"}, {Cmd::Grid, "grid"},
	{Cmd::Slow, "slow"}, {Cmd::Normal, "normal"}, {Cmd::Blue, "blue"}, {Cmd::Yellow, "yellow"}, {Cmd::Red, "red"}, {Cmd::Green, "green"},
	{Cmd::Eraser, "eraser"}, {Cmd::ClearAll, "clear-all"}, {Cmd::Undo, "undo"}, {Cmd::Fast, "fast"}, {Cmd::Animate, "animate"}, {Cmd::Labels, "labels"}, {Cmd::Hd, "hd"}, {Cmd::HdPack, "hd-pack"}, {Cmd::Tutorial, "tutorial"}, {Cmd::Gallery, "gallery"}, {Cmd::PuzzlesOnly, "puzzles-only"}, {Cmd::Options, "options"}, {Cmd::Load, "load"}, {Cmd::HdWork, "hd-work"}, {Cmd::HdGui, "hd-gui"}, {Cmd::HdAll, "hd-all"}, {Cmd::HdStart, "hd-start"}, {Cmd::HdStop, "hd-stop"}, {Cmd::HdClose, "hd-close"}, {Cmd::Restart, "restart"}, {Cmd::Free, "free"},
		 {Cmd::Remove, "remove"}, {Cmd::Pause, "pause"}, {Cmd::Hint, "hint"}, {Cmd::Row0, "row0"}, {(Cmd)101, "row1"}, {(Cmd)102, "row2"}, {(Cmd)103, "row3"},
	{(Cmd)104, "row4"}, {(Cmd)105, "row5"}, {(Cmd)106, "row6"}, {(Cmd)107, "row7"},
};
} // namespace

const char *NameOf(Cmd c)
{
	for (const CmdName &k : kNames)
		if (k.c == c) return k.n;
	return "none";
}

Cmd CmdOf(const std::string &name)
{
	for (const CmdName &k : kNames)
		if (name == k.n) return k.c;
	return Cmd::None;
}

// ================================================================ the layout (docs/PORT_WIDE_TOUCH.md 3)
namespace {

constexpr double kLargest = 2.3;      // times the game's own size
constexpr double kRow = 73;          // the middle of the top row where a side is wide
constexpr double kLabel = 17;        // a name's height under its button
double Under(double name) { return 5.6 + .27 * name; }       // from the button's lowest edge to the middle of its name in letters of NAME
double Below(double name) { return Under(name) + 14 + 1.1 * (name - Place::kNameLeast); }   // and from there to the next button at least

} // namespace
double Place::Name(double &width, double &size) const
{
	size = name;
	width = Art::TextWidth(item.label, size);
	if (width > labelW) { size *= labelW / width; width = labelW; }
	return y + h / 2 + labelY;
}
double Place::WordX() const { return x + (ends ? (kBarEnd - kBarEndR) * h / 2 : 0); }
double Place::WordBase(size_t i) const { return y - h / 2 + h * kBarMid + (kCapital - kWordStep * ((double)lines.size() - 1)) * letters / 2 + kWordStep * letters * (double)i; }
namespace {
// UIX4: the names of a row or a column in one size, the largest up to MOST in which each has its width
void Names(std::vector<Place> &v, size_t first, double most)
{
	for (size_t i = first; i < v.size(); i++)
		if (v[i].labelW > 0) most = std::min(most, v[i].labelW * 64 / std::max(1.0, Art::TextWidth(v[i].item.label, 64)));
	most = std::max(most, Place::kNameLeast);
	for (size_t i = first; i < v.size(); i++) {
		v[i].labelY += Under(most) - Under(v[i].name);
		v[i].name = most;
	}
}

// one picture as large as its body fits a room, the body's middle at X, Y
Place Fit(const Item &i, double x, double y, double w, double h, double label)
{
	const double k = std::min(kLargest, std::min(w / Place::Bw(i), h / Place::Bh(i)));
	Place p;
	p.item = i;
	p.x = x; p.y = y; p.k = k;
	p.w = Place::Bw(i) * k; p.h = Place::Bh(i) * k;
	p.labelW = label;
	p.labelY = p.Low() + Under(p.name) - (y + p.h / 2);               // (under the side and shadow, not on them)
	return p;
}

// what leaves or asks (Menu, Pause, Back; Restart, Free Puzzle) on a side with one column: three places above y = 200, the same on every screen
constexpr double kSlot = 64, kSlotTop = 68;
void Slots(const std::vector<Item> &items, double cx, double door, std::vector<Place> &out)
{
	double y = kSlotTop;
	for (const Item &i : items) {
		Place p = Fit(i, cx, y, 36, 40, door - 4);
		p.hitW = door - 2;                                     // (the whole width of the wood: more than the button shows)
		p.hitH = kSlot;
		p.labelY = std::max(p.labelY, 30 - p.h / 2);           // (Menu and Restart on one line)
		out.push_back(p);
		y += kSlot;
	}
}

// one column in the middle of the free width, centred between Y0 and Y1 (names included), all pictures at one scale as on the game's strip;
// "Clear All" keeps a wider distance: it throws everything away. SAME off (Help, Hint, the magnifier: pictures of several sizes): each body 48 units
void Column(const std::vector<Item> &items, double units, double y0, double y1, double most, double step, std::vector<Place> &out, bool same = true)
{
	const double n = (double)items.size(), cx = (units - kPost) / 2;
	if (items.empty()) return;
	const bool undo = items.back().cmd == Cmd::Undo;           // (the last one below "Clear All", as far away from it)
	const double gap = items[items.size() - (undo ? 2 : 1)].cmd == Cmd::ClearAll && n > 1 ? 16 : 0;
	step = std::min(step, (y1 - y0 - (undo ? 2 : 1) * gap) / n);
	const double name = std::max(Place::kNameLeast, std::min(Place::kNameMost, Place::kNameLeast + (step - 79) * .2));   // (seven tools at 16:9: the room is the buttons')
	const double h = std::min(most, step - Below(name));         // (a name stands clear of the next button)
	const size_t first = out.size();
	double k = kLargest, y = (y0 + y1 - (undo ? 2 : 1) * gap - step * n) / 2 + (step - kLabel) / 2;
	for (const Item &i : items) if (i.cmd != Cmd::Undo) k = std::min(k, std::min((cx - 2) / std::max(i.bx + Place::Bw(i) / 2, i.pw - i.bx - Place::Bw(i) / 2), std::min(most / Place::Bh(i), h / std::max(Place::Bh(i), i.ph - i.by))));   // (the shadow stays on the wood)
	for (const Item &i : items) {
		if (gap > 0 && (i.cmd == Cmd::ClearAll || i.cmd == Cmd::Undo)) y += gap;
		const double q = same && i.cmd != Cmd::Undo ? k : std::min(48.0, h) / std::max(Place::Bw(i), Place::Bh(i));
		out.push_back(Fit(i, cx, y, Place::Bw(i) * q, Place::Bh(i) * q, units - kPost - 4));
		y += step;
	}
	Names(out, first, name);
}

// UIX1: the main menu's plates, one below the other from kBarTop on. All words have one size, the largest that leaves kWordPad beside the longest; a word of
// two parts goes on two lines where it would have to be smaller than kWordLeast in one. Narrow sides: first the post at the edge gives way, then the handles
void Bars(const std::vector<Item> &items, double units, Layout &l)
{
	if (items.empty()) return;
	double one = 0, two = 0;                                   // the longest word at one em a unit, whole and in its parts
	auto parts = [](const std::string &t) { std::vector<std::string> v; const size_t k = t.find(' '); v.push_back(t.substr(0, k)); if (k != std::string::npos) v.push_back(t.substr(k + 1)); return v; };
	for (const Item &i : items) {
		one = std::max(one, Art::TextWidth(i.word, 64) / 64);
		for (const std::string &t : parts(i.word)) two = std::max(two, Art::TextWidth(t, 64) / 64);
	}
	const double handles = (kBarEnd + kBarEndR) * kBarH, rim = 2 * kBarRim * kBarH, beside = 2 * kWordPad + rim;
	const bool split = units < one * kWordLeast + beside + handles + 8 + kLeastPost;
	const double least = (split ? two : one) * kWordLeast + beside;   // (of the plate between its handles)
	const bool ends = units >= least + handles + 8 + kLeastPost;
	l.post = std::max(0.0, std::min(kPost, units - least - (ends ? handles + 8 : 10)));
	if (l.post < kLeastPost) l.post = 0;
	const double door = units - l.post, w = std::min(door - (ends ? 8 : 10), 224.0), body = w - (ends ? handles : 0);
	// not higher than kWordMost of the plate; two lines: 3 units free above and below them, between the engraved lines
	const double most = split ? (kBarBody * kBarH - rim - 6) / (kCapital + kWordStep) : kWordMost * kBarBody * kBarH / kCapital;
	const double size = std::max(kWordLeast, std::min(most, (body - beside) / (split ? two : one)));
	double y = kBarTop + kBarH / 2;
	for (const Item &i : items) {
		Place p;
		p.item = i;
		p.item.pw = p.item.bw = w;
		p.item.ph = p.item.bh = kBarH;
		p.item.bx = p.item.by = p.item.px = p.item.py = 0;
		p.x = door / 2;
		p.y = y;
		p.w = w;
		p.h = kBarH;
		p.k = 1;
		p.letters = size;
		p.ends = ends;
		if (split) p.lines = parts(i.word);
		else p.lines.push_back(i.word);
		l.right.push_back(p);
		y += kBarStep;
	}
}

// PAN1, Find and Fill (the owner, 2026-12-24: "can the colors be clustered in two columns, with erase and clear being in two columns, and the undo button
// being on the bottom"): blue yellow / red green, a gap, erase and Clear All, a gap, Undo in the middle. DOOR: the free width, for two places of 48
constexpr double kTwoColumns = 113;    // from this free width on two places of 48 stand side by side and the switches keep their 44 units
void Palette(const std::vector<Item> &items, double door, double y0, double y1, std::vector<Place> &out)
{
	constexpr double kGap = 26, kMostStep = 92;
	const double step = std::min(kMostStep, (y1 - y0 - 2 * kGap) / 4), off = std::min(52.0, door / 4), c = door / 2, h = std::min(58.0, step - Below(Place::kNameMost));
	const size_t first = out.size();
	double k = kLargest, y = (y0 + y1 - 4 * step - 2 * kGap) / 2 + (step - kLabel) / 2;
	for (const Item &i : items)
		if (i.cmd != Cmd::Undo) k = std::min(k, std::min(h / std::max(Place::Bh(i), i.ph - i.by), std::min((2 * off - 8) / Place::Bw(i), (off - 1) / std::max(i.bx + Place::Bw(i) / 2, i.pw - i.bx - Place::Bw(i) / 2))));
	double body = 0;
	for (size_t n = 0; n < items.size(); n++) {
		const Item &i = items[n];
		if (n && n % 2 == 0) y += step + (n >= 4 ? kGap : 0);
		if (i.cmd == Cmd::Undo) {                                // (a disc: a little larger than the switches are high, as large to the eye)
			const double d = std::min(step - Below(Place::kNameMost), std::max(44.0, body * 1.15));
			out.push_back(Fit(i, c, y, d, d, door - 4));
			continue;
		}
		out.push_back(Fit(i, c + (n % 2 ? off : -off), y, Place::Bw(i) * k, Place::Bh(i) * k, 2 * off - 4));
		body = std::max(body, out.back().h);
	}
	Names(out, first, Place::kNameMost);
}

void Split(const std::vector<Item> &all, std::vector<Item> &top, std::vector<Item> &rest)
{
	for (const Item &i : all) (Leaves(i.cmd) ? top : rest).push_back(i);
}

} // namespace

// what leaves, stops or throws away stands at the top, away from the thumbs (docs/PORT_WIDE_TOUCH.md 3.1, the owner's rule)
bool Leaves(Cmd c) { return c == Cmd::Menu || c == Cmd::Back || c == Cmd::Remove || c == Cmd::Restart || c == Cmd::Free; }

Layout Arrange(const State &s, double units)
{
	Layout l;
	units = std::min(kMaxSide, std::max(kMinSide, units));    // (Housing::SetSize never asks for less or more)
	std::vector<Item> ltop, lrest, rtop, rrest;
	Split(s.nav, ltop, lrest);
	// the watch: one place for it, the same in every puzzle on every screen
	for (size_t i = 0; i < lrest.size(); i++)
		if (lrest[i].cmd == Cmd::Pause) {
			const Item &w = lrest[i];
			const double k = std::min(kLargest, 44 / Place::Bw(w));
			Place p = Fit(w, kPost + (units - kPost) / 2, kPauseY, Place::Bw(w) * k, 1e9, units - kPost - 4);
			p.y -= w.crown * p.k / 2;                              // (its dial counts, not the crown)
			l.left.push_back(p);
			// UIX4: its place is fixed, so its name takes what is left of the wood under it (to 576), nearer to it than other names
			Names(l.left, l.left.size() - 1, std::min(Place::kNameMost, (573.9 - p.Low()) / .9));
			Place &q = l.left.back();
			q.labelY = std::min(q.labelY, 575.9 - .45 * q.name - (q.y + q.h / 2));
			lrest.erase(lrest.begin() + (ptrdiff_t)i);
			break;
		}
	Split(s.play, rtop, rrest);
	std::vector<Item> bars;
	for (size_t i = 0; i < rrest.size();)
		if (rrest[i].word.empty()) i++;
		else { bars.push_back(rrest[i]); rrest.erase(rrest.begin() + (ptrdiff_t)i); }
	std::vector<Place> none;
	Bars(bars, units, l);
	none.swap(l.right);                                        // (behind Remove Player, in the game's order)
	const double rdoor = units - l.post, rc = rdoor / 2;       // (the right side's wood)
	// the open menu's rows: copper plates one below the other on the box's wood
	for (size_t i = 0; i < s.rows.size(); i++) {
		const double n = (double)s.rows.size(), room = kMenuH - 90 - 16, h = s.page ? (n > 2 ? 56 : 62) : std::min(66.0, room / n), high = s.page ? 48 : std::min(52.0, h - 6), wide = std::min(290.0, 142 / 25.0 * high);
		const double y = (s.page ? kMenuY + kMenuH - 18 - h * (n - (double)i) : kMenuY + 90 + (room - h * n) / 2 + h * (double)i) + h / 2;   // (eight rows: 50 units each; PAGE: at the foot, the words stand above)
		l.rows.push_back(RowPlace{s.rows[i], kMenuX + kMenuW / 2.0 - wide / 2, y - high / 2, kMenuX + kMenuW / 2.0 + wide / 2, y + high / 2});
	}
	double letters = 23;                                       // (one size for all: what the longest word allows, 12 units free on each side of it)
	for (const RowPlace &r : l.rows) {
		const double k = Art::TextWidth(r.item.label, 64) / 64, free = r.x1 - r.x0 - 2 * (.34 * (r.y1 - r.y0) + 12);
		if (k > 0) letters = std::min(letters, free / k);
	}
	for (RowPlace &r : l.rows) r.letters = letters;
	const double door = units - kPost, c = door / 2;
	if (units < kFullSide) {
		// Menu and Back one below the other above y = 200, a gap of at least 60 units, then the rest: one button level with the middle of the
		// tools on the other side
		Slots(ltop, c, door, l.left);
		Column(lrest, units, 256, 490, 66, 110, l.left, false);
		// the side is given in x from its own left edge: the left panel's door starts behind its post
		for (Place &p : l.left) if (p.item.cmd != Cmd::Pause) p.x += kPost;
	} else {
		// a row of buttons round X: up to four at the top, two below the plate
		auto line = [&](const std::vector<Item> &v, double x, double y, double most, double wide) {
			const double n = (double)v.size(), step = std::min(wide, (door - 4) / std::max(1.0, n)), d = std::min(most, step - 6);
			x -= step * (n - 1) / 2;
			const size_t first = l.left.size();
			for (const Item &i : v) {
				const double k = std::min(std::min(kLargest, d / Place::Bw(i)), (y - 42.5) * 2 / (Place::Bh(i) + i.crown));   // (nothing over the top rail)       // (bodies of one width; the watch's crown stands above the row)
				Place p = Fit(i, x, y, Place::Bw(i) * k, 1e9, n > 1 ? step - 2 : door - 8);
				p.y -= i.crown * p.k / 2;
				l.left.push_back(p);
				x += step;
			}
			Names(l.left, first, Place::kNameMost);
			double low = 0;                                         // the names of a row on one line
			for (size_t i = first; i < l.left.size(); i++) low = std::max(low, l.left[i].y + l.left[i].h / 2 + l.left[i].labelY);
			for (size_t i = first; i < l.left.size(); i++) l.left[i].labelY = low - l.left[i].y - l.left[i].h / 2;
		};
		l.plate = !s.title.empty();                               // (the start picture has nothing to say: plain wood)
		line(ltop, kPost + c, kRow, 40, 72);
		line(lrest, kPost + c, 432, 48, 72);                      // (the distance of Menu and Back above: one column each)
	}
	// the right side: one column, as the game's own strip has it. Restart, Free Puzzle, Remove player (each asks before it acts) at the top, level with Menu
	const bool wide = units >= kFullSide;
	if (!wide) Slots(rtop, rc, rdoor, l.right);
	else
		for (size_t i = 0; i < rtop.size(); i++) {
			const double x = rtop.size() > 1 ? i ? rc + 36 : rc - 36 : rc;
			l.right.push_back(Fit(rtop[i], x, kRow, 40, 46, rtop.size() > 1 ? 70 : rdoor - 4));
			if (i + 1 == rtop.size()) Names(l.right, 0, Place::kNameMost);
		}
	// six tools: a smaller gap, else they were too small
	const bool undo = rrest.size() == 7 && rrest.back().cmd == Cmd::Undo;
	if (undo && door >= kTwoColumns) Palette(rrest, door, !wide && rtop.size() > 1 ? 170 : 124, 570, l.right);
	else if (undo) Column(rrest, units, rtop.size() > 1 ? 180 : 118, rtop.size() > 1 ? 580 : 577, 86, 128, l.right);   // (16:9 has 79 units of wood)
	else Column(rrest, units, !wide && rtop.size() > 1 ? (rrest.size() <= 5 ? 194 : 184) : rrest.size() <= 5 ? 170 : 130, 570, 86, 128, l.right);
	l.right.insert(l.right.end(), none.begin(), none.end());
	// one column: a single Help stands level with the middle of the tools
	if (!wide && lrest.size() == 1 && !rrest.empty() && rrest.size() <= 5) {
		double y0 = 1e9, y1 = -1e9;
		for (const Place &p : l.right)
			if (!Leaves(p.item.cmd)) { y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
		l.left.back().y = (y0 + y1) / 2;
	}
	// in the order of the game's list
	auto rank = [&](const Place &p) { size_t n = 0; while (n < s.nav.size() && s.nav[n].cmd != p.item.cmd) n++; return n; };
	std::stable_sort(l.left.begin(), l.left.end(), [&](const Place &a, const Place &b) { return rank(a) < rank(b); });
	zones::Grow(l, units);                                     // ZON1: what a finger presses
	return l;
}

// ================================================================ Housing
Housing::Housing() { KeepUndo(); SetSize(800, 600); }

unsigned Housing::LoadArt(Directory *screens)
{
	m_art.Load(screens);
	m_panel.clear();
	m_buttons.clear();
	m_rev[0]++;
	m_rev[1]++;
	return m_art.Missing();
}

void Housing::SetSize(int outW, int outH) { SetSize(outW, outH, Box{0, 0, std::max(1, outW), std::max(1, outH)}); }

void Housing::SetSize(int outW, int outH, const Box &free)
{
	outW = std::max(1, outW);
	outH = std::max(1, outH);
	Box a;                                                     // (within the output, whatever the system says; nothing left = all of it)
	a.x = std::max(0, std::min(free.x, outW));
	a.y = std::max(0, std::min(free.y, outH));
	a.w = std::min(free.x + free.w, outW) - a.x;
	a.h = std::min(free.y + free.h, outH) - a.y;
	if (a.w < outW / 2 || a.h < outH / 2 || a.w < 1 || a.h < 1) a = Box{0, 0, outW, outH};
	if (outW == m_w && outH == m_h && a.x == m_free.x && a.y == m_free.y && a.w == m_free.w && a.h == m_free.h) return;
	m_w = outW;
	m_h = outH;
	m_free = a;
	m_s = std::min(a.h / 600.0, a.w / (800 + 2 * kMinSide));   // the game and both panels at 16:9 are always there whole
	m_frame.w = std::max(1, std::min(a.w, (int)std::floor(800 * m_s + .5)));
	m_frame.h = std::max(1, std::min(a.h, (int)std::floor(600 * m_s + .5)));
	const int most = (int)std::floor(kMaxSide * m_s + .5), side = std::min(most, (a.w - m_frame.w) / 2);
	m_frame.x = std::max(a.x + side, std::min((outW - m_frame.w) / 2, a.x + a.w - side - m_frame.w));
	m_frame.y = std::max(a.y, std::min((outH - m_frame.h) / 2, a.y + a.h - m_frame.h));
	const int l = std::min(most, m_frame.x - a.x), r = std::min(most, a.x + a.w - m_frame.x - m_frame.w);
	m_left = m_right = Box();
	if (l > 0) m_left = Box{m_frame.x - l, m_frame.y, l, m_frame.h};
	if (r > 0) m_right = Box{m_frame.x + m_frame.w, m_frame.y, r, m_frame.h};
	m_units = std::min(kMaxSide, std::max(kMinSide, (a.w / m_s - 800) / 2));   // (not from the pixels: the same buttons at every size)
	m_panel.clear();
	m_buttons.clear();
	PointerCancel();
	m_look[0].clear();
	m_look[1].clear();
	m_layout = Arrange(m_state, m_units);
	m_rev[0]++;
	m_rev[1]++;
}

// the plate's text: the game's status text, which stays until the next one comes, but only on ITS screen. The game empties its line a
// moment after the change (StatusBarTick 0x4fee20 is late by design), so the old screen's text is not taken a second time
void Housing::TakeNote()
{
	if (m_state.screen != m_screen && !m_plantNote) {
		m_screen = m_state.screen;
		m_note.clear();
		m_old = m_state.status;
	}
	// what the menu's button said goes with the menu: a finger that has left hovers over nothing else that would change it
	const bool menu = !m_state.rows.empty();
	const bool closed = m_menuOpen && !menu;
	m_menuOpen = menu;
	if (closed) {
		m_note.clear();
		m_old = m_state.status;
	}
	if (m_state.status == m_old) return;                       // (only when it changes: a button pointed at beside the picture has its say too)
	m_old = m_state.status;
	if (!m_old.empty()) m_note = m_old;
}

std::vector<Cover> Housing::Covers() const
{
	std::vector<Cover> v;
	State s;
	// asked of the game, not of the last Update: on a new screen the small ones are not seen for a moment. tests/housing_runner.inc: OneOfTwo
	ReadGame(s, false);
	if (m_plant == Plant::Never) s.never.clear();
	if (m_plant != Plant::Both) CoversOf(s, v);
	if (m_layout.plate && !s.foot.empty() && m_plant != Plant::Clock) ClockCover(v);   // the time stands on the plate
	return v;
}

// the pictures of the buttons and their sizes
void Housing::Dress(std::vector<Item> &v)
{
	for (Item &i : v) {
		if (!i.face || !LoadFacesOf(m_art, i)) { i.face = 0; continue; }
		int x, y, w, h;
		m_art.FaceBox(i.face, x, y, w, h);
		i.px = x; i.py = y; i.pw = w; i.ph = h;
		m_art.FaceBody(i.face, i.bx, i.by, i.bw, i.bh);
		if (i.cmd == Cmd::Pause && i.bh > i.bw) {              // the watch: its dial, not the crown at the upper right, is what stands in line
			i.crown = .235 * i.bh;                              // (nor the ring at its right)
			i.bw = std::min(i.bw, i.bh - i.crown);
		}
		if (m_plant == Plant::Number && !i.number.empty()) i.number += "1";
	}
}

// ---- HDP1: the box "HD Textures"
namespace {
std::string Percent(double share) { return std::to_string((int)(std::min(1.0, std::max(0.0, share)) * 100)) + " %"; }
std::string RowText(const HdWork::State &n)
{
	const std::string what = n.gui ? "HD Interface: " : "HD Textures: ";
	if (n.kind == HdWork::Works) return what + Percent(n.share);
	if (n.kind == HdWork::Waits) return what + Percent(n.share) + ", Waiting";
	if (n.kind == HdWork::Finished && !n.gui) return "HD Textures: Finished";
	return "Process HD Textures Now";
}
}

// the title, the sentences, and last the line under the bar ("": no bar)
std::vector<std::string> Housing::PageWords() const
{
	const HdWork::State &n = m_now;
	const bool runs = n.kind == HdWork::Works || n.kind == HdWork::Waits, on = !runs && n.kind != HdWork::Finished && n.share > 0;
	const std::string stay = " The puzzles' own pictures stay as they are.";
	const std::string more = n.timeAll.empty() ? "" : "Everything: also the map and the cities, " + n.timeAll + "." + stay;
	const std::string bar = Percent(n.share) + (n.time.empty() ? "" : ", " + n.time);
	std::vector<std::string> v{"HD Textures"};
	auto say = [&v](const std::string &t) { if (!t.empty()) v.push_back(t); };
	if (n.kind == HdWork::Finished) {
		say(n.gui ? "The interface is finished." : "All pictures are finished: the interface, the map and the cities." + stay);
		if (n.gui) say(more);
		say(n.gui ? "" : Percent(1));
	} else if (runs) {
		say(n.kind == HdWork::Waits ? n.why : "You can play on, use other apps or lock the screen. New pictures are shown at once.");
		say(n.gui ? "Now: the interface only." : "Now: the interface, the map and the cities." + stay);
	} else {
		if (n.kind == HdWork::Failed) say(n.why);
		if (on && !n.gui) say("Everything is not finished, and goes on where it was." + stay);
		if (!on) {
			if (n.kind != HdWork::Failed) say("Makes the game's pictures four times finer, on this device, from your own disc.");
			if (!n.timeGui.empty()) say("Interface: buttons, panels and boxes, " + n.timeGui + ".");
		}
		if (!on || n.gui) say(more);
	}
	if (runs) v.push_back(bar);
	else if (on) v.push_back((n.gui ? "Interface: " : "Everything: ") + bar);
	else if (n.kind != HdWork::Finished || n.gui) v.push_back("");
	return v;
}

void Housing::PaintPage(Picture &o) const
{
	const double s = m_s, cx = kMenuW / 2.0 * s;
	const std::vector<std::string> words = PageWords();
	const uint32_t copper = 0xe29854, pale = 0xd6b08a;
	Art::TextCentred(o, cx, 106 * s, words[0], 26 * s, copper);
	const double top = m_layout.rows.empty() ? kMenuH : m_layout.rows.front().y0 - kMenuY;   // (the first button; the bar stands above it)
	double size = 20, step = 25, y = 0;
	const double room = top - (words.back().empty() ? 8 : 64) - 126;
	for (;; size -= .5, step -= .6) {                           // (three buttons: less room, smaller letters)
		int lines = 0;
		for (size_t i = 1; i + 1 < words.size(); i++) lines += (int)Art::Wrap(words[i], size * s, 420 * s).size();
		const double h = lines * step + ((double)words.size() - 3) * 5;
		y = 126 + step / 2 + std::max(0.0, std::min(14.0, (room - h) / 2));
		if (h <= room || size < 13) break;
	}
	for (size_t i = 1; i + 1 < words.size(); i++) {
		for (const std::string &t : Art::Wrap(words[i], size * s, 420 * s)) { Art::TextCentred(o, cx, y * s, t, size * s, pale); y += step; }
		y += 5;
	}
	m_pageLetters = size;
	if (words.back().empty()) return;
	// the bar: a trough cut into the wood, light at its lower right edge, and copper in it
	const double bx = 71, bw = kMenuW - 142.0, by = top - 60, bh = 26, part = m_now.kind == HdWork::Finished ? 1 : std::min(1.0, std::max(0.0, m_now.share));
	auto fill = [&](double x0, double y0, double x1, double y1, auto colour) {
		const int a = (int)(x0 * s + .5), b = (int)(x1 * s + .5), c = (int)(y0 * s + .5), d = (int)(y1 * s + .5);
		for (int py = std::max(0, c); py < std::min(o.h, d); py++)
			for (int px = std::max(0, a); px < std::min(o.w, b); px++) colour(o.At(px, py), (py + .5 - c) / std::max(1, d - c));
	};
	auto flat = [](int r, int g, int b) { return [=](uint8_t *p, double) { p[0] = (uint8_t)r; p[1] = (uint8_t)g; p[2] = (uint8_t)b; }; };
	fill(bx, by, bx + bw, by + bh, flat(150, 88, 44));
	fill(bx, by, bx + bw - 1.5, by + bh - 1.5, flat(24, 9, 4));
	fill(bx + 1.5, by + 1.5, bx + bw - 1.5, by + bh - 1.5, flat(44, 18, 9));
	fill(bx + 4, by + 4, bx + 4 + (bw - 8) * part, by + bh - 4, [](uint8_t *p, double q) {
		const double li = 1.12 - .45 * q + (q < .12 ? .2 : 0) - (q > .88 ? .2 : 0);
		p[0] = (uint8_t)std::min(255.0, 228 * li); p[1] = (uint8_t)std::min(255.0, 142 * li); p[2] = (uint8_t)std::min(255.0, 62 * li);
	});
	Art::TextCentred(o, cx, (by + bh + 17) * s, words.back(), 19 * s, pale);
}

void Housing::NewSharp(std::shared_ptr<const HdUi> hd, Directory *screens)
{
	m_art.UseSharp(std::move(hd));                              // (which picture belongs to which button is looked up when it is read: all anew)
	m_menuBox = Picture();
	LoadArt(screens);
	m_rev[2]++;
}

bool Housing::TakePack()
{
	if (!m_packAsked || !m_steps.empty() || pbwin::InputPending() || MenuOpen()) return false;
	m_packAsked = false;
	return true;
}

bool Housing::Update()
{
	ReadGame(m_state, m_magnifier, m_viewer);
	auto without = [this](Cmd c) { m_state.nav.erase(std::remove_if(m_state.nav.begin(), m_state.nav.end(), [c](const Item &i) { return i.cmd == c; }), m_state.nav.end()); };
	if (m_plant == Plant::Neither) without(Cmd::Help);
	if (m_plant == Plant::Lost && !m_state.play.empty()) m_state.play.erase(m_state.play.begin());
	m_state.page = false;
	if (m_state.rows.empty()) m_page = false;
	else if (m_work) {
		m_now = m_work->Now();
		if (m_page) {
			m_state.page = true;
			m_state.rows.clear();
			const bool runs = m_now.kind == HdWork::Works || m_now.kind == HdWork::Waits;
			if (runs) m_state.rows.push_back(Item{Cmd::HdStop, Sign::Menu, "Stop", "", false});
			else {
				const bool on = m_now.kind != HdWork::Finished && m_now.share > 0;   // (stopped: the same goes on; from the interface alone one may go over to all)
				if (on) m_state.rows.push_back(Item{Cmd::HdStart, Sign::Menu, "Go On", "", false});
				else if (!m_now.timeGui.empty()) m_state.rows.push_back(Item{Cmd::HdGui, Sign::Menu, "Interface Only (Fast)", "", false});
				if (!m_now.timeAll.empty() && !(on && !m_now.gui)) m_state.rows.push_back(Item{Cmd::HdAll, Sign::Menu, "Everything (Slow)", "", false});
			}
			if (m_packRow) {
				m_state.rows.push_back(Item{Cmd::HdPack, Sign::Menu, "Load HD Pack", "", false});
				m_state.rows.back().grey = runs;                  // (two at once would write the same files)
			}
			m_state.rows.push_back(Item{Cmd::HdClose, Sign::Menu, "Back", "", false});
		}
	}
	if (!m_page) {
	if (!m_state.rows.empty() && m_work) m_state.rows.push_back(Item{Cmd::HdWork, Sign::Menu, RowText(m_now), "", false});
	if (!m_state.rows.empty() && m_packRow && !m_work) m_state.rows.push_back(Item{Cmd::HdPack, Sign::Menu, "Load HD Pack", "", false});
	if (!m_state.rows.empty() && m_art.Sharp()) m_state.rows.push_back(Item{Cmd::Hd, Sign::Menu, std::string("HD Graphics: ") + (HdOn() ? "On" : "Off"), "", false});
	if (!m_state.rows.empty()) m_state.rows.push_back(Item{Cmd::Labels, Sign::Menu, std::string("Button Labels: ") + (m_labels ? "On" : "Off"), "", false});
	}
	Dress(m_state.nav);
	Dress(m_state.play);
	TakeNote();
	m_layout = Arrange(m_state, m_units);
	for (Cmd *q : {&m_held, &m_hover}) {
		if (*q == Cmd::None) continue;
		bool there = false;                                    // the button under the finger went away: the press ends without effect
		for (const auto *v : {&m_layout.left, &m_layout.right})
			for (const Place &p : *v) there |= p.item.cmd == *q && !p.item.grey && !m_state.box;
		for (const RowPlace &p : m_layout.rows) there |= p.item.cmd == *q;
		if (there) continue;
		*q = Cmd::None;
		if (q == &m_held) m_inside = false;
	}
	std::string look[3];
	look[0] = look[1] = "rails " + std::to_string(m_state.rails) + (m_labels ? " names" : "") + (HdOn() ? " hd\n" : "\n");
	look[2] = HdOn() ? "hd\n" : "";
	auto add = [&](std::string &t, const Item &i) {
		t += std::string(NameOf(i.cmd)) + (i.lit ? "*" : "") + (i.grey ? "~" : "") + (i.cmd == m_held && m_inside ? "!" : "") + (i.cmd == m_hover || i.hot ? "?" : "") + i.label + " " + i.number + "\n";
	};
	for (const Place &p : m_layout.left) add(look[0], p.item);
	for (const RowPlace &p : m_layout.rows) add(look[2], p.item);
	if (m_state.page) for (const std::string &t : PageWords()) look[2] += t + "\n";
	if (m_state.page) look[2] += std::to_string((int)(m_now.share * 1000));
	if (m_layout.plate) look[0] += m_state.title + "\n" + m_note + "\n" + m_state.foot;
	for (const Place &p : m_layout.right) add(look[1], p.item);
	bool changed = false;
	for (int i = 0; i < 3; i++)
		if (look[i] != m_look[i]) {
			m_look[i] = look[i];
			m_rev[i]++;
			changed = true;
		}
	return changed;
}

const Picture &Housing::ButtonPicture(const Item &i, int w, int h, bool down, bool hover, bool ends)
{
	const int state = (down || i.lit ? 1 : 0) + ((hover || i.hot) && !i.grey ? 2 : 0);
	Picture &p = m_buttons[{!i.word.empty() ? (ends ? -1001 : -1002) : i.face ? i.face : -1 - (int)i.sign, state, w, h, i.grey, i.mirror}];
	if (!p.Empty()) return p;
	if (!i.word.empty()) p = m_art.Bar(state, w, h, i.grey, ends);
	else if (i.face) p = m_art.Face(i.face, state, w, h, i.grey, i.mirror);
	else {
		p = m_art.Button(std::min(w, h), i.sign, down ? Look::Pressed : i.lit ? Look::Lit : Look::Normal);
		if (i.grey)
			for (size_t k = 3; k < p.px.size(); k += 4) p.px[k] /= 2;
	}
	return p;
}

std::vector<std::string> Housing::NoteLines(const std::string &t, double width, double &size, double &step)
{
	std::vector<std::string> v;
	for (size = kNoteMost;; size -= .5) {                        // (a long one in a narrow plate: smaller letters rather than a line that is cut off)
		step = size * 1.24;
		v = Art::Wrap(t, size * 4, width * 4);
		if (step * (double)v.size() <= kNoteHigh || size <= 12) break;
	}
	if (step * (double)v.size() > kNoteHigh) { v.resize((size_t)(kNoteHigh / step)); v.back() += " ..."; }
	return v;
}

Picture Housing::Wood(int kind, bool left, int w, int h, bool plate, int rails, double post)
{
	if (m_woodDir.empty()) return m_art.Panel(left, m_units, w, h, plate, rails, post);
	namespace fs = std::filesystem;
	std::ostringstream k;
	k << "pb-wood 1 " << m_woodStamp << ' ' << (m_art.SharpShown() ? m_art.Sharp()->Bytes() : 0) << ' ' << w << ' ' << h << ' ' << plate << ' ' << rails << ' ' << std::setprecision(17) << m_units << ' ' << post << '\n';
	const std::string key = k.str();
	const fs::path file = fs::u8path(m_woodDir) / ("wood" + std::to_string(kind) + "_" + std::to_string(w) + "x" + std::to_string(h) + ".bin");   // (a phone gives its window two or three sizes while it starts)
	const auto sum = [](const uint32_t *p, size_t n) { uint64_t s = 1469598103934665603u; while (n--) s = (s ^ *p++) * 1099511628211u; return s; };
	Picture o;
	o.Create(w, h);
	const size_t bytes = o.px.size() * sizeof(o.px[0]);
	uint64_t s = 0;
	if (std::ifstream f(file, std::ios::binary); f) {
		std::string head(key.size(), 0);
		if (f.read(&head[0], (std::streamsize)head.size()) && head == key && f.read((char *)o.px.data(), (std::streamsize)bytes) && f.read((char *)&s, sizeof s)
			&& s == sum((const uint32_t *)o.px.data(), bytes / 4)) {
			m_woodRead++;
			return o;
		}
	}
	o = m_art.Panel(left, m_units, w, h, plate, rails, post);
	if (o.w != w || o.h != h || o.px.size() * sizeof(o.px[0]) != bytes) return o;
	std::error_code ec;
	fs::create_directories(fs::u8path(m_woodDir), ec);
	std::vector<fs::path> all;                                 // (a window drawn larger and smaller leaves many: from 40 on they are made anew)
	for (fs::directory_iterator i(fs::u8path(m_woodDir), ec), end; !ec && i != end; i.increment(ec))
		if (i->path().filename().u8string().rfind("wood", 0) == 0 && i->path().extension() == ".bin") all.push_back(i->path());
	if (all.size() >= 40) for (const fs::path &p : all) fs::remove(p, ec);
	std::ofstream f(file, std::ios::binary | std::ios::trunc);
	s = sum((const uint32_t *)o.px.data(), bytes / 4);
	f.write(key.data(), (std::streamsize)key.size());
	f.write((const char *)o.px.data(), (std::streamsize)bytes);
	f.write((const char *)&s, sizeof s);
	return o;
}

bool Housing::Ahead()
{
	for (int rails : {1, 2})
		for (bool left : {true, false}) {
			const Box b = Side(left);
			if (b.w < 1 || b.h < 1 || (left && !m_layout.plate)) continue;
			Picture &p = m_panel[(left ? 1 : 2) + 4 * rails + 16 * (int)(kPost * 8)];
			if (!p.Empty()) continue;
			p = Wood((left ? 1 : 2) + 4 * rails + 16 * (int)(kPost * 8), left, b.w, b.h, left, rails, kPost);
			return !p.Empty();
		}
	return false;
}

Picture Housing::Paint(bool left)
{
	const Box b = Side(left);
	if (b.w < 1 || b.h < 1) return Picture();
	const bool plate = left && m_layout.plate;
	const double post = left ? kPost : m_layout.post;
	Picture &base = m_panel[(left ? 0 : 2) + (plate ? 1 : 0) + 4 * m_state.rails + 16 * (int)(post * 8)];
	if (base.Empty()) base = Wood((left ? 0 : 2) + (plate ? 1 : 0) + 4 * m_state.rails + 16 * (int)(post * 8), left, b.w, b.h, plate, m_state.rails, post);
	Picture o = base;
	const double s = m_s;
	const uint32_t copper = 0xe29854, pale = 0xd6b08a, bright = 0xf0be6e;
	if (plate) {
		const double cx = (kPost + (m_units - kPost) / 2) * s, w = Art::PlateWidth(m_units) - 24;
		auto line = [&](const std::string &t, double y, double size, uint32_t c) {
			double k = Art::TextWidth(t, size * s);
			if (k > w * s) size *= w * s / k;
			Art::TextCentred(o, cx, y * s, t, size * s, c);
		};
		{
			if (!m_state.title.empty()) line(m_state.title, kPlateTop + 18, 20, copper);
			double size, step;
			const std::vector<std::string> v = NoteLines(m_note, w, size, step);
			double y = kPlateTop + 110 - step * ((double)v.size() - 1) / 2;
			for (const std::string &t : v) { line(t, y, size, pale); y += step; }
			if (!m_state.foot.empty()) line(m_state.foot, kPlateTop + 206, 22, bright);
		}
	}
	const std::vector<Place> &places = left ? m_layout.left : m_layout.right;
	for (const Place &p : places) {
		const Item &i = p.item;
		const bool down = i.cmd == m_held && m_inside;
		const Picture &b2 = ButtonPicture(i, (int)(i.pw * p.k * s + .5), (int)(i.ph * p.k * s + .5), down, i.cmd == m_hover, p.ends);
		if (!i.word.empty()) {                                  // (below the plate there is more room for its shadow than above it)
			const int pad = (b2.w - (int)(i.pw * p.k * s + .5)) / 2;
			o.Blend(b2, (int)std::floor((p.x - p.w / 2) * s + .5) - pad, (int)std::floor((p.y - p.h / 2) * s + .5) - pad);
		} else
		o.Blend(b2, (int)std::floor(p.PicX() * s - b2.w / 2.0 + .5), (int)std::floor(p.PicY() * s - b2.h / 2.0 + .5));
		if (!p.lines.empty()) {                                  // E3: the middle of the capitals in the middle of the plate, with two lines that of the pair
			const double size = p.letters * s, push = down ? 1.6 * s : 0;
			for (size_t n = 0; n < p.lines.size(); n++) {
				const std::string &t = p.lines[n];
				const double line = p.WordBase(n) * s + push, x = p.WordX() * s + push - Art::TextWidth(t, size) / 2;
				if (!i.grey) Art::Text(o, x + .8 * s, line + .8 * s, t, size, 0xffd096, false);   // (dark, a light edge at the lower right, as the game's buttons have it)
				Art::Text(o, x, line, t, size, i.grey ? kWordGrey : kWordInk, false);
			}
		}
		if (!i.number.empty()) {                                // as CButton::Draw 0x501310 writes it: dark, a light edge at the lower right
			const double k = p.k * s, size = 12 * k, x = p.PicX() * s + (i.nx - i.px - i.pw / 2) * k - Art::TextWidth(i.number, size) / 2, y = p.PicY() * s + (i.ny - i.py - i.ph / 2) * k;
			if (!i.grey) Art::Text(o, x + k, y + k, i.number, size, 0xf8b064, false);
			Art::Text(o, x, y, i.number, size, 0x3f0f00, false);
		}
	}
	for (const Place &p : places) {
		if (p.item.label.empty() || !(m_labels || p.item.cmd == m_hover || p.item.cmd == m_held)) continue;
		double w = 0, size = 0;
		const double y = p.Name(w, size) * s;
		const uint32_t c = p.item.grey ? 0xa06a40 : copper;
		Art::TextCentred(o, p.x * s, y, p.item.label, size * s, c);
	}
	return o;
}

Housing::Box Housing::MenuPlace() const
{
	Box b;
	b.x = m_frame.x + (int)(kMenuX * m_s + .5);
	b.y = m_frame.y + (int)(kMenuY * m_s + .5);
	b.w = (int)(kMenuW * m_s + .5);
	b.h = (int)(kMenuH * m_s + .5);
	return b;
}

Picture Housing::PaintMenu()
{
	const Box b = MenuPlace();
	if (!MenuOpen() || b.w < 1 || b.h < 1) return Picture();
	if (m_menuBox.w != b.w || m_menuBox.h != b.h) m_menuBox = m_art.MenuBox(b.w, b.h);
	Picture o = m_menuBox;
	const double s = m_s;
	Item sign(Cmd::Menu, Sign::Menu);                           // the round field at the top: the button's own sign
	sign.face = 0x36;
	const int d = (int)(48 * s + .5);
	const Picture disc = m_art.HasFaces(0x36) ? m_art.Face(0x36, 0, d, d, false, false) : m_art.Button(d, Sign::Menu, Look::Normal);
	o.Blend(disc, (int)(241 * s - disc.w / 2.0 + .5), (int)(48 * s - disc.h / 2.0 + .5));
	if (m_state.page) PaintPage(o);
	for (const RowPlace &r : m_layout.rows) {
		const bool down = r.item.cmd == m_held && m_inside, lit = r.item.cmd == m_hover || r.item.lit;
		const double cx = ((r.x0 + r.x1) / 2 - kMenuX) * s, cy = ((r.y0 + r.y1) / 2 - kMenuY) * s, W = (r.x1 - r.x0) * s, H = (r.y1 - r.y0) * s, push = down ? 1.6 * s : 0;
		if (m_art.HasFaces(Art::kPlateKey)) {
			const Picture p = m_art.Bar((down ? 1 : 0) + (lit ? 2 : 0), (int)(W + .5), (int)(H + .5), r.item.grey, true);
			o.Blend(p, (int)(cx - p.w / 2.0 + .5), (int)(cy - p.h / 2.0 + .5));
		} else {
			Picture bar;
			bar.Create((int)W, (int)H, down ? 0xb06828ff : lit ? 0xf4b058ff : 0xdc8c3cff);
			o.Blend(bar, (int)(cx - W / 2), (int)(cy - H / 2));
		}
		const double size = r.letters * s;
		Art::TextCentred(o, cx - 2 * s + push + .8 * s, cy - 1.5 * s + push + .8 * s, r.item.label, size, r.item.grey ? 0x9a7a60 : 0xffd096, false);   // (dark, a light edge at the lower right, as the game's buttons have it)
		Art::TextCentred(o, cx - 2 * s + push, cy - 1.5 * s + push, r.item.label, size, r.item.grey ? 0x4a3020 : 0x3f0f00, false);
	}
	return o;
}

Cmd Housing::HitTest(double x, double y, bool finger) const
{
	const double fx = (x - m_frame.x) / m_s, fy = (y - m_frame.y) / m_s;
	for (const RowPlace &r : m_layout.rows)
		if (fx >= r.x0 && fx < r.x1 && fy >= (finger ? r.finger0 : r.y0) && fy < (finger ? r.finger1 : r.y1)) return r.item.cmd;
	for (int side = 0; side < 2; side++) {
		const Box &b = side ? m_right : m_left;
		if (b.w < 1 || x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h) continue;
		const double ux = (x - b.x) / m_s, uy = (y - b.y) / m_s;
		if (MenuOpen()) break;
		for (const Place &p : side ? m_layout.right : m_layout.left)
			if (std::fabs(ux - p.x) <= (finger ? p.fingerW : p.HitW()) / 2 && std::fabs(uy - p.y) <= (finger ? p.fingerH : p.HitH()) / 2) return p.item.cmd;
	}
	return Cmd::None;
}

bool Housing::Centre(Cmd c, double &x, double &y) const
{
	for (int side = 0; side < 2; side++)
		for (const Place &p : side ? m_layout.right : m_layout.left)
			if (p.item.cmd == c) {
				x = (side ? m_right : m_left).x + p.x * m_s;
				y = (side ? m_right : m_left).y + p.y * m_s;
				return true;
			}
	for (const RowPlace &r : m_layout.rows)
		if (r.item.cmd == c) {
			x = m_frame.x + (r.x0 + r.x1) / 2 * m_s;
			y = m_frame.y + (r.y0 + r.y1) / 2 * m_s;
			return true;
		}
	return false;
}

// a button works as the game's own buttons do: it acts when it is let go, and only when the pointer is still on it
bool Housing::PointerDown(double x, double y, bool finger)
{
	if (m_down) return true;
	m_finger = finger;
	const bool menu = MenuOpen();
	if (!menu && x >= m_frame.x && x < m_frame.x + m_frame.w && y >= m_frame.y && y < m_frame.y + m_frame.h) return false;
	if (MoviePlaying()) return false;                          // a click anywhere ends the movie
	m_down = true;                                            // wood, plate and the black rest: the housing's, without effect
	Update();
	m_held = HitTest(x, y, m_finger);
	Tell(m_held);
	if (!CanPress(m_held)) m_held = Cmd::None;
	m_inside = m_held != Cmd::None;
	const Box b = MenuPlace();
	if (menu && MenuOpen() && m_steps.empty() && (x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h)) {   // beside the box: the menu closes, as the game's does
		m_steps.push_back(Step{Step::KeyDown, 0, 0, pbwin::VK_ESCAPE});
		m_steps.push_back(Step{Step::KeyUp, 0, 0, pbwin::VK_ESCAPE});
	}
	return true;
}

// the note plate says what a button does, also a grey one
void Housing::Tell(Cmd c)
{
	if (c == Cmd::None || m_state.box) return;
	for (const auto *v : {&m_layout.left, &m_layout.right})
		for (const Place &p : *v)
			if (p.item.cmd == c && !p.item.hint.empty()) m_note = p.item.hint;
}

bool Housing::CanPress(Cmd c) const
{
	for (const RowPlace &r : m_layout.rows)
		if (r.item.cmd == c) return !r.item.grey;
	for (const auto *v : {&m_layout.left, &m_layout.right})
		for (const Place &p : *v)
			if (p.item.cmd == c) return !p.item.grey && !m_state.box;
	return false;
}

void Housing::Hover(double x, double y)
{
	if (m_down) return;
	Cmd c = HitTest(x, y);
	if (c != m_over) Tell(c);                                  // (the text once, when the mouse comes)
	m_over = c;
	m_hover = CanPress(c) ? c : Cmd::None;
}

bool Housing::PointerMove(double x, double y)
{
	if (!m_down) return false;
	if (m_held != Cmd::None) m_inside = HitTest(x, y, m_finger) == m_held;
	return true;
}

bool Housing::PointerUp(double x, double y)
{
	if (!m_down) return false;
	Update();                                                   // what the game allows NOW counts
	const Cmd c = m_held;
	const bool on = c != Cmd::None && HitTest(x, y, m_finger) == c;
	PointerCancel();
	if (on) Fire(c);
	return true;
}

bool Housing::PressTurn(double x, double y)
{
	Update();
	const Cmd c = HitTest(x, y, true);                          // (only a finger turns so)
	if (c != Cmd::Rotate && c != Cmd::RotateBack && c != Cmd::Flip) return false;
	if (CanPress(c)) Fire(c);
	return true;
}

void Housing::PointerCancel()
{
	m_down = m_inside = false;
	m_held = Cmd::None;
}

void Housing::SetHd(bool on)
{
	if (on == m_art.SharpShown()) return;
	m_art.ShowSharp(on);
	m_panel.clear();                                            // (all that was drawn from the other pictures)
	m_buttons.clear();
	m_menuBox = Picture();
}

void Housing::Fire(Cmd c)
{
	if (c == Cmd::Magnifier) {                                 // the housing's own: the game hears nothing of it
		m_magnifier = !m_magnifier;
		return;
	}
	if (c == Cmd::Labels) { m_labels = !m_labels; return; }   // the menu stays open and shows it
	if (c == Cmd::Hd) { SetHd(!HdOn()); return; }
	if (c == Cmd::HdWork) { m_page = true; return; }           // (its box stands where the menu was; a press beside it closes both)
	if (c == Cmd::HdClose) { m_page = false; return; }
	if (c == Cmd::HdGui || c == Cmd::HdAll || c == Cmd::HdStart) { if (m_work) m_work->Start(c == Cmd::HdStart ? m_now.gui : c == Cmd::HdGui); return; }
	if (c == Cmd::HdStop) { if (m_work) m_work->Stop(); return; }
	if (c == Cmd::HdPack) {                                    // the menu closes as with a press beside it, then the pages come
		if (!m_steps.empty()) return;
		m_packAsked = true;
		m_steps.push_back(Step{Step::KeyDown, 0, 0, pbwin::VK_ESCAPE});
		m_steps.push_back(Step{Step::KeyUp, 0, 0, pbwin::VK_ESCAPE});
		return;
	}
	if (!m_steps.empty()) return;                              // the last press is still on its way
	for (const Step &s : StepsOf(c)) m_steps.push_back(s);
}

bool Housing::Magnifies() const
{
	if (m_viewer) return !m_state.box && !m_state.movie && AimsFirst();
	if (!m_magnifier || m_state.box || m_state.movie) return false;
	for (const Item &i : m_state.nav)
		if (i.cmd == Cmd::Magnifier) return true;
	return false;
}

Housing::Box Housing::Loupe() const
{
	double x0 = 4, x1 = m_units - 4, y0 = 44, y1 = 190;
	if (m_layout.plate) {
		const double cx = kPost + (m_units - kPost) / 2, w = Art::PlateWidth(m_units) - 20;
		x0 = cx - w / 2;
		x1 = cx + w / 2;
		y0 = kPlateTop + 7;
		y1 = y0 + 234;
	}
	Box b;
	b.x = m_left.x + (int)(x0 * m_s);
	b.y = m_left.y + (int)(y0 * m_s);
	b.w = std::max(0, std::min(m_left.w, (int)(x1 * m_s)) - (int)(x0 * m_s));
	b.h = (int)(y1 * m_s) - (int)(y0 * m_s);
	b.w -= b.w > 0 && b.w % 2 == 0;                            // (odd: one pixel is the middle)
	b.h -= b.h > 0 && b.h % 2 == 0;
	return b;
}

bool Housing::NextStep(Step &s)
{
	if (m_steps.empty()) return false;
	s = m_steps.front();
	m_steps.pop_front();
	return true;
}

void Housing::Send(const Step &s)
{
	using namespace pbwin;
	switch (s.kind) {
	case Step::Move: InputMouseMove(s.x, s.y); break;
	case Step::Down: InputMouseButton(0, true, s.x, s.y); break;
	case Step::Up: InputMouseButton(0, false, s.x, s.y); break;
	case Step::Park: InputNeutralMove(s.x, s.y); break;
	case Step::KeyDown: InputKey(s.vk, 0, true, false); break;
	case Step::KeyUp: InputKey(s.vk, 0, false, false); break;
	case Step::TakeBack: TakeBack(); break;
	}
}

bool Housing::Pump()
{
	if (m_steps.empty() || pbwin::InputPending()) return false;   // (Ctrl is read as it is at that moment: it must not be up again yet)
	Step s;
	NextStep(s);
	Send(s);
	return true;
}

} // namespace housing
} // namespace pb
