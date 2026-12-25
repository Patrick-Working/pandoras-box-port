// text_strip.cpp -- LST2: pb/text_strip.h
#include "pb/text_strip.h"
#include "pb/region.h"
#include "pb/ui.h"

#include <algorithm>
#include <cmath>

namespace pb {
namespace housing {

using pbwin::RECT;

bool TextStrip::InFront(Text &t)
{
	const std::vector<CScrDialog *> &m = FW().modal;
	CScrDialog *d = m.empty() ? nullptr : m.back();
	RECT r;
	if (!d || d->m_screenId == -1 || !d->m_hWnd || !GetWindowRect(d->m_hWnd, &r)) return false;
	CScreen *s = FW().Scr(d->m_screenId);
	if (!s) return false;
	for (unsigned id : s->m_vec0c)
		if (const auto *v = dynamic_cast<const CScrMediaView *>(FW().Obj(id))) {
			if (!v->m_hasBar || v->m_text.Depth() != 16 || v->m_tile.Depth() != 16 || !v->m_text.HasPixels() || !v->m_tile.HasPixels()) return false;
			t.box = Rect{r.left, r.top, r.right, r.bottom};
			t.text = &v->m_text;
			t.tile = &v->m_tile;
			t.off = v->ScrolledBy();
			if (t.off < 0) return false;
			t.at = Rect{r.left + v->m_rc.left, r.top + v->m_rc.top, r.left + std::min((int)v->m_rc.right - v->m_barW, (int)v->m_rc.left + std::min(v->m_text.Width(), v->m_tile.Width())),
				r.top + std::min((int)v->m_rc.bottom, (int)v->m_rc.top + v->m_text.Height() - t.off)};
			return t.at.left >= 0 && t.at.top >= 0 && t.at.right <= TextView::kW && t.at.bottom <= TextView::kH && t.at.right - t.at.left > 4 * kEdge && t.at.bottom - t.at.top > 8 * kEdge;
		}
	return false;
}

void TextStrip::Forget()
{
	m_middle = Middle();
	m_puts.clear();
	m_lines.clear();
	m_rows.clear();
	m_notes.reset();
	m_text = nullptr;
}

void TextStrip::Lines(const Text &t)
{
	m_lines.clear();
	m_over = m_under = 0;
	std::vector<const TextNote *> all;
	for (const TextNote &n : m_notes->list) all.push_back(&n);
	std::stable_sort(all.begin(), all.end(), [](const TextNote *a, const TextNote *b) { return a->y < b->y; });   // (those of a line stay in the order they were drawn in)
	for (const TextNote *n : all) {
		if (m_lines.empty() || m_lines.back().y != n->y) {
			m_lines.emplace_back();
			m_lines.back().y = n->y;
			m_lines.back().box = n->box;
		}
		Line &l = m_lines.back();
		l.notes.push_back(n);
		l.box = Rect{std::min(l.box.left, n->box.left), std::min(l.box.top, n->box.top), std::max(l.box.right, n->box.right), std::max(l.box.bottom, n->box.bottom)};
		m_over = std::max(m_over, l.y - l.box.top);
		m_under = std::max(m_under, l.box.bottom - l.y);
	}
	m_rows.assign((size_t)t.text->Height(), 0);
	m_made++;
}

// can line I be painted once for all places? Its letters are whole and nothing of them reaches out of the game's own box of the text, which would cut it
// here and there by a row; none lies on a letter of its neighbours
void TextStrip::Try(size_t i, const Text &t, const TextView::Eye &eye, TextView &letters)
{
	Line &l = m_lines[i];
	if (l.tried && (!l.fits || !l.px.Empty())) return;
	l.tried = true;
	l.fits = false;
	const int w = t.at.right - t.at.left;
	if (l.box.left < kEdge || l.box.right > w - kEdge) return;
	TextView::Items items;
	for (const TextNote *n : l.notes) {
		auto it = std::make_shared<TextView::Item>();
		const auto *px = reinterpret_cast<const uint16_t *>(t.text->Lock());
		if (!TextView::SeenIn(*n, n->box, px, t.text->Pitch() / 2, false, it->seen)) return;
		const size_t W = (size_t)n->W();
		for (size_t k = W; k < it->seen.size(); k++) if (it->seen[k] != it->seen[k - W]) return;
		it->run = n->run;
		it->x = n->x + t.at.left;
		it->y = n->y;
		it->box = RectOffset(n->box, t.at.left, 0);
		items.push_back(std::move(it));
	}
	std::vector<Rect> ink;
	l.up = (int)std::ceil((l.y - l.box.top + 2) * eye.ky);
	const int down = (int)std::ceil((l.box.bottom - l.y + 2) * eye.ky), x1 = (int)std::ceil((l.box.right + t.at.left) * eye.kx - eye.ox);
	l.x = (int)std::floor((l.box.left + t.at.left) * eye.kx - eye.ox);
	TextView::Eye e = eye;
	e.w = x1 - l.x;
	e.h = l.up + down;
	e.ox = eye.ox + l.x;
	e.oy = l.y * eye.ky - l.up;
	l.px.Create(e.w, e.h);
	if (l.px.Empty()) return;
	letters.PaintLine(l.px, e, items, ink);
	l.ink = Rect{};
	for (size_t k = 0; k < items.size(); k++) {
		if (RectEmpty(ink[k])) continue;
		const Rect r = RectOffset(ink[k], 0, -l.up);
		// (the baseline lies up to half a pixel beside its place: Paint rounds it)
		if (r.top < (items[k]->box.top - l.y) * eye.ky || r.bottom >= (items[k]->box.bottom - l.y) * eye.ky) return;
		l.ink = RectEmpty(l.ink) ? r : Rect{std::min(l.ink.left, r.left), std::min(l.ink.top, r.top), std::max(l.ink.right, r.right), std::max(l.ink.bottom, r.bottom)};
	}
	l.fits = true;
}

// nothing but the ground lies under the letters of ROW
bool TextStrip::Bare(int row, const Text &t)
{
	uint8_t &known = m_rows[(size_t)row];
	if (known) return known == 1;
	known = 2;
	const int w = t.at.right - t.at.left;
	const auto *px = reinterpret_cast<const uint16_t *>(t.text->Lock()) + (ptrdiff_t)row * (t.text->Pitch() / 2);
	const auto *g = reinterpret_cast<const uint16_t *>(t.tile->Lock()) + (ptrdiff_t)(row % t.tile->Height()) * (t.tile->Pitch() / 2);
	std::vector<uint16_t> a(px, px + w);
	auto i = std::lower_bound(m_lines.begin(), m_lines.end(), row - m_under, [](const Line &l, int y) { return l.y < y; });
	std::vector<const TextNote *> here;
	for (; i != m_lines.end() && i->y <= row + m_over; ++i)
		for (const TextNote *n : i->notes) if (row >= n->box.top && row < n->box.bottom) here.push_back(n);
	std::sort(here.begin(), here.end(), [](const TextNote *p, const TextNote *q) { return p > q; });   // (the last drawn first; they lie in one array)
	for (const TextNote *n : here)
		for (int x = std::max(0, n->box.left); x < std::min(w, n->box.right); x++) {
			const size_t k = n->At(x, row);
			if (n->seen[k] && (n->with[k] & 0x7fff) == (px[x] & 0x7fffu)) a[(size_t)x] = (uint16_t)n->under[k];
		}
	for (int x = 0; x < w; x++) if ((a[(size_t)x] ^ g[x]) & 0x7fff) return false;
	known = 1;
	return true;
}

void TextStrip::Ground(std::vector<uint16_t> &plain) const
{
	for (const auto &r : m_middle.rows)
		for (int y = r.first; y < r.second; y++) {
			const int row = (y - m_last.at.top + m_last.off) % m_last.tile->Height();
			const auto *g = reinterpret_cast<const uint16_t *>(m_last.tile->Lock()) + (ptrdiff_t)row * (m_last.tile->Pitch() / 2) - m_last.at.left;
			for (int x = m_middle.left; x < m_middle.right; x++) plain[(size_t)y * TextView::kW + (size_t)x] = g[x] & 0x7fff;
		}
}

bool TextStrip::Look(const Text &t, const std::vector<uint16_t> &shown, const TextView::Eye &eye, TextView &letters)
{
	m_middle = Middle();
	m_puts.clear();
	m_last = t;
	const std::shared_ptr<TextNotes> &notes = t.text->Data().notes;
	if (!notes) { Forget(); return false; }
	const int w = t.at.right - t.at.left, h = t.at.bottom - t.at.top;
	if (m_notes != notes || m_first != notes->list.data() || m_count != notes->list.size() || m_text != t.text || m_rows.size() != (size_t)t.text->Height() || m_at.left != t.at.left || m_at.right != t.at.right || !(m_eye == eye)) {
		m_notes = notes;
		m_first = notes->list.data();
		m_count = notes->list.size();
		m_text = t.text;
		m_at = t.at;
		m_eye = eye;
		Lines(t);
	}
	if (t.off + h > t.text->Height()) return false;
	std::vector<uint8_t> bad((size_t)h, 0);
	auto spoil = [&](int from, int to) { for (int y = std::max(0, from); y < std::min(h, to); y++) bad[(size_t)y] = 1; };
	for (int y = 0; y < h; y++) {
		const auto *a = reinterpret_cast<const uint16_t *>(t.text->Lock()) + (ptrdiff_t)(t.off + y) * (t.text->Pitch() / 2);
		const uint16_t *b = &shown[(size_t)(t.at.top + y) * TextView::kW + (size_t)t.at.left];
		unsigned other = 0;
		for (int x = 0; x < w; x++) other |= (unsigned)(a[x] ^ b[x]) & 0x7fff;
		if ((other && !PlantThrough) || !Bare(t.off + y, t)) bad[(size_t)y] = 1;
	}
	const auto first = std::lower_bound(m_lines.begin(), m_lines.end(), t.off - m_under, [](const Line &l, int y) { return l.y < y; }) - m_lines.begin();
	size_t last = (size_t)first;
	for (size_t i = (size_t)first; i < m_lines.size() && m_lines[i].y <= t.off + h + m_over; i++, last = i) {
		Line &l = m_lines[i];
		const int a = l.box.top - t.off, b = l.box.bottom - t.off;
		if (b <= 0 || a >= h) continue;
		if (a < 0 || b > h) { spoil(a, b); continue; }           // (cut: how many of its letters are left is counted anew at each step)
		Try(i, t, eye, letters);
		if (!l.fits) { spoil(a, b); continue; }
		if (i > (size_t)first && m_lines[i - 1].fits) {            // letters on letters: their mixture is not that of two pictures laid over each other
			const Line &o = m_lines[i - 1];
			if (o.ink.bottom > l.ink.top + (int)std::floor((l.y - o.y) * eye.ky) && o.x + o.ink.right > l.x + l.ink.left && l.x + l.ink.right > o.x + o.ink.left)
				spoil(std::min(a, o.box.top - t.off), std::max(b, o.box.bottom - t.off));
		}
	}
	for (size_t i = 0; i < m_lines.size(); i++)                  // (only what is seen is kept: a long text is some hundred pages)
		if ((i < (size_t)first || i >= last) && !m_lines[i].px.Empty()) m_lines[i].px = Picture();
	std::vector<uint8_t> far = bad;                             // (and what the soft edges of the HD layer there reach)
	for (int y = 0; y < h; y++)
		if (bad[(size_t)y] || y == 0 || y == h - 1) for (int k = std::max(0, y - kEdge); k <= std::min(h - 1, y + kEdge); k++) far[(size_t)k] = 1;
	m_middle.left = t.at.left + kEdge;
	m_middle.right = t.at.right - kEdge;
	m_middle.edge = kEdge;
	m_middle.box = t.box;
	m_middle.text = t.at;
	for (int y = 0; y < h;) {
		if (far[(size_t)y]) { y++; continue; }
		int e = y;
		while (e < h && !far[(size_t)e]) e++;
		if (e - y >= 24) m_middle.rows.push_back({t.at.top + y, t.at.top + e});
		y = e;
	}
	for (const auto &r : m_middle.rows) {
		const Rect o = Middle::Out(Rect{0, r.first, 1, r.second}, eye.kx, eye.ky, eye.ox, eye.oy, eye.w, eye.h);
		for (size_t i = (size_t)first; i < last; i++) {
			const Line &l = m_lines[i];
			if (!l.fits || RectEmpty(l.ink)) continue;
			const int base = (int)std::floor((l.y - t.off + t.at.top) * eye.ky - eye.oy + .5), y = base - l.up;
			const int from = std::max(o.top - y, l.ink.top + l.up), to = std::min(o.bottom - y, l.ink.bottom + l.up);
			if (from < to) m_puts.push_back(Put{i, l.x, y, from, to});
		}
	}
	return m_middle.Any();
}

} // namespace housing
} // namespace pb
