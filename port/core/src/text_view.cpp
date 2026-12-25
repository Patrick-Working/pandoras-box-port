// text_view.cpp -- TXT1: pb/text_view.h
#include "pb/text_view.h"
#include "pb/region.h"
#include "pb/step_cost.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace pb {
namespace cost { Parts now; }
namespace housing {

namespace {
constexpr int kPhases = 4;                   // places within a pixel a letter can start at
constexpr size_t kGlyphs = 4000;             // letters kept
bool Space(char c) { return c == 0x20 || c == 9 || c == 10 || c == 13; }
} // namespace

TextView::Fit TextView::FitOf(const Item &) { return Fit(); }

bool Middle::Holds(const Rect &r) const
{
	if (r.left < left || r.right > right) return false;
	for (const auto &q : rows) if (r.top >= q.first && r.bottom <= q.second) return true;
	return false;
}

Middle Middle::Less(int n) const
{
	Middle m = *this;
	m.left += n;
	m.right -= n;
	m.edge += n;
	m.rows.clear();
	for (const auto &q : rows) if (q.second - q.first > 2 * n && m.right > m.left) m.rows.push_back({q.first + n, q.second - n});
	return m;
}

std::vector<Rect> Middle::Beside(int w, int h) const
{
	std::vector<Rect> v;
	auto add = [&](int l, int t, int r, int b) { if (l < r && t < b) v.push_back(Rect{l, t, r, b}); };
	int y = 0;
	for (const auto &q : rows) {
		add(0, y, w, q.first);
		add(0, q.first, left - edge, q.second);
		add(left - edge, q.first, left, q.second);
		add(right, q.first, right + edge, q.second);
		add(right + edge, q.first, w, q.second);
		y = q.second;
	}
	add(0, y, w, h);
	return v;
}

Rect Middle::Out(const Rect &r, double kx, double ky, double ox, double oy, int w, int h)
{
	auto first = [](int at, double k, double o, int n) {         // (as Paint finds the pixel under a column)
		int x = std::max(0, (int)std::floor(at * k - o) - 2);
		while (x < n && (int)std::floor((x + .5 + o) / k) < at) x++;
		return x;
	};
	return Rect{first(r.left, kx, ox, w), first(r.top, ky, oy, h), first(r.right, kx, ox, w), first(r.bottom, ky, oy, h)};
}

bool TextView::SeenIn(const TextNote &n, const Rect &in, const uint16_t *px, ptrdiff_t stride, bool through, std::vector<uint8_t> &seen)
{
	seen.assign(n.seen.size(), 0);
	const int L = in.left, T = in.top, R = in.right, B = in.bottom;
	// a letter most of whose ink is gone is covered altogether: what is left of it is no more than pixels that happen to be alike
	const TextRun &r = *n.run;
	const size_t chars = r.text.size();
	bool any = false;
	for (size_t c = 0; c < chars; c++) {
		const int x0 = c ? std::max(L, n.x + r.pen[c]) : L, x1 = c + 1 < chars ? std::min(R, n.x + r.pen[c + 1]) : R;
		long ink = 0, left = 0;
		for (int y = T; y < B; y++)
			for (int x = x0; x < x1; x++) {
				const size_t i = n.At(x, y);
				if (!n.seen[i] && !through) continue;
				const bool there = (px[(ptrdiff_t)y * stride + x] & 0x7fff) == (n.with[i] & 0x7fff), of = n.with[i] != n.under[i];
				seen[i] = there || through;
				ink += of;
				left += of && seen[i];
			}
		if (!ink || left * 100 < ink * 35)                          // (none: at a field's edge only the row above it is to be seen)
			for (int y = T; y < B; y++)
				for (int x = x0; x < x1; x++) seen[n.At(x, y)] = 0;
		else any = any || left;
	}
	return any;
}

void TextView::Read(const std::vector<uint16_t> &shown, const std::vector<std::shared_ptr<const TextNotes>> &notes, const Middle &middle)
{
	m_plain = shown;
	Items now;
	std::vector<std::pair<const TextNote *, std::vector<uint8_t>>> all;
	for (const auto &t : notes) {
		if (!t) continue;
		for (const TextNote &n : t->list) {
			const Rect in{std::max(0, n.box.left), std::max(0, n.box.top), std::min(kW, n.box.right), std::min(kH, n.box.bottom)};
			if (RectEmpty(in) || middle.Holds(in)) continue;
			std::vector<uint8_t> seen;
			const bool any = SeenIn(n, in, shown.data(), kW, Plant == kThrough, seen);
			if (any) all.push_back({&n, std::move(seen)});
		}
	}
	// what lay under them: the last drawn first, so that the lowest one says it
	size_t count = 0;
	if (Plant != kDouble)
		for (size_t k = all.size(); k-- > 0;) {
			const TextNote &n = *all[k].first;
			if (Plant == kMissing && k % 4 == 3) continue;
			const int L = std::max(0, n.box.left), T = std::max(0, n.box.top), R = std::min(kW, n.box.right), B = std::min(kH, n.box.bottom);
			for (int y = T; y < B; y++)
				for (int x = L; x < R; x++) {
					const size_t i = n.At(x, y);
					if (all[k].second[i]) m_plain[(size_t)y * kW + (size_t)x] = (uint16_t)(n.under[i] & 0x7fff);
				}
		}
	for (auto &a : all) {
		auto i = std::make_shared<Item>();
		i->run = a.first->run;
		i->x = a.first->x;
		i->y = a.first->y;
		i->box = a.first->box;
		i->seen = std::move(a.second);
		if (Plant == kMissing && count++ % 4 == 3) continue;
		std::shared_ptr<const Item> use = i;
		for (const auto &o : m_items) if (o->Same(*i)) { use = o; break; }   // (the same as before: nothing to draw)
		now.push_back(use);
		if (Plant == kTwice && now.size() == 1) { auto t = std::make_shared<Item>(*i); t->x += 3; now.push_back(t); }
	}
	if (Plant == kStays && !m_items.empty()) return;
	m_items = std::move(now);
}

const TextView::Glyph &TextView::GlyphOf(const std::shared_ptr<font::Realized> &f, uint8_t ch, double sx, double sy, int phase)
{
	const Key k{f.get(), ch, std::lround(sx * 4096), std::lround(sy * 4096), phase};
	auto it = m_glyphs.find(k);
	if (it != m_glyphs.end()) return it->second;
	m_fonts.insert(f);
	Glyph &g = m_glyphs[k];
	g.any = f->SmoothOf(ch, sx, sy, (double)phase / kPhases, g.s);
	return g;
}

// the letters of a word stand at even distances between the places the game gave its first letter and the one after it: the widths are the game's
// (whole pixels, for a coarse screen), the letters' own rhythm is not lost
void TextView::Draw(Picture &px, const Eye &eye, const Item &i, const Rect &to, Rect *ink)
{
	const TextRun &r = *i.run;
	const Fit fit = FitOf(i);
	const double kx = eye.kx, ky = eye.ky, off = Plant == kAside ? 2 : 0;
	const int base = (int)std::floor((i.y + fit.dy + off) * ky - eye.oy + .5);
	const int cr = (int)RedOf(r.color), cg = (int)GreenOf(r.color), cb = (int)BlueOf(r.color);
	const int bw = i.box.right - i.box.left;
	const size_t n = r.text.size();
	for (size_t a = 0; a < n;) {
		if (Space(r.text[a])) { a++; continue; }
		size_t b = a;
		double own = 0;
		while (b < n && !Space(r.text[b])) own += r.font->NaturalAdvance((uint8_t)r.text[b++]);
		const double more = ((r.pen[b] - r.pen[a]) - own) / (double)(b - a);
		double pen = 0;
		const double start = r.pen[a];
		for (; a < b; a++) {
			const double x = (i.x + fit.dx + off + (start + pen) * fit.size) * kx - eye.ox;
			pen += r.font->NaturalAdvance((uint8_t)r.text[a]) + more;
			const double q = std::floor(x * kPhases + .5) / kPhases;
			const int ix = (int)std::floor(q), phase = (int)((q - ix) * kPhases + .5);
			const Glyph &g = GlyphOf(r.font, (uint8_t)r.text[a], kx * fit.size, ky * fit.size, phase);
			if (!g.any) continue;
			const int L = ix + g.s.left, T = base - g.s.top;
			if (ink && g.s.width > 0 && g.s.rows > 0) *ink = RectEmpty(*ink) ? Rect{L, T, L + g.s.width, T + g.s.rows} : Rect{std::min(ink->left, L), std::min(ink->top, T), std::max(ink->right, L + g.s.width), std::max(ink->bottom, T + g.s.rows)};
			const int x0 = std::max(L, (int)to.left), x1 = std::min(L + g.s.width, (int)to.right), y0 = std::max(T, (int)to.top), y1 = std::min(T + g.s.rows, (int)to.bottom);
			for (int y = y0; y < y1; y++) {
				const int fy = m_fy[(size_t)y];
				if (fy < i.box.top || fy >= i.box.bottom) continue;
				const uint8_t *seen = &i.seen[(size_t)(fy - i.box.top) * (size_t)bw];
				const uint8_t *l = &g.s.level[(size_t)(y - T) * (size_t)g.s.width];
				uint8_t *d = px.At(0, y);
				for (int X = x0; X < x1; X++) {
					const int v = l[X - L];
					if (!v) continue;
					const int fx = m_fx[(size_t)X];
					if (fx < i.box.left || fx >= i.box.right || !seen[fx - i.box.left]) continue;
					uint8_t *p = d + (size_t)X * 4;
					if (!p[3] || v == 255) { p[0] = (uint8_t)cr; p[1] = (uint8_t)cg; p[2] = (uint8_t)cb; p[3] = (uint8_t)std::max(v, (int)p[3]); continue; }
					const int under = p[3] * (255 - v) / 255, all = v + under;   // colour over a pixel with straight alpha
					p[0] = (uint8_t)((cr * v + p[0] * under + all / 2) / all);
					p[1] = (uint8_t)((cg * v + p[1] * under + all / 2) / all);
					p[2] = (uint8_t)((cb * v + p[2] * under + all / 2) / all);
					p[3] = (uint8_t)all;
				}
			}
		}
	}
}

void TextView::PaintLine(Picture &px, const Eye &eye, const Items &items, std::vector<Rect> &ink)
{
	if (m_glyphs.size() > kGlyphs) { m_glyphs.clear(); m_fonts.clear(); }
	m_fx.resize((size_t)eye.w);
	for (int x = 0; x < eye.w; x++) m_fx[(size_t)x] = (int)std::floor((x + .5 + eye.ox) / eye.kx);
	ink.assign(items.size(), Rect{});
	for (size_t i = 0; i < items.size(); i++) {
		m_fy.assign((size_t)eye.h, items[i]->y - 1);               // (all its rows are alike: see TextStrip::Try)
		Draw(px, eye, *items[i], Rect{0, 0, eye.w, eye.h}, &ink[i]);
	}
}

bool TextView::Paint(Canvas &c, const Eye &eye, Rect &changed)
{
	std::vector<Rect> parts;
	const bool any = Paint(c, eye, parts, Middle());
	changed = Rect{};
	for (const Rect &r : parts) changed = RectEmpty(changed) ? r : Rect{std::min(changed.left, r.left), std::min(changed.top, r.top), std::max(changed.right, r.right), std::max(changed.bottom, r.bottom)};
	return any;
}

bool TextView::Paint(Canvas &c, const Eye &eye, std::vector<Rect> &changed, const Middle &middle)
{
	changed.clear();
	if (eye.w < 1 || eye.h < 1 || eye.kx <= 0 || eye.ky <= 0) return false;
	const bool anew = c.px.w != eye.w || c.px.h != eye.h || !(c.eye == eye);
	if (!anew && c.drawn == m_items && c.middle == middle) return false;
	auto place = [&](const Item &i) {
		return RectIntersect(Rect{(int)std::floor(i.box.left * eye.kx - eye.ox), (int)std::floor(i.box.top * eye.ky - eye.oy), (int)std::ceil(i.box.right * eye.kx - eye.ox), (int)std::ceil(i.box.bottom * eye.ky - eye.oy)}, Rect{0, 0, eye.w, eye.h});
	};
	std::vector<Rect> todo;
	auto add = [&](Rect r) {
		if (RectEmpty(r)) return;
		for (size_t k = 0; k < todo.size();) {                      // (what touches is done at once)
			if (RectEmpty(RectIntersect(todo[k], r))) { k++; continue; }
			r = Rect{std::min(r.left, todo[k].left), std::min(r.top, todo[k].top), std::max(r.right, todo[k].right), std::max(r.bottom, todo[k].bottom)};
			todo.erase(todo.begin() + (ptrdiff_t)k);
			k = 0;
		}
		todo.push_back(r);
	};
	if (anew) {
		if (c.px.w != eye.w || c.px.h != eye.h || c.drawn.empty() || c.middle.Any()) { c.px.Create(eye.w, eye.h); if (c.px.Empty()) return false; }
		else for (const auto &i : c.drawn) {                        // (only where something was: most of it is empty)
			const Eye was = c.eye;
			const int L = std::max(0, (int)std::floor(i->box.left * was.kx - was.ox)), T = std::max(0, (int)std::floor(i->box.top * was.ky - was.oy));
			const int R = std::min(eye.w, (int)std::ceil(i->box.right * was.kx - was.ox)), B = std::min(eye.h, (int)std::ceil(i->box.bottom * was.ky - was.oy));
			for (int y = T; y < B && L < R; y++) std::fill_n(c.px.At(L, y), (size_t)(R - L) * 4, (uint8_t)0);
		}
		add(Rect{0, 0, eye.w, eye.h});
	} else {
		const std::set<const Item *> old = [&] { std::set<const Item *> s; for (const auto &i : c.drawn) s.insert(i.get()); return s; }();
		const std::set<const Item *> now = [&] { std::set<const Item *> s; for (const auto &i : m_items) s.insert(i.get()); return s; }();
		for (const auto &i : c.drawn) if (!now.count(i.get())) add(place(*i));
		for (const auto &i : m_items) if (!old.count(i.get())) add(place(*i));
		if (!(c.middle == middle)) for (const auto &q : c.middle.rows) add(Middle::Out(Rect{c.middle.left, q.first, c.middle.right, q.second}, eye.kx, eye.ky, eye.ox, eye.oy, eye.w, eye.h));   // (left as it was till now)
	}
	if (middle.Any()) {                                         // what lies beside it, in parts
		std::vector<Rect> less;
		for (const Rect &b : middle.Beside(kW, kH)) {
			Rect o = Middle::Out(b, eye.kx, eye.ky, eye.ox, eye.oy, eye.w, eye.h);
			for (const Rect &r : todo) if (const Rect q = RectIntersect(r, o); !RectEmpty(q)) less.push_back(q);
		}
		todo = std::move(less);
	}
	c.middle = middle;
	c.eye = eye;
	c.drawn = m_items;
	if (m_glyphs.size() > kGlyphs) { m_glyphs.clear(); m_fonts.clear(); }
	m_fx.resize((size_t)eye.w);
	m_fy.resize((size_t)eye.h);
	for (int x = 0; x < eye.w; x++) m_fx[(size_t)x] = (int)std::floor((x + .5 + eye.ox) / eye.kx);
	for (int y = 0; y < eye.h; y++) m_fy[(size_t)y] = (int)std::floor((y + .5 + eye.oy) / eye.ky);
	for (const Rect &r : todo) {
		if (!anew) for (int y = r.top; y < r.bottom; y++) std::fill_n(c.px.At(r.left, y), (size_t)(r.right - r.left) * 4, (uint8_t)0);
		for (const auto &i : m_items) if (!RectEmpty(RectIntersect(place(*i), r))) Draw(c.px, c.eye, *i, r);
		changed.push_back(r);
	}
	return !todo.empty();
}

} // namespace housing
} // namespace pb
