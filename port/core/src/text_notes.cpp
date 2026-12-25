// text_notes.cpp -- TXT1: pb/text_notes.h
#include "pb/text_notes.h"
#include "pb/region.h"
#include "pb/surface_gdi.h"

#include <algorithm>

namespace pb {
namespace textnotes {

namespace {
bool g_on = false;
constexpr size_t kMost = 1200;               // notes of one surface; more: the oldest that show nothing any more go, then the oldest

bool Shows(const Surface &s, const TextNote &n)          // a pixel of its letters is still to be seen
{
	for (int y = n.box.top; y < n.box.bottom; y++)
		for (int x = n.box.left; x < n.box.right; x++) {
			const size_t i = n.At(x, y);
			if (n.seen[i] && n.with[i] != n.under[i] && gdi::ReadPixel(s, x, y) == n.with[i]) return true;
		}
	return false;
}

TextNotes &Of(Surface &s)
{
	if (!s.Data().notes) s.Data().notes = std::make_shared<TextNotes>();
	return *s.Data().notes;
}

void Tidy(Surface &s)
{
	std::shared_ptr<TextNotes> &p = s.Data().notes;
	if (!p) return;
	auto &l = p->list;
	if (l.size() > kMost) {
		l.erase(std::remove_if(l.begin(), l.end(), [&](const TextNote &n) { return !Shows(s, n); }), l.end());
		if (l.size() > kMost) l.erase(l.begin(), l.begin() + (ptrdiff_t)(l.size() - kMost));
	}
	if (l.empty()) p.reset();
}

bool Blind(const TextNote &n) { return std::find(n.seen.begin(), n.seen.end(), (uint8_t)1) == n.seen.end(); }

// N comes to the end of the list; a note of the same text at the same place gives it what it still shows elsewhere
void Join(TextNotes &t, TextNote &&n)
{
	for (size_t i = 0; i < t.list.size(); i++) {
		TextNote &o = t.list[i];
		if (o.x != n.x || o.y != n.y || !(o.run == n.run || o.run->Same(*n.run))) continue;
		const Rect u{std::min(o.box.left, n.box.left), std::min(o.box.top, n.box.top), std::max(o.box.right, n.box.right), std::max(o.box.bottom, n.box.bottom)};
		if (u.left != n.box.left || u.top != n.box.top || u.right != n.box.right || u.bottom != n.box.bottom) {
			TextNote b;
			b.run = n.run; b.x = n.x; b.y = n.y; b.box = u;
			const size_t size = (size_t)(u.right - u.left) * (size_t)(u.bottom - u.top);
			b.seen.assign(size, 0); b.under.assign(size, 0); b.with.assign(size, 0);
			for (int y = n.box.top; y < n.box.bottom; y++) {
				const size_t from = n.At(n.box.left, y), to = b.At(n.box.left, y), w = (size_t)n.W();
				std::copy_n(n.seen.begin() + (ptrdiff_t)from, w, b.seen.begin() + (ptrdiff_t)to);
				std::copy_n(n.under.begin() + (ptrdiff_t)from, w, b.under.begin() + (ptrdiff_t)to);
				std::copy_n(n.with.begin() + (ptrdiff_t)from, w, b.with.begin() + (ptrdiff_t)to);
			}
			n = std::move(b);
		}
		for (int y = o.box.top; y < o.box.bottom; y++)
			for (int x = o.box.left; x < o.box.right; x++) {
				const size_t a = o.At(x, y), b = n.At(x, y);
				if (!o.seen[a] || n.seen[b]) continue;
				n.seen[b] = 1; n.under[b] = o.under[a]; n.with[b] = o.with[a];
			}
		t.list.erase(t.list.begin() + (ptrdiff_t)i);
		break;
	}
	t.list.push_back(std::move(n));
}
} // namespace

void SetOn(bool on) { g_on = on; }
bool Blank = false;
bool On() { return g_on; }

Drawing::Drawing(Surface &s, std::shared_ptr<const TextRun> run, int x, int y, const Rect &box, const std::vector<Rect> &clips) : m_s(s)
{
	m_n.box = RectIntersect(box, Rect{0, 0, s.Width(), s.Height()});
	if (!g_on || s.Depth() < 16 || RectEmpty(m_n.box)) return;
	m_n.run = std::move(run);
	m_n.x = x;
	m_n.y = y;
	const Rect &b = m_n.box;
	const size_t size = (size_t)(b.right - b.left) * (size_t)(b.bottom - b.top);
	m_n.seen.assign(size, 0);
	m_n.under.resize(size);
	for (int py = b.top; py < b.bottom; py++)
		for (int px = b.left; px < b.right; px++) m_n.under[m_n.At(px, py)] = gdi::ReadPixel(s, px, py);
	for (const Rect &c : clips) {
		const Rect r = RectIntersect(c, b);
		for (int py = r.top; py < r.bottom; py++)
			for (int px = r.left; px < r.right; px++) m_n.seen[m_n.At(px, py)] = 1;
	}
}

void Drawing::Done()
{
	if (!m_n.run) return;
	const Rect &b = m_n.box;
	m_n.with.resize(m_n.under.size());
	for (int y = b.top; y < b.bottom; y++)
		for (int x = b.left; x < b.right; x++) m_n.with[m_n.At(x, y)] = gdi::ReadPixel(m_s, x, y);
	TextNotes &t = Of(m_s);
	// text on text: the older one is not covered by it (its smooth letters are drawn first, these over them). The very same text once more at the same
	// place: what was there before the first one is what lies under both
	for (size_t i = 0; i < t.list.size();) {
		TextNote &o = t.list[i];
		const Rect r = RectIntersect(o.box, b);
		if (RectEmpty(r)) { i++; continue; }
		const bool same = o.x == m_n.x && o.y == m_n.y && o.run->Same(*m_n.run);
		bool left = false;
		for (int y = r.top; y < r.bottom; y++)
			for (int x = r.left; x < r.right; x++) {
				const size_t a = o.At(x, y), n = m_n.At(x, y);
				if (!o.seen[a]) continue;
				if (o.with[a] != m_n.under[n]) { o.seen[a] = 0; continue; }     // (something else was laid there since)
				if (same && m_n.seen[n]) { m_n.under[n] = o.under[a]; o.seen[a] = 0; continue; }
				o.with[a] = m_n.with[n];
				left = true;
			}
		if (!left && Blind(o)) t.list.erase(t.list.begin() + (ptrdiff_t)i);
		else i++;
	}
	Join(t, std::move(m_n));
	m_n.run.reset();
	Tidy(m_s);
}

void Wiped(Surface &s, const Rect &r)
{
	if (!Any(s)) return;
	auto &l = s.Data().notes->list;
	for (size_t i = 0; i < l.size();) {
		TextNote &n = l[i];
		const Rect c = RectIntersect(r, n.box);
		if (RectEmpty(c)) { i++; continue; }
		for (int y = c.top; y < c.bottom; y++) std::fill_n(n.seen.begin() + (ptrdiff_t)n.At(c.left, y), (size_t)(c.right - c.left), (uint8_t)0);
		if (Blind(n)) l.erase(l.begin() + (ptrdiff_t)i);
		else i++;
	}
	if (l.empty()) s.Data().notes.reset();
}

void Copied(Surface &dst, int x, int y, int w, int h, const Surface &src, int sx, int sy, bool masked)
{
	if (w <= 0 || h <= 0 || (!Any(dst) && !Any(src))) return;
	const Rect to{x, y, x + w, y + h};
	const Surface *mask = masked ? src.Mask() : nullptr;
	if (!mask) Wiped(dst, to);
	else if (Any(dst)) {
		for (TextNote &n : dst.Data().notes->list) {
			const Rect c = RectIntersect(to, n.box);
			for (int py = c.top; py < c.bottom; py++)
				for (int px = c.left; px < c.right; px++)
					if (!mask->RawPixel((uint32_t)(px - x + sx), py - y + sy)) n.seen[n.At(px, py)] = 0;
		}
	}
	if (!g_on || !Any(src) || &src.Data() == &dst.Data() || dst.Depth() < 16) { Tidy(dst); return; }
	const bool same = src.Depth() == dst.Depth();
	const Rect from{sx, sy, sx + w, sy + h};
	for (const TextNote &n : src.Data().notes->list) {
		const Rect c = RectIntersect(from, n.box);
		if (RectEmpty(c)) continue;
		TextNote m;
		m.run = n.run;
		m.x = n.x - sx + x;
		m.y = n.y - sy + y;
		m.box = RectOffset(c, x - sx, y - sy);
		const size_t size = (size_t)(c.right - c.left) * (size_t)(c.bottom - c.top);
		m.seen.assign(size, 0);
		m.under.assign(size, 0);
		m.with.assign(size, 0);
		bool any = false;
		if (same && !mask && src.Depth() == 16) {                 // (LST2: a scrolled text comes by here, all of it, at every step) what is copied is the same there
			const size_t cw = (size_t)(c.right - c.left);
			for (int py = c.top; py < c.bottom; py++) {
				const size_t a = n.At(c.left, py), b = (size_t)(py - c.top) * cw;
				const auto *px = reinterpret_cast<const uint16_t *>(src.Lock() + (ptrdiff_t)py * src.Pitch()) + c.left;
				const uint8_t *ns = &n.seen[a];
				const uint32_t *nu = &n.under[a], *nw = &n.with[a];
				uint32_t ink = 0;
				for (size_t i = 0; i < cw; i++) {
					const uint32_t on = (uint32_t)(ns[i] != 0) & (uint32_t)(px[i] == nw[i]), all = 0u - on;
					m.seen[b + i] = (uint8_t)on;
					m.under[b + i] = nu[i] & all;
					m.with[b + i] = nw[i] & all;
					ink |= (nu[i] ^ nw[i]) & all;
				}
				any = any || ink;
			}
		} else
		for (int py = c.top; py < c.bottom; py++)
			for (int px = c.left; px < c.right; px++) {
				const size_t a = n.At(px, py), b = m.At(px - sx + x, py - sy + y);
				if (!n.seen[a] || gdi::ReadPixel(src, px, py) != n.with[a] || (mask && mask->RawPixel((uint32_t)px, py))) continue;
				m.seen[b] = 1;
				m.under[b] = same ? n.under[a] : gdi::ColorToPixel(dst, gdi::PixelToColor(src, n.under[a]));
				m.with[b] = gdi::ReadPixel(dst, px - sx + x, py - sy + y);
				any = any || n.with[a] != n.under[a];
			}
		if (any) Join(Of(dst), std::move(m));
	}
	Tidy(dst);
}

std::shared_ptr<TextNotes> Cut(const Surface &s, const Rect &r)
{
	if (!Any(s)) return nullptr;
	auto out = std::make_shared<TextNotes>();
	for (const TextNote &n : s.Data().notes->list) {
		if (RectEmpty(RectIntersect(r, n.box))) continue;
		TextNote m = n;
		for (int y = m.box.top; y < m.box.bottom; y++)
			for (int x = m.box.left; x < m.box.right; x++) if (!PtInRect(r, x, y)) m.seen[m.At(x, y)] = 0;
		out->list.push_back(std::move(m));
	}
	return out;
}

} // namespace textnotes
} // namespace pb
