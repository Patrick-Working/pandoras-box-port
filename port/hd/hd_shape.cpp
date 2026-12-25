// hd_shape.cpp -- HDP1 (hd_shape.h)
#include "hd_shape.h"

#include <algorithm>
#include <cmath>

namespace pb {
namespace hd {

namespace {
constexpr double kPi = 3.14159265358979323846;

// middle and radius of a round copper disc
bool DiscOf(Kind k, const Rgb8 &a, double &cx, double &cy, double &r)
{
	if (k == Kind::Nav) { cx = 10.2; cy = r = 10.1; return true; }   // (measured by their bright rim; the picture ends there)
	if (k != Kind::Arrow) return false;
	int x0 = a.w, x1 = 0, y0 = a.h, y1 = 0;
	for (int y = 0; y < a.h; y++)
		for (int x = 0; x < a.w; x++) {
			const uint8_t *c = a.At(x, y);
			if (Blue(c) || Light(c[0], c[1], c[2]) < 130) continue;
			x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1);
		}
	if (x1 - x0 < 18 || x1 - x0 > 24 || std::abs((x1 - x0) - (y1 - y0)) > 2) return false;
	cx = (x0 + x1) / 2.0;
	cy = (y0 + y1) / 2.0;
	r = std::max(x1 - x0, y1 - y0) / 2.0 + .1;
	return true;
}

bool Copper(double r, double g, double b, double least) { return (g > r * .5 && r > least && r > b * 1.3) || Light(r, g, b) > 125; }

// areas smaller than a SHAREth of the largest are taken off
void Largest(Mask &v, bool eight, int share)
{
	std::vector<int> l, n;
	Label(v, eight, l, n);
	n[0] = 0;
	const int most = *std::max_element(n.begin(), n.end());
	for (size_t i = 0; i < l.size(); i++) v.v[i] = v.v[i] && (long long)n[(size_t)l[i]] * share >= most;
}

// the button alone (watch, Restart, Free Puzzle, Hint) in the picture "down, lit", which has no wood; pressed and not
void WatchCut(const Rgb8 &f, Mask &up, Mask &down)
{
	Mask v(f.w, f.h);
	for (int y = 0; y < f.h; y++)
		for (int x = 0; x < f.w; x++) {
			const uint8_t *c = f.At(x, y);
			v.At(x, y) = !Blue(c) && Copper(c[0] & 0xf8, c[1] & 0xf8, c[2] & 0xf8, 75);
		}
	Largest(v, true, 20);
	Mask off = v;
	for (uint8_t &q : off.v) q = !q;
	std::vector<int> l, n;
	std::vector<char> edge((size_t)Label(off, false, l, n) + 1, 0);
	for (int y = 0; y < v.h; y++)
		for (int x = 0; x < v.w; x++) if (!x || !y || x == v.w - 1 || y == v.h - 1) edge[(size_t)l[(size_t)(y * v.w + x)]] = 1;
	for (size_t i = 0; i < l.size(); i++) if (l[i] && !edge[(size_t)l[i]] && n[(size_t)l[i]] <= 60) v.v[i] = 1;
	down = v;
	up = Mask(v.w, v.h);
	for (int y = 0; y < v.h; y++)
		for (int x = 0; x < v.w; x++) {
			int k = 0;
			for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) k += v.In(x + i, y + j) && v.At(x + i, y + j);
			down.At(x, y) = v.At(x, y) && k >= 3;
			if (x >= 2 && y >= 2) up.At(x - 2, y - 2) = down.At(x, y);
		}
}

float Ramp(double q) { return (float)std::clamp(q, 0.0, 1.0); }

// a mask of old pixels as a clean outline, Z times larger, with antialiasing
Plane Smooth(const Mask &m, int z, double soft, const Stop &stop)
{
	const int p = 3 * z;
	Plane big(m.w * z + 2 * p, m.h * z + 2 * p);
	for (int y = 0; y < m.h * z; y++)
		for (int x = 0; x < m.w * z; x++) big.At(x + p, y + p) = m.At(x / z, y / z);
	Gauss(big, soft * z, stop);
	Plane o(m.w * z, m.h * z);
	for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) o.At(x, y) = Ramp((big.At(x + p, y + p) - .5) * soft * z * 2.2 + .5);
	return o;
}

// a round or oval button cut out by blue: its outline without the steps of the old pixels: the radius over the angle, its fine waves left out
Plane RoundShape(const Mask &on, int z, const Stop &stop)
{
	Plane m(on.w * 4 + 32, on.h * 4 + 32);
	for (int y = 0; y < on.h * 4; y++) for (int x = 0; x < on.w * 4; x++) m.At(x + 16, y + 16) = on.At(x / 4, y / 4);
	Gauss(m, 2.4, stop);
	int x0 = m.w, x1 = 0, y0 = m.h, y1 = 0;
	for (int y = 0; y < m.h; y++) for (int x = 0; x < m.w; x++) if (m.At(x, y) > .5f) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
	const double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0;
	constexpr int n = 720, waves = 13;
	const int most = std::max(m.w, m.h) * 4;
	std::vector<double> q(n), re(waves), im(waves);
	for (int t = 0; t < n; t++) {
		const double c = std::cos(t * 2 * kPi / n), s = std::sin(t * 2 * kPi / n);
		int k = most - 1;
		while (k > 0 && !(Lookup(m, cy + k * .25 * s, cx + k * .25 * c, false) > .5f)) k--;
		q[(size_t)t] = k * .25 / 4;
	}
	for (int k = 0; k < waves; k++)
		for (int t = 0; t < n; t++) { re[(size_t)k] += q[(size_t)t] * std::cos(2 * kPi * k * t / n); im[(size_t)k] -= q[(size_t)t] * std::sin(2 * kPi * k * t / n); }
	std::vector<double> R((size_t)n + 1);
	for (int t = 0; t < n; t++) {
		double v = re[0];
		for (int k = 1; k < waves; k++) {
			const double g = k < 7 ? 1 : .9 - .6 * (k - 7) / 5;
			v += 2 * g * (re[(size_t)k] * std::cos(2 * kPi * k * t / n) - im[(size_t)k] * std::sin(2 * kPi * k * t / n));
		}
		R[(size_t)t] = v / n;
	}
	R[n] = R[0];
	Plane o(on.w * z, on.h * z);
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			const double fx = (x + .5) / z - (cx - 15.5) / 4, fy = (y + .5) / z - (cy - 15.5) / 4;
			double t = std::atan2(fy, fx);
			if (t < 0) t += 2 * kPi;
			t = std::min(t * n / (2 * kPi), n - 1e-9);
			const int i = (int)t;
			o.At(x, y) = Ramp((R[(size_t)i] + (R[(size_t)i + 1] - R[(size_t)i]) * (t - i) - std::hypot(fx, fy)) * z + .5);
		}
	return o;
}

// the watch, Restart, Free Puzzle, Hint: the shape seen in the upscaled picture "down, lit", kept within a pixel of the old cut
Plane SharpCut(const Rgb &big, const Mask &low, int z, const Stop &stop)
{
	const Mask most = Dilate(low), least = Erode(low, 3);
	Mask v(low.w * z, low.h * z);
	for (int y = 0; y < v.h; y++)
		for (int x = 0; x < v.w; x++)
			v.At(x, y) = least.At(x / z, y / z) || (most.At(x / z, y / z) && Copper(big.c[0].At(x, y), big.c[1].At(x, y), big.c[2].At(x, y), 80));
	Largest(v, false, 100);
	Plane g(v.w, v.h);
	for (size_t i = 0; i < g.v.size(); i++) g.v[i] = v.v[i];
	Gauss(g, .3 * z, stop, Edge::Constant);
	for (float &q : g.v) q = Ramp((q - .5) * .3 * z * 2.4 + .5);
	return g;
}

// the rim and the side of a copper disc drawn anew, round; the face and its sign are the game's
void CleanDisc(const State &s, Rgb &img, Plane &alpha, const Stop &stop)
{
	const int z = s.z, W = img.c[0].w, H = img.c[0].h, k = s.down ? 1 : 0, n = 360;
	const double R = s.r, cx = s.cx + k, cy = s.cy + k;
	// the rim: the game's own colours, evened out along the circle
	const int rings = (int)std::ceil((R + 1) * z - 1e-9);
	Plane on(s.on.w, s.on.h), ring(n, rings), L(n, rings);
	for (size_t i = 0; i < on.v.size(); i++) on.v[i] = s.on.v[i];
	Rgb lv, P;
	for (int c = 0; c < 3; c++) lv.c[c] = P.c[c] = Plane(n + 1, rings);
	for (int i = 0; i < rings; i++)
		for (int t = 0; t < n; t++) {
			const double S = (double)i / z, px = cx + S * std::cos(t * 2 * kPi / n), py = cy + S * std::sin(t * 2 * kPi / n);
			ring.At(t, i) = Lookup(on, py - .5, px - .5, false) > .9f && S < R - .35 && S > R * .68;
			for (int c = 0; c < 3; c++) L.At(t, i) += lv.c[c].At(t, i) = Lookup(img.c[c], py * z - .5, px * z - .5, true);
		}
	Check(stop);
	for (int pass = 0; pass < 3; pass++) {                       // what is much darker than its neighbours along the circle belongs to the sign
		Plane w = ring, m = ring;
		for (size_t i = 0; i < m.v.size(); i++) m.v[i] *= L.v[i];
		GaussWrapX(w, 14);
		GaussWrapX(m, 14);
		for (size_t i = 0; i < m.v.size(); i++) if (!(L.v[i] > m.v[i] / std::max(w.v[i], 1e-6f) - 90)) ring.v[i] = 0;
	}
	Plane w = ring;
	GaussWrapX(w, 12);
	for (int c = 0; c < 3; c++) {
		Plane m = ring;
		for (int i = 0; i < rings; i++) for (int t = 0; t < n; t++) m.At(t, i) *= lv.c[c].At(t, i);
		GaussWrapX(m, 12);
		for (int i = 0; i < rings; i++) for (int t = 0; t < n; t++) P.c[c].At(t, i) = m.At(t, i) / std::max(w.At(t, i), 1e-6f);
		for (int i = 0; i + 1 < rings; i++)                      // (outside the last ring that has colours: that one goes on)
			for (int t = 0; t < n; t++) if (!(w.At(t, i + 1) > .02f)) P.c[c].At(t, i + 1) = P.c[c].At(t, i) * .985f;
		for (int i = 0; i < rings; i++) P.c[c].At(n, i) = P.c[c].At(0, i);
	}
	alpha = Plane(W, H);
	const double go = (1 - .4 * k) * 2.5, lit = s.i > 1 ? 1.12 : 1;
	for (int y = 0; y < H; y++) {
		if (!(y & 31)) Check(stop);
		for (int x = 0; x < W; x++) {
			const double fx = (x + .5) / z - cx, fy = (y + .5) / z - cy, r = std::hypot(fx, fy);
			double th = std::atan2(fy, fx);
			if (th < 0) th += 2 * kPi;
			double in[3], rim[3], sum = 0, sumRim = 0;
			for (int c = 0; c < 3; c++) {
				sum += in[c] = img.c[c].At(x, y);
				sumRim += rim[c] = Lookup(P.c[c], std::clamp(r, 0.0, R) * z, th * n / (2 * kPi), true);
			}
			double t = std::clamp((r / R - .76) / .09, 0.0, 1.0);
			t = t * t * (3 - 2 * t);
			t *= 1 - std::clamp((sumRim - sum - 110) / 90, 0.0, 1.0) * std::clamp((.93 - r / R) / .05, 0.0, 1.0);   // the sign where it runs into the rim
			// the side, from the lower right edge up to the face, in the colours of the port's own button (Art::Button)
			double o[3] = {52, 18, 6}, a = 0;
			for (int i = 0; i <= 40; i++) {
				const double u = 1 - i / 40.0, c = std::clamp((R - std::hypot(fx - go * u, fy - go * u)) * z + .5, 0.0, 1.0);
				if (c <= 0) continue;
				a = std::max(a, c);
				const double q[3] = {(92 + 70 * (1 - u)) * lit, (36 + 42 * (1 - u)) * lit, (10 + 16 * (1 - u)) * lit};
				for (int e = 0; e < 3; e++) o[e] = o[e] * (1 - c) + q[e] * c;
			}
			const double c = std::clamp((R - .12 - r) * z + .5, 0.0, 1.0);
			for (int e = 0; e < 3; e++) img.c[e].At(x, y) = (float)(o[e] * (1 - c) + (in[e] * (1 - t) + rim[e] * t) * c);
			alpha.At(x, y) = (float)a;
		}
	}
}

Plane Shrunk(const Plane &a, int z)
{
	Plane o(a.w / z, a.h / z);
	for (int y = 0; y < o.h * z; y++) {
		const float *s = a.Row(y);
		float *d = o.Row(y / z);
		for (int x = 0; x < o.w; x++) for (int i = 0; i < z; i++) d[x] += s[x * z + i];
	}
	for (float &q : o.v) q /= (float)(z * z);
	return o;
}

Plane Shrunk(const Rgb8 &a, int c, int z)
{
	Plane o(a.w / z, a.h / z);
	for (int y = 0; y < o.h * z; y++) {
		const uint8_t *s = a.At(0, y) + c;
		float *d = o.Row(y / z);
		for (int x = 0; x < o.w; x++) for (int i = 0; i < z; i++, s += 3) d[x] += *s;
	}
	for (float &q : o.v) q /= (float)(z * z);
	return o;
}

// the model shifts a colour a little over larger areas: taken back (no grain returned)
void ColourBack(const State &s, Rgb &big, const Stop &stop)
{
	Plane n(s.on.w, s.on.h);
	for (size_t i = 0; i < n.v.size(); i++) n.v[i] = s.on.v[i];
	Gauss(n, 3, stop);
	for (int c = 0; c < 3; c++) {
		Check(stop);
		Plane d = Shrunk(big.c[c], s.z);
		for (size_t i = 0; i < d.v.size(); i++) d.v[i] = s.on.v[i] ? s.old.v[i * 3 + (size_t)c] - d.v[i] : 0.f;
		Gauss(d, 3, stop);
		for (size_t i = 0; i < d.v.size(); i++) d.v[i] /= n.v[i] + 1e-6f;
		const Plane u = ZoomLinear(d, s.z, stop);
		for (size_t i = 0; i < u.v.size(); i++) big.c[c].v[i] += u.v[i];
	}
}
} // namespace

std::vector<State> States(const Pictures &p, const std::vector<Rgb8> &f)
{
	std::vector<State> o;
	Mask cut[2];
	if (p.kind == Kind::Watch && f.size() == 4) WatchCut(f[3], cut[0], cut[1]);
	double cx = 0, cy = 0, r = 0;
	const bool disc = !f.empty() && DiscOf(p.kind, f[0], cx, cy, r);
	for (size_t i = 0; i < f.size(); i++) {
		State s;
		s.old = f[i];
		s.kind = p.kind;
		s.i = (int)i;
		s.down = i & 1;
		s.disc = disc;
		s.cx = cx; s.cy = cy; s.r = r;
		s.z = disc ? 8 : 4;
		s.cut = cut[1];
		s.on = Mask(s.old.w, s.old.h);
		for (int y = 0; y < s.on.h; y++)
			for (int x = 0; x < s.on.w; x++) {
				bool q = !Blue(s.old.At(x, y));
				if (cut[0].w == s.on.w && cut[0].h == s.on.h) q = q && cut[i & 1].At(x, y);
				if (disc) q = q && std::hypot(x + .5 - cx - s.down, y + .5 - cy - s.down) < r + .3;
				s.on.At(x, y) = q;
			}
		o.push_back(std::move(s));
	}
	return o;
}

int MovedBy(const State &up, const State &down)
{
	const Rgb8 &a = up.old, &b = down.old;
	if (!down.down || down.disc || down.kind == Kind::Watch || !down.Slow() || a.w != b.w || a.h != b.h) return 0;
	for (int m = 1; m <= 2; m++) {
		bool same = a.w > m && a.h > m;
		for (int y = m; y < a.h && same; y++) same = std::equal(b.At(m, y), b.At(m, y) + (size_t)(a.w - m) * 3, a.At(0, y - m));
		if (same) return m;
	}
	return 0;
}

Rgb8 Source(const State &s, const Stop &stop)
{
	Rgb8 c = s.old;
	if (s.kind == Kind::Plate) {                                 // (on its black: the model then draws the edge)
		for (size_t i = 0; i < s.on.v.size(); i++) if (!s.on.v[i]) c.v[i * 3] = c.v[i * 3 + 1] = c.v[i * 3 + 2] = 0;
	} else if (s.on.Any(false)) {
		Rgb q = Floats(c);
		Spread(q, s.on, stop);
		c = Bytes(q);
	}
	Rgb8 o;
	o.Create(c.w + 2 * kBorder, c.h + 2 * kBorder);
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			const int sx = std::clamp(x - kBorder, 0, c.w - 1), sy = s.kind == Kind::Wrap ? ((y - kBorder) % c.h + c.h) % c.h : std::clamp(y - kBorder, 0, c.h - 1);
			std::copy(c.At(sx, sy), c.At(sx, sy) + 3, o.At(x, y));
		}
	return o;
}

Rgb8 OutlineSource(const State &s)
{
	Rgb8 o;
	o.Create(s.old.w + 2 * kBorder, s.old.h + 2 * kBorder);
	for (int y = 0; y < s.old.h; y++)
		for (int x = 0; x < s.old.w; x++) {
			const uint8_t *c = s.old.At(x, y), dark[3] = {40, 14, 6};
			if (Blue(c)) c = dark;
			std::copy(c, c + 3, o.At(x + kBorder, y + kBorder));
		}
	return o;
}

Rgb8 Half(const Rgb8 &a)
{
	Rgb q = Floats(a);
	for (Plane &c : q.c) {                                       // (whole numbers after each direction, as Pillow has them)
		c = Resize(c, a.w / 2, a.h, Filter::Lanczos);
		for (float &v : c.v) v = std::floor(std::clamp(v, 0.f, 255.f) + .5f);
		c = Resize(c, a.w / 2, a.h / 2, Filter::Lanczos);
		for (float &v : c.v) v = std::floor(std::clamp(v, 0.f, 255.f) + .5f);
	}
	return Bytes(q);
}

Rgb NoBorder(const Rgb8 &a, int z) { return Floats(Crop(a, kBorder * z, kBorder * z, a.w - kBorder * z, a.h - kBorder * z)); }

Rgb Blend(const Rgb8 &o, const Rgb8 &f, const Rgb8 &b, const Stop &stop, double *trusted)
{
	constexpr int z = 4;
	const int W = o.w * z, H = o.h * z;
	const Rgb old = Floats(o);
	// the slow difference of each colour, put back into both; kept small, enlarged a row at a time
	Rgb slow;
	Plane meanF(o.w, o.h), meanB(o.w, o.h);
	Rgb miss;
	for (int c = 0; c < 3; c++) {
		Plane q = old.c[c];
		const Plane bf = Shrunk(f, c, z), bb = Shrunk(b, c, z);
		for (size_t i = 0; i < q.v.size(); i++) q.v[i] -= bf.v[i];
		Gauss(q, 3, stop);
		for (size_t i = 0; i < q.v.size(); i++) meanF.v[i] += q.v[i] / 3;
		slow.c[c] = miss.c[c] = old.c[c];
		for (size_t i = 0; i < q.v.size(); i++) slow.c[c].v[i] = miss.c[c].v[i] = old.c[c].v[i] - bb.v[i];
		Gauss(slow.c[c], 3, stop);
		for (size_t i = 0; i < q.v.size(); i++) meanB.v[i] += slow.c[c].v[i] / 3;
		const RowsUp u(slow.c[c], z, stop);                      // what the slow model lost: against its picture with the colours put back
		std::vector<float> row((size_t)W);
		for (int Y = 0; Y < H; Y++) {
			if (!(Y & 127)) Check(stop);
			u.Row(Y, row.data());
			float *d = miss.c[c].Row(Y / z);
			for (int x = 0; x < W; x++) d[x / z] -= row[(size_t)x] / (z * z);
		}
	}
	// where the two models disagree, measured by the contrast there, detail is taken as invented
	Plane w(W, H), m(W, H), q2(W, H);
	{
		const RowsUp uf(meanF, z, stop), ub(meanB, z, stop);
		std::vector<float> rf((size_t)W), rb((size_t)W);
		for (int Y = 0; Y < H; Y++) {
			if (!(Y & 63)) Check(stop);
			uf.Row(Y, rf.data());
			ub.Row(Y, rb.data());
			const uint8_t *pf = f.At(0, Y), *pb = b.At(0, Y);
			float *dw = w.Row(Y), *dm = m.Row(Y), *dq = q2.Row(Y);
			for (int x = 0; x < W; x++, pf += 3, pb += 3) {
				const float yf = (float)(pf[0] + pf[1] + pf[2]) / 3 + rf[(size_t)x], yb = (float)(pb[0] + pb[1] + pb[2]) / 3 + rb[(size_t)x];
				dw[x] = (yf - yb) * (yf - yb);
				dm[x] = yb - 128;                                // (the spread does not depend on the level; so the numbers stay small)
				dq[x] = (yb - 128) * (yb - 128);
			}
		}
	}
	Gauss(w, 7, stop);
	Gauss(m, 7, stop);
	Gauss(q2, 7, stop);
	for (size_t i = 0; i < w.v.size(); i++) {
		const float contrast = std::sqrt(std::max(q2.v[i] - m.v[i] * m.v[i], 0.f));
		w.v[i] = std::clamp((.62f - std::sqrt(w.v[i]) / (contrast + 4)) / .32f, 0.f, 1.f);
	}
	m = q2 = Plane();
	Gauss(w, 5, stop);
	const int B = kBorder * z;
	Rgb out;
	double sum = 0;
	std::vector<float> r0((size_t)W), r1((size_t)W), r2((size_t)W);
	for (int c = 0; c < 3; c++) {
		out.c[c] = Plane(W - 2 * B, H - 2 * B);
		const RowsUp uo(old.c[c], z, stop), us(slow.c[c], z, stop), um(miss.c[c], z, stop);
		for (int Y = B; Y < H - B; Y++) {
			if (!(Y & 63)) Check(stop);
			uo.Row(Y, r0.data());
			us.Row(Y, r1.data());
			um.Row(Y, r2.data());
			const uint8_t *pb = b.At(B, Y) + c;
			const float *t = w.Row(Y);
			float *d = out.c[c].Row(Y - B);
			for (int x = B; x < W - B; x++, pb += 3) {
				const float v = *pb + r1[(size_t)x], a = t[x];
				d[x - B] = a * (v + .45f * r2[(size_t)x]) + (1 - a) * (.3f * v + .7f * r0[(size_t)x]);
				if (!c) sum += a;
			}
		}
	}
	if (trusted) *trusted = sum / ((double)(W - 2 * B) * (H - 2 * B));
	return out;
}

Made Finish(const State &s, Rgb raw, const Rgb8 *outline, const Stop &stop)
{
	Made o;
	const int z = s.z, W = s.old.w * z, H = s.old.h * z;
	if (s.disc) {
		o.rgb = std::move(raw);
		CleanDisc(s, o.rgb, o.alpha, stop);
		return o;
	}
	if (s.kind == Kind::Body) {                                  // Art::Put's round-ended body
		o.alpha = Plane(W, H);
		const double hw = (s.old.w - 5) / 2.0, hh = (s.old.h - 5) / 2.0;
		for (int Y = 0; Y < H; Y++)
			for (int X = 0; X < W; X++) {
				const double x = std::fabs((X + .5) / z - (s.old.w - 1) / 2.0) - hw + hh, y = std::fabs((Y + .5) / z - (s.old.h - 1) / 2.0);
				o.alpha.At(X, Y) = Ramp((hh - std::hypot(std::max(x, 0.0), y)) * z + .5);
			}
	} else if (s.kind == Kind::Watch && outline) {
		o.alpha = SharpCut(NoBorder(*outline, z), s.cut, z, stop);
		if (!s.down) {
			const Plane q = o.alpha;
			for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) o.alpha.At(x, y) = x + 2 * z < W && y + 2 * z < H ? q.At(x + 2 * z, y + 2 * z) : 0.f;
		}
	} else if (s.kind == Kind::Plate) {
		const Mask most = Dilate(s.on), least = Erode(s.on, 3);
		Mask bright(W, H);
		o.alpha = Plane(W, H);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++) {
				const double l = Light(raw.c[0].At(x, y), raw.c[1].At(x, y), raw.c[2].At(x, y));
				bright.At(x, y) = l > 60;
				o.alpha.At(x, y) = (l > 40 && most.At(x / z, y / z)) || least.At(x / z, y / z);
			}
		Gauss(o.alpha, 1, stop);
		for (float &q : o.alpha.v) q = Ramp((q - .5) * 2.4 + .5);
		bright = Erode(bright, 2);
		for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (least.At(x / z, y / z)) bright.At(x, y) = 1;
		Spread(raw, bright, stop);
	} else if (s.kind == Kind::Key || s.kind == Kind::Round) o.alpha = RoundShape(s.on, z, stop);
	else if (s.on.Any(false)) o.alpha = Smooth(s.on, z, s.kind != Kind::Plain && s.kind != Kind::Type ? .75 : .5, stop);
	o.rgb = std::move(raw);
	ColourBack(s, o.rgb, stop);
	return o;
}

double Loss(const State &s, const Rgb8 &big)
{
	double sum = 0;
	size_t n = 0;
	for (int c = 0; c < 3; c++) {
		const Plane q = Shrunk(big, c, s.z);
		for (size_t i = 0; i < q.v.size(); i++) if (s.on.v[i]) { sum += std::fabs(q.v[i] - s.old.v[i * 3 + (size_t)c]); n++; }
	}
	return n ? sum / (double)n : 0;
}

} // namespace hd
} // namespace pb
