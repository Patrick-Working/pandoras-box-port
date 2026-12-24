// region.cpp -- pb::Region, a union of disjoint rectangles (M4; replaces the Win32 HRGN uses, see pb/region.h).
#include "pb/region.h"

namespace pb {

void RectSubtract(const Rect &a, const Rect &b, std::vector<Rect> &out)
{
	if (RectEmpty(a)) return;
	Rect i = RectIntersect(a, b);
	if (RectEmpty(i)) {
		out.push_back(a);
		return;
	}
	if (a.top < i.top) out.push_back(Rect{a.left, a.top, a.right, i.top});                // band above
	if (i.bottom < a.bottom) out.push_back(Rect{a.left, i.bottom, a.right, a.bottom});    // band below
	if (a.left < i.left) out.push_back(Rect{a.left, i.top, i.left, i.bottom});            // left of the hole
	if (i.right < a.right) out.push_back(Rect{i.right, i.top, a.right, i.bottom});        // right of the hole
}

Rect Region::Bounds() const
{
	if (m_rects.empty()) return Rect{};
	Rect b = m_rects[0];
	for (const Rect &r : m_rects) {
		if (r.left < b.left) b.left = r.left;
		if (r.top < b.top) b.top = r.top;
		if (r.right > b.right) b.right = r.right;
		if (r.bottom > b.bottom) b.bottom = r.bottom;
	}
	return b;
}

long long Region::Area() const
{
	long long a = 0;
	for (const Rect &r : m_rects) a += (long long)(r.right - r.left) * (r.bottom - r.top);
	return a;
}

bool Region::Contains(int x, int y) const
{
	for (const Rect &r : m_rects)
		if (PtInRect(r, x, y)) return true;
	return false;
}

void Region::Add(const Rect &r)
{
	if (RectEmpty(r)) return;
	std::vector<Rect> pieces{r}, next;
	for (const Rect &e : m_rects) {
		next.clear();
		for (const Rect &p : pieces) RectSubtract(p, e, next);
		pieces.swap(next);
		if (pieces.empty()) return;   // already covered
	}
	m_rects.insert(m_rects.end(), pieces.begin(), pieces.end());
	if (m_limit && m_rects.size() > m_limit) {
		Rect b = Bounds();
		m_rects.assign(1, b);
	}
}

void Region::Subtract(const Rect &r)
{
	if (RectEmpty(r) || m_rects.empty()) return;
	std::vector<Rect> out;
	out.reserve(m_rects.size() + 4);
	for (const Rect &e : m_rects) RectSubtract(e, r, out);
	m_rects.swap(out);
}

void Region::Intersect(const Rect &r)
{
	std::vector<Rect> out;
	for (const Rect &e : m_rects) {
		Rect i = RectIntersect(e, r);
		if (!RectEmpty(i)) out.push_back(i);
	}
	m_rects.swap(out);
}

void Region::Intersect(const Region &o)
{
	std::vector<Rect> out;
	for (const Rect &e : m_rects)
		for (const Rect &f : o.m_rects) {   // both lists are disjoint, so the pieces are disjoint too
			Rect i = RectIntersect(e, f);
			if (!RectEmpty(i)) out.push_back(i);
		}
	m_rects.swap(out);
}

void Region::Offset(int dx, int dy)
{
	for (Rect &r : m_rects) r = RectOffset(r, dx, dy);
}

} // namespace pb
