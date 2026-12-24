// sharp_view.cpp -- HDU1 (pb/sharp_view.h), version 1.
#include "pb/sharp_view.h"

#include <algorithm>
#include <cmath>

namespace pb {
namespace housing {

namespace {
constexpr double kPi = 3.14159265358979323846;

// a part of S (from X0, Y0 on, KX and KY of its pixels for one of the new ones) as W x H pixels R G B: Lanczos, three lobes
std::vector<uint8_t> Part(const Picture &s, double x0, double y0, double kx, double ky, int W, int H)
{
	struct Tap { int first = 0; std::vector<float> k; };
	auto taps = [](double from, double step, int n, int len) {
		std::vector<Tap> t((size_t)n);
		const double f = std::max(1.0, step);
		for (int i = 0; i < n; i++) {
			const double c = from + (i + .5) * step - .5;
			const int lo = (int)std::ceil(c - 3 * f), hi = (int)std::floor(c + 3 * f);
			Tap &q = t[(size_t)i];
			q.first = std::min(len - 1, std::max(0, lo));
			q.k.assign((size_t)(std::max(q.first, std::min(len - 1, hi)) - q.first + 1), 0.f);
			double sum = 0;
			std::vector<double> k(q.k.size(), 0);
			for (int j = lo; j <= hi; j++) {
				const double x = (j - c) / f, u = x * kPi, v = std::fabs(x) < 1e-9 ? 1 : std::fabs(x) >= 3 ? 0 : 3 * std::sin(u) * std::sin(u / 3) / (u * u);
				k[(size_t)(std::min(q.first + (int)k.size() - 1, std::max(q.first, j)) - q.first)] += v;
				sum += v;
			}
			for (size_t j = 0; j < k.size(); j++) q.k[j] = (float)(k[j] / sum);
		}
		return t;
	};
	const std::vector<Tap> X = taps(x0, kx, W, s.w), Y = taps(y0, ky, H, s.h);
	const int top = Y.front().first;
	int end = 0;
	for (const Tap &t : Y) end = std::max(end, t.first + (int)t.k.size());
	const size_t row = (size_t)W * 3;
	std::vector<float> a(row * (size_t)(end - top)), line(row);
	for (int y = top; y < end; y++) {
		float *d = &a[(size_t)(y - top) * row];
		for (const Tap &t : X) {
			const uint8_t *q = s.At(t.first, y);
			float r = 0, g = 0, b = 0;
			for (float k : t.k) { r += q[0] * k; g += q[1] * k; b += q[2] * k; q += 4; }
			*d++ = r; *d++ = g; *d++ = b;
		}
	}
	std::vector<uint8_t> o(row * (size_t)H);
	for (int y = 0; y < H; y++) {
		std::fill(line.begin(), line.end(), .5f);
		const Tap &t = Y[(size_t)y];
		for (size_t j = 0; j < t.k.size(); j++) {
			const float *q = &a[((size_t)(t.first - top) + j) * row], k = t.k[j];
			for (size_t i = 0; i < row; i++) line[i] += q[i] * k;
		}
		for (size_t i = 0; i < row; i++) o[(size_t)y * row + i] = (uint8_t)std::min(255.f, std::max(0.f, line[i]));
	}
	return o;
}
} // namespace

// what the frame is made of, the lowest first: the screen's background, the puzzle's own ground, the buttons in their states
std::vector<SharpView::Piece> SharpView::Known(const std::vector<uint16_t> &shown, const std::vector<Rect> &buttons) const
{
	std::vector<Piece> o;
	auto share = [&](const HdUi::Entry &e, int x0, int y0, int w, int step) {
		long same = 0, all = 0;
		for (int y = step / 2; y < e.h; y += step)
			for (int x = step / 2; x < w; x += step) {
				const uint16_t v = e.old[(size_t)y * (size_t)e.w + (size_t)x];
				if (v == 0x1f) continue;
				all++;
				same += shown[(size_t)(y0 + y) * kW + (size_t)(x0 + x)] == v;
			}
		return all ? (double)same / (double)all : 0;
	};
	auto best = [&](int w, int h, int x0, int y0, int wide, int step, double least) {
		if (x0 < 0 || y0 < 0 || x0 + wide > kW || y0 + h > kH) return;
		int k = -1;
		for (int i = 0; i < (int)m_hd->Count(); i++) {
			const HdUi::Entry &e = m_hd->At(i);
			if (e.w != w || e.h != h || e.cut) continue;
			const double s = share(e, x0, y0, wide, step);
			if (s > least) { least = s; k = i; }
		}
		if (k >= 0) o.push_back(Piece{k, x0, y0, wide, h});
	};
	best(kW, kH, 0, 0, kW, 9, .12);
	if (!o.empty()) best(650, 540, 76, 42, 648, 9, .2);         // (Focus Point's ground: the game draws 648 of its 650 columns)
	if (!o.empty()) for (const Rect &r : buttons) best(r.right - r.left, r.bottom - r.top, r.left, r.top, r.right - r.left, 1, .5);
	return o;
}

const SharpView::Drawn *SharpView::DrawnOf(const Piece &p)
{
	const std::vector<int> key{p.entry, p.x, p.y, m_W, m_H};
	const auto it = m_drawn.find(key);
	if (it != m_drawn.end()) return it->second.px.empty() ? nullptr : &it->second;
	if (m_drawn.size() > 60) m_drawn.clear();
	Drawn &d = m_drawn[key];
	Picture s;
	if (!m_hd->Get(p.entry, s)) return nullptr;                 // (its picture cannot be read: today's)
	const double kx = (double)m_W / kW, ky = (double)m_H / kH;
	const int z = m_hd->At(p.entry).scale;
	d.x = (int)std::floor(p.x * kx);
	d.y = (int)std::floor(p.y * ky);
	d.w = std::min(m_W, (int)std::ceil((p.x + p.w) * kx)) - d.x;
	d.h = std::min(m_H, (int)std::ceil((p.y + p.h) * ky)) - d.y;
	d.px = Part(s, (d.x / kx - p.x) * z, (d.y / ky - p.y) * z, z / kx, z / ky, d.w, d.h);
	return &d;
}

bool SharpView::Update(const std::vector<uint16_t> &shown, const std::vector<Rect> &buttons, int W, int H, Rect &changed)
{
	if (!m_hd || shown.size() != (size_t)kW * kH || W < 1 || H < 1 || W > 8192 || H > 8192) return false;
	Rect d{kW, kH, 0, 0};
	auto grow = [&](int x0, int y0, int x1, int y1) { d.left = std::min(d.left, x0); d.top = std::min(d.top, y0); d.right = std::max(d.right, x1); d.bottom = std::max(d.bottom, y1); };
	const bool all = m_shown.size() != shown.size() || W != m_W || H != m_H;
	if (all) grow(0, 0, kW, kH);
	else
		for (int y = 0; y < kH; y++) {
			const uint16_t *a = &shown[(size_t)y * kW], *b = &m_shown[(size_t)y * kW];
			if (std::equal(a, a + kW, b)) continue;
			int l = 0, r = kW;
			while (a[l] == b[l]) l++;
			while (a[r - 1] == b[r - 1]) r--;
			grow(l, y, r, y + 1);
		}
	if (d.right <= d.left) return false;
	const std::vector<Piece> now = Known(shown, buttons);
	for (int k = 0; k < 2; k++)                                  // a piece that came or went: its whole place
		for (const Piece &p : k ? now : m_pieces) {
			const std::vector<Piece> &o = k ? m_pieces : now;
			if (std::find(o.begin(), o.end(), p) == o.end()) grow(p.x, p.y, p.x + p.w, p.y + p.h);
		}
	m_pieces = now;
	m_shown = shown;
	if (W != m_W || H != m_H) m_drawn.clear();
	m_W = W;
	m_H = H;
	if (m_layer.w != W || m_layer.h != H) m_layer.Create(W, H, 0);
	m_same.resize(shown.size());
	// where exactly the known picture is shown; of that only what is at least 5 pixels across, and a pixel less at its edges
	const Rect far{std::max(0, d.left - 6), std::max(0, d.top - 6), std::min(kW, d.right + 6), std::min(kH, d.bottom + 6)};
	const int fw = far.right - far.left, fh = far.bottom - far.top;
	std::vector<uint8_t> m((size_t)fw * (size_t)fh, 0), t(m.size());
	for (const Piece &p : m_pieces) {
		const HdUi::Entry &e = m_hd->At(p.entry);
		const Drawn *q = DrawnOf(p);
		for (int y = std::max(far.top, p.y); y < std::min(far.bottom, p.y + p.h); y++)
			for (int x = std::max(far.left, p.x); x < std::min(far.right, p.x + p.w); x++) {
				const uint16_t v = e.old[(size_t)(y - p.y) * (size_t)e.w + (size_t)(x - p.x)];
				if (v == 0x1f) continue;
				m[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)] = q && (PlantAll || shown[(size_t)y * kW + (size_t)x] == v);
			}
	}
	auto pass = [&](bool least) {                                // the smallest (else the largest) of nine
		auto at = [&](const std::vector<uint8_t> &v, int x, int y) { return v[(size_t)std::min(fh - 1, std::max(0, y)) * (size_t)fw + (size_t)std::min(fw - 1, std::max(0, x))]; };
		for (int y = 0; y < fh; y++) for (int x = 0; x < fw; x++) { const uint8_t a = at(m, x - 1, y), b = at(m, x, y), c = at(m, x + 1, y); t[(size_t)y * (size_t)fw + (size_t)x] = least ? std::min({a, b, c}) : std::max({a, b, c}); }
		for (int y = 0; y < fh; y++) for (int x = 0; x < fw; x++) { const uint8_t a = at(t, x, y - 1), b = at(t, x, y), c = at(t, x, y + 1); m[(size_t)y * (size_t)fw + (size_t)x] = least ? std::min({a, b, c}) : std::max({a, b, c}); }
	};
	pass(true);
	pass(true);
	pass(false);
	const Rect near{std::max(0, d.left - 3), std::max(0, d.top - 3), std::min(kW, d.right + 3), std::min(kH, d.bottom + 3)};
	for (int y = near.top; y < near.bottom; y++)
		for (int x = near.left; x < near.right; x++) m_same[(size_t)y * kW + (size_t)x] = m[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)];
	m_any = std::find(m_same.begin(), m_same.end(), 1) != m_same.end();
	// the layer
	const double kx = (double)W / kW, ky = (double)H / kH;
	const Rect r{std::max(0, (int)std::floor((near.left - 1) * kx)), std::max(0, (int)std::floor((near.top - 1) * ky)), std::min(W, (int)std::ceil((near.right + 1) * kx)), std::min(H, (int)std::ceil((near.bottom + 1) * ky))};
	for (int y = r.top; y < r.bottom; y++) {
		for (int x = r.left; x < r.right; x++) m_layer.At(x, y)[3] = 0;
	}
	for (const Piece &p : m_pieces) {
		const Drawn *q = DrawnOf(p);
		if (!q) continue;
		const bool whole = p.w == kW;
		for (int y = std::max(r.top, q->y); y < std::min(r.bottom, q->y + q->h); y++) {
			const uint8_t *s = &q->px[((size_t)(y - q->y) * (size_t)q->w + (size_t)(std::max(r.left, q->x) - q->x)) * 3];
			uint8_t *o = m_layer.At(std::max(r.left, q->x), y);
			const double v = (y + .5) / ky - p.y, ey = std::min(v, p.h - v);
			for (int x = std::max(r.left, q->x); x < std::min(r.right, q->x + q->w); x++, s += 3, o += 4) {
				if (whole) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; continue; }
				const double u = (x + .5) / kx - p.x, a = std::min(1.0, std::max(0.0, std::min(ey, std::min(u, p.w - u)) / 1.5));   // (soft edges: both show the same there)
				for (int z = 0; z < 3; z++) o[z] = (uint8_t)(o[z] + (s[z] - o[z]) * a + .5);
			}
		}
	}
	std::vector<int> ix((size_t)W);
	std::vector<float> fx((size_t)W);
	for (int x = r.left; x < r.right; x++) {
		const double u = std::min(kW - 1.0, std::max(0.0, (x + .5) / kx - .5));
		ix[(size_t)x] = std::min(kW - 2, (int)u);
		fx[(size_t)x] = (float)(u - ix[(size_t)x]);
	}
	for (int y = r.top; y < r.bottom; y++) {
		const double v = std::min(kH - 1.0, std::max(0.0, (y + .5) / ky - .5));
		const int iy = std::min(kH - 2, (int)v);
		const float g = (float)(v - iy);
		const uint8_t *a = &m_same[(size_t)iy * kW], *b = a + kW;
		uint8_t *o = m_layer.At(r.left, y) + 3;
		for (int x = r.left; x < r.right; x++, o += 4) {
			const int i = ix[(size_t)x];
			const float f = fx[(size_t)x];
			*o = (uint8_t)(((a[i] * (1 - f) + a[i + 1] * f) * (1 - g) + (b[i] * (1 - f) + b[i + 1] * f) * g) * 255 + .5f);
		}
	}
	changed = r;
	return true;
}

} // namespace housing
} // namespace pb
