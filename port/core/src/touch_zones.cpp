// touch_zones.cpp -- ZON1: larger places to press for a finger in the WIDE view. See pb/touch_zones.h.
#include "pb/touch_zones.h"

#include "pb/puzzle.h"
#include "pb/story.h"

#include <algorithm>
#include <cmath>

namespace pb {
namespace zones {

using namespace pbwin;
using housing::Cover;

int g_plant = kNone;

namespace {

struct Front { HWND w = nullptr; CScreen *s = nullptr; POINT o{0, 0}; bool box = false; };   // the window in front, and where its picture begins in the frame

bool FrontOf(CScrDialog *d, Front &f)
{
	f.box = d != nullptr;
	f.w = d ? d->m_hWnd : FW().mainWnd;
	f.s = d ? FW().Scr(d->m_screenId) : FW().Current();
	if (!f.w || !f.s) return false;
	f.o = POINT{0, 0};
	ClientToScreen(f.w, &f.o);
	return true;
}

// false: nothing has a zone now
bool InFront(Front &f)
{
	ScreenFramework &g = FW();
	if (!g.mainWnd || g.current < 0 || housing::MoviePlaying()) return false;
	CScrDialog *d = g.modal.empty() ? nullptr : g.modal.back();
	if (!g.modal.empty() && (!d || (d->m_screenId == -1 && g_plant != kMenuToo))) return false;
	if (d && d->m_screenId == -1) d = nullptr;                 // (the planted error)
	if (!d && g_plant != kPuzzleToo && (PG().puzzle || dynamic_cast<CPuzzleScreen *>(g.Current()))) return false;   // the playing field is not touched
	return FrontOf(d, f);
}

bool Covered(const Front &f, const std::vector<Cover> &covers, unsigned id)
{
	if (f.box || g_plant == kCovered || g_plant == kPuzzleToo) return false;
	return std::any_of(covers.begin(), covers.end(), [id](const Cover &c) { return !c.caption && c.id == id; });
}

// the object the game gives a press at P (of the window), as CScreen::HandleMsg looks for it: the hidden ones too
CScreenObject *TopAt(const Front &f, const POINT &p)
{
	for (size_t i = f.s->m_vec0c.size(); i-- > 0;) {
		CScreenObject *o = FW().Obj(f.s->m_vec0c[i]);
		if (o && o->HitTest(p)) return o;
	}
	return nullptr;
}

int PartAt(CScreenObject *o, const POINT &p)
{
	if (auto *l = dynamic_cast<CListBox *>(o)) return l->HitTestPart(p);
	if (auto *m = dynamic_cast<CScrMediaView *>(o)) return m->m_hasBar ? m->HitTestScrollBar(p) : -1;
	return Thing::kWhole;
}

bool Harms(const CButton *b) { return (b->m_def.cmd == 10 && b->m_def.arg == 0x2c0) || (b->m_def.cmd == 15 && b->m_def.arg == IDYES); }

int W(const RECT &r) { return (int)(r.right - r.left); }
int H(const RECT &r) { return (int)(r.bottom - r.top); }

// every part of O that can be pressed, in pixels of its window
void PartsOf(CScreenObject *o, std::vector<Thing> &out)
{
	Thing t;
	t.id = (unsigned)o->Id();
	auto add = [&](const char *kind, const RECT &r, int part) {
		if (W(r) < 1 || H(r) < 1) return;
		t.kind = kind;
		t.at = r;
		t.part = part;
		out.push_back(t);
	};
	auto bar = [&](const char *kind, const RECT &r, const RECT &above, const RECT &thumb, const RECT &below, int w = 0x17, int h = 0x17) {
		add(kind, RECT{r.right - w, r.top, r.right, r.top + h}, -2);
		add(kind, RECT{r.right - w, r.bottom - h, r.right, r.bottom}, -3);
		add(kind, thumb, -4);
		add(kind, above, -5);
		add(kind, below, -6);
	};
	const RECT r = *o->GetRect();
	if (auto *b = dynamic_cast<CButton *>(o)) {
		if (b->f2dd && g_plant != kDisabled) return;
		t.harm = Harms(b);
		add("button", r, Thing::kWhole);
	} else if (auto *p = dynamic_cast<CBitmap *>(o)) {
		if (p->m_command) add("picture", r, Thing::kWhole);
	} else if (dynamic_cast<CHotSpot *>(o)) add("zone", r, Thing::kWhole);
	else if (dynamic_cast<CEditBox *>(o)) add("edit", r, Thing::kWhole);
	else if (auto *e = dynamic_cast<CStoryElement *>(o)) { if (e->f80) add("story", r, Thing::kWhole); }
	else if (auto *l = dynamic_cast<CListBox *>(o)) {          // the rows as HitTestPart 0x5052f0 finds them
		int y = (int)l->m_rcInner.top;
		for (auto i = l->m_items.find(l->m_top); i != l->m_items.end() && y < l->m_rcInner.bottom && (l->m_partial || i->second.h + y <= l->m_rcInner.bottom); ++i) {
			if (i->second.h < 1) break;
			add("list", RECT{l->m_rcInner.left, y, l->m_rcInner.right, std::min(y + i->second.h, (int)l->m_rcInner.bottom)}, (int)i->first);
			y += i->second.h;
		}
		const int rows = l->m_rowHeight ? H(l->m_rcInner) / l->m_rowHeight : 0;
		if (l->m_hasBar && (size_t)rows < l->m_items.size()) bar("list", l->m_rc, l->m_rcAbove, l->m_rcThumb, l->m_rcBelow, l->m_barW, l->m_barH);   // (else there is nothing to scroll)
	} else if (auto *m = dynamic_cast<CScrMediaView *>(o)) {
		if (m->m_hasBar) bar("help", m->m_rc, m->m_rcAbove, m->m_rcThumb, m->m_rcBelow, m->m_barW, m->m_barH);
	}
}

// one direction of a zone: kWant round the middle of LO .. HI; UP and DOWN: how far it may go because of what stands there. What one side lacks the other
// side gets, but not for what throws away
void Stretch(int lo, int hi, double up, double down, bool harm, LONG &a, LONG &b)
{
	const int want = g_plant == kNarrow ? 40 : g_plant == kWide ? kWant + 12 : kWant;
	const double mid = (lo + hi) / 2.0, half = want / 2.0;
	double x = std::min((double)lo, mid - half), y = std::max((double)hi, mid + half);
	const double lackUp = std::max(0.0, up - x), lackDown = std::max(0.0, y - down);
	if (!harm) { x -= lackDown; y += lackUp; }
	a = (LONG)std::floor(std::max(x, up));
	b = (LONG)std::ceil(std::min(y, down));
}

void Zone(std::vector<Thing> &v)
{
	constexpr double kBeyond = 64;                             // (beside the picture there may be bare wood; above and below it nothing)
	std::vector<Thing> old;                                    // the second time: what a neighbour did not need is there for this one
	for (int again = 0; again < 2; again++, old = v)
	for (size_t k = 0; k < v.size(); k++) {
		Thing &t = v[k];
		double l = -kBeyond, r = 800 + kBeyond, u = 0, d = 600;
		// where T has to stop because of Q: halfway between them; what is harmless may go as far as the edge of what throws away
		auto stop = [&](const Thing &q, LONG mine, LONG its, LONG RECT::*edge) {
			if (q.harm && !t.harm) return (double)its;
			const double half = (mine + its) / 2.0;
			if (!again) return half;
			const LONG e = q.zone.*edge;
			return its < mine ? std::min(half, (double)std::max(e, its)) : std::max(half, (double)std::min(e, its));
		};
		const std::vector<Thing> &others = again ? old : v;
		for (size_t j = 0; j < v.size(); j++) {
			const Thing &q = others[j];
			if (j == k) continue;
			// only what stands across at least half of its side: with cities that stand askew the nearer one wins anyway
			const int over = (int)(std::min(t.at.right, q.at.right) - std::max(t.at.left, q.at.left)), beside = (int)(std::min(t.at.bottom, q.at.bottom) - std::max(t.at.top, q.at.top));
			auto small = [](const RECT &r) { return W(r) < 24 && H(r) < 24; };
			const bool any = q.id == t.id || (small(t.at) && small(q.at));   // (the rows beside a bar are one; cities that stand nearly one above the other)
			if (2 * over >= W(t.at) || (over > 0 && any)) {
				if (q.at.bottom <= t.at.top) u = std::max(u, stop(q, t.at.top, q.at.bottom, &RECT::bottom));
				if (q.at.top >= t.at.bottom) d = std::min(d, stop(q, t.at.bottom, q.at.top, &RECT::top));
			}
			if (2 * beside >= H(t.at) || (beside > 0 && any)) {
				if (q.at.right <= t.at.left) l = std::max(l, stop(q, t.at.left, q.at.right, &RECT::right));
				if (q.at.left >= t.at.right) r = std::min(r, stop(q, t.at.right, q.at.left, &RECT::left));
			}
		}
		Stretch((int)t.at.left, (int)t.at.right, l, r, t.harm, t.zone.left, t.zone.right);
		Stretch((int)t.at.top, (int)t.at.bottom, u, d, t.harm, t.zone.top, t.zone.bottom);
	}
}

void ThingsOf(const Front &f, const std::vector<Cover> &covers, std::vector<Thing> &out)
{
	std::vector<Thing> v;
	for (unsigned id : f.s->m_vec0c) {
		CScreenObject *o = FW().Obj(id);
		if (o && o->m_bShown && !Covered(f, covers, id)) PartsOf(o, v);
	}
	for (Thing &t : v) {                                       // what lies under something else is not there (the picture of a city under its map, a button under a text)
		bool seen = false;
		for (int i = 0; i < 25 && !seen; i++) {                  // (five by five places on it, the middle too)
			CScreenObject *o = TopAt(f, POINT{t.at.left + W(t.at) * (i % 5 * 2 + 1) / 10, t.at.top + H(t.at) * (i / 5 * 2 + 1) / 10});
			seen = o && (unsigned)o->Id() == t.id;
		}
		if (!seen) continue;
		OffsetRect(&t.at, f.o.x, f.o.y);
		out.push_back(t);
	}
}

double Away(const RECT &r, double x, double y)
{
	const double dx = std::max(0.0, std::max(r.left - x, x - (r.right - 1))), dy = std::max(0.0, std::max(r.top - y, y - (r.bottom - 1)));
	return dx * dx + dy * dy;
}
double FromMiddle(const RECT &r, double x, double y)
{
	const double dx = x - (r.left + r.right - 1) / 2.0, dy = y - (r.top + r.bottom - 1) / 2.0;
	return dx * dx + dy * dy;
}

} // namespace

void Things(const std::vector<Cover> &covers, std::vector<Thing> &out)
{
	out.clear();
	Front f;
	if (g_plant == kNoZones || !InFront(f)) return;
	ThingsOf(f, covers, out);
	if (g_plant == kUnderBox && f.box) {
		Front under;
		if (FrontOf(nullptr, under)) ThingsOf(under, covers, out);
	}
	Zone(out);
}

bool Under(const std::vector<Thing> &v, const std::vector<Cover> &covers, int x, int y, Thing &t, bool &dead)
{
	dead = false;
	Front f;
	if (!InFront(f)) return false;
	const POINT p{x - f.o.x, y - f.o.y};
	CScreenObject *o = TopAt(f, p);
	if (!o || !o->m_bShown || Covered(f, covers, (unsigned)o->Id())) return false;
	const int part = PartAt(o, p);
	for (const Thing &q : v)
		if (q.id == (unsigned)o->Id() && q.part == part) { t = q; return true; }
	auto *b = dynamic_cast<CButton *>(o);
	dead = b && b->f2dd;
	return false;
}

POINT Inside(const Thing &t, double x, double y)
{
	// a pixel from its edge where it is large enough
	auto fit = [](double v, int lo, int hi) { const int e = hi - lo > 6 ? 1 : 0; return std::min(std::max((int)std::floor(v + .5), lo + e), hi - 1 - e); };
	POINT p{fit(x, (int)t.at.left, (int)t.at.right), fit(y, (int)t.at.top, (int)t.at.bottom)};
	Front f;
	if (!InFront(f)) return p;
	const POINT a = p, m{(t.at.left + t.at.right) / 2, (t.at.top + t.at.bottom) / 2};
	for (int i = 0; i <= 32; i++) {                            // (a round button: towards its middle until it is met)
		p = POINT{a.x + (m.x - a.x) * i / 32, a.y + (m.y - a.y) * i / 32};
		const POINT q{p.x - f.o.x, p.y - f.o.y};
		CScreenObject *o = TopAt(f, q);
		if (o && (unsigned)o->Id() == t.id && PartAt(o, q) == t.part) return p;
	}
	return m;
}

bool Pick(const std::vector<Cover> &covers, double x, double y, Thing &t, POINT &to)
{
	std::vector<Thing> v;
	Things(covers, v);
	if (v.empty()) return false;
	bool dead = false;
	Thing at;
	if (Under(v, covers, (int)std::floor(x), (int)std::floor(y), at, dead) || dead) return false;
	const Thing *best = nullptr;
	double away = 0, mid = 0;
	for (const Thing &q : v) {
		if (x < q.zone.left || y < q.zone.top || x >= q.zone.right || y >= q.zone.bottom) continue;
		const double a = Away(q.at, std::floor(x), std::floor(y)), m = FromMiddle(q.at, x, y);
		if (best) {
			if (g_plant == kFirst) continue;
			if (best->harm != q.harm && g_plant != kHarmWins) { if (q.harm) continue; }
			else if (a > away || (a == away && m >= mid)) continue;
		}
		best = &q;
		away = a;
		mid = m;
	}
	if (!best) return false;
	t = *best;
	to = Inside(t, x, y);
	return true;
}

bool ScrollsAt(const std::vector<Cover> &covers, int x, int y, const Thing *at, HWND &w, unsigned &id)
{
	Front f;
	if (!InFront(f)) return false;
	const POINT p{x - f.o.x, y - f.o.y};
	CScreenObject *o = at ? FW().Obj(at->id) : TopAt(f, p);
	if (!o || !o->m_bShown || Covered(f, covers, (unsigned)o->Id())) return false;
	if ((at ? at->part : PartAt(o, p)) < -1 && g_plant != kBarSwipes) return false;     // (the bar, or something whole)
	if (auto *l = dynamic_cast<CListBox *>(o)) { if (l->m_items.empty()) return false; }
	else if (auto *m = dynamic_cast<CScrMediaView *>(o)) { if (!m->m_hasBar) return false; }
	else return false;
	w = f.w;
	id = (unsigned)o->Id();
	return true;
}

bool InFrontNow(HWND w, unsigned id)
{
	Front f;
	return InFront(f) && f.w == w && std::find(f.s->m_vec0c.begin(), f.s->m_vec0c.end(), id) != f.s->m_vec0c.end();
}

void Hold::Follow(const std::vector<Cover> &covers, double x, double y, int &fx, int &fy) const
{
	if (!on || g_plant == kNoHold) return;
	if (t.part == -4) {                                        // the thumb of a bar
		fx = std::min(std::max((int)std::floor(x) + dx, 0), 799);
		fy = std::min(std::max((int)std::floor(y) + dy, 0), 599);
		return;
	}
	if (x < t.zone.left - kLoose || y < t.zone.top - kLoose || x >= t.zone.right + kLoose || y >= t.zone.bottom + kLoose) return;
	std::vector<Thing> v;
	Things(covers, v);
	Thing other;
	bool dead = false;
	if ((Under(v, covers, (int)std::floor(x), (int)std::floor(y), other, dead) && !other.Is(t)) || dead) return;
	if (std::none_of(v.begin(), v.end(), [this](const Thing &q) { return q.Is(t); })) return;   // (it is gone, or something else is in front now)
	const POINT p = Inside(t, x, y);
	fx = (int)p.x;
	fy = (int)p.y;
}

// ---- the housing
namespace {
bool Throws(housing::Cmd c) { return housing::Leaves(c) || c == housing::Cmd::ClearAll || c == housing::Cmd::HdStop || c == housing::Cmd::Row0 || (int)c == (int)housing::Cmd::Row0 + 4; }   // (Main Screen, Exit)

void GrowSide(std::vector<housing::Place> &v, double units)
{
	for (housing::Place &p : v) {
		p.fingerW = std::max(p.HitW(), std::min((double)kWant, 2 * std::min(p.x, units - p.x)));
		p.fingerH = std::max(p.HitH(), std::min((double)kWant, 2 * std::min(p.y, 600 - p.y)));
	}
	// two that would overlap give back what they have got too much, first the one that throws away
	for (int round = 0; round < 4; round++)
		for (size_t i = 0; i < v.size(); i++)
			for (size_t j = 0; j < i; j++) {
				housing::Place &p = v[i], &q = v[j];
				const double dx = std::fabs(p.x - q.x), dy = std::fabs(p.y - q.y), ox = (p.fingerW + q.fingerW) / 2 - dx, oy = (p.fingerH + q.fingerH) / 2 - dy;
				if (ox <= 0 || oy <= 0) continue;
				// the direction in which they were clear of each other before
				const bool upright = dy - (p.HitH() + q.HitH()) / 2 > dx - (p.HitW() + q.HitW()) / 2;
				double &a = upright ? p.fingerH : p.fingerW, &b = upright ? q.fingerH : q.fingerW;
				const double a0 = upright ? p.HitH() : p.HitW(), b0 = upright ? q.HitH() : q.HitW();
				double much = 2 * (upright ? oy : ox);
				auto give = [&much](double &z, double least) { const double g = std::min(much, std::max(0.0, z - least)); z -= g; much -= g; };
				if (Throws(p.item.cmd) != Throws(q.item.cmd)) {
					if (Throws(p.item.cmd)) { give(a, a0); give(b, b0); }
					else { give(b, b0); give(a, a0); }
				} else {                                         // (else evenly: none keeps more than the other unless it was larger before)
					const double even = std::max(0.0, (a + b - much) / 2);
					give(a, std::max(a0, even));
					give(b, std::max(b0, even));
					give(a, a0);
					give(b, b0);
				}
			}
}
} // namespace

void Grow(housing::Layout &l, double units)
{
	for (auto *v : {&l.left, &l.right}) {
		if (g_plant != kNoGrow) GrowSide(*v, units);
		else for (housing::Place &p : *v) { p.fingerW = p.HitW(); p.fingerH = p.HitH(); }   // (as large as for the mouse)
	}
	// the rows of the menu and of its box stand close: the room between two of them is shared, the first and the last one reach further
	const double top = housing::kMenuY + 86, foot = housing::kMenuY + housing::kMenuH - 4;   // (never beside the box: a press there closes it)
	for (size_t i = 0; i < l.rows.size(); i++) {
		housing::RowPlace &r = l.rows[i];
		const bool harm = Throws(r.item.cmd);
		const double mid = (r.y0 + r.y1) / 2;
		double up = i ? (l.rows[i - 1].y1 + r.y0) / 2 : top, down = i + 1 < l.rows.size() ? (l.rows[i + 1].y0 + r.y1) / 2 : foot;
		if (i && harm != Throws(l.rows[i - 1].item.cmd)) up = harm ? r.y0 : l.rows[i - 1].y1;
		if (i + 1 < l.rows.size() && harm != Throws(l.rows[i + 1].item.cmd)) down = harm ? r.y1 : l.rows[i + 1].y0;
		double a = std::min(r.y0, mid - kWant / 2.0), b = std::max(r.y1, mid + kWant / 2.0);
		const double lackUp = std::max(0.0, up - a), lackDown = std::max(0.0, b - down);
		if (!harm) { a -= lackDown; b += lackUp; }
		r.finger0 = std::min(r.y0, std::max(a, up));
		r.finger1 = std::max(r.y1, std::min(b, down));
	}
}

} // namespace zones
} // namespace pb
