// pb/region.h -- a region as a list of disjoint rectangles (milestone M4).
//
// PORT: the original used Win32 regions (HRGN: CreateRectRgn, CombineRgn RGN_OR, InvalidateRgn, the window update
// region and the DC clip region). The game only needs union, difference, intersection and the bounding box
// (PORT_REQUIREMENTS 2.2 "regions": "a dirty-rectangle list and a scissor test"). The rectangles of a Region never
// overlap, so a pixel is in the region when it is in exactly one rectangle. Rectangles are half open (left / top
// inside, right / bottom outside), as Win32 RECTs.
#ifndef PB_REGION_H
#define PB_REGION_H
#include "pb/surface.h"

#include <vector>

namespace pb {

inline bool RectEmpty(const Rect &r) { return r.right <= r.left || r.bottom <= r.top; }
inline Rect RectIntersect(const Rect &a, const Rect &b)
{
	Rect r{a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top, a.right < b.right ? a.right : b.right,
		a.bottom < b.bottom ? a.bottom : b.bottom};
	if (RectEmpty(r)) r = Rect{};
	return r;
}
inline Rect RectOffset(const Rect &r, int dx, int dy) { return Rect{r.left + dx, r.top + dy, r.right + dx, r.bottom + dy}; }
inline bool PtInRect(const Rect &r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

class Region {
public:
	Region() = default;
	explicit Region(const Rect &r) { Add(r); }

	bool Empty() const { return m_rects.empty(); }
	const std::vector<Rect> &Rects() const { return m_rects; }
	Rect Bounds() const;                    // bounding box (all zero when empty), as GetRgnBox / rcPaint
	long long Area() const;                 // pixels covered
	bool Contains(int x, int y) const;

	void Clear() { m_rects.clear(); }
	void Add(const Rect &r);                // union (RGN_OR)
	void Add(const Region &o) { for (const Rect &r : o.m_rects) Add(r); }
	void Subtract(const Rect &r);           // difference (RGN_DIFF)
	void Intersect(const Rect &r);          // intersection with a rectangle (RGN_AND)
	void Intersect(const Region &o);        // intersection with a region
	void Offset(int dx, int dy);

	// More than `limit` rectangles after an Add: replaced by the bounding box (used for update regions only, where
	// painting a larger area gives the same pixels; never for clip regions). 0 = no limit (default).
	void SetCollapseLimit(size_t limit) { m_limit = limit; }

private:
	std::vector<Rect> m_rects;
	size_t m_limit = 0;
};

// The parts of `a` outside `b` (0 to 4 rectangles, appended to `out`).
void RectSubtract(const Rect &a, const Rect &b, std::vector<Rect> &out);

} // namespace pb
#endif
