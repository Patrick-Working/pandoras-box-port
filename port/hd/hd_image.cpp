// hd_image.cpp -- HDP1 (hd_image.h)
#include "hd_image.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace pb {
namespace hd {

double CoreSeconds()
{
#ifdef _WIN32
	FILETIME a, b, k, u;
	if (!GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) return 0;
	auto t = [](const FILETIME &f) { return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime) * 1e-7; };
	return t(k) + t(u);
#else
	timespec t{};
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
	return (double)t.tv_sec + t.tv_nsec * 1e-9;
#endif
}

// (the rest is part of the work's time, so it is in the time left too: not in RESTED)
void Save(const Stop &s)
{
	using Clock = std::chrono::steady_clock;
	static Clock::time_point last;                              // (one maker a process)
	static double used = 0, saved = 0;
	static bool begun = false;
	for (;;) {
		const auto now = Clock::now();
		const double dt = std::chrono::duration<double>(now - last).count();
		if (begun && dt < .02) return;
		const double c = CoreSeconds(), rate = s.thrift, most = s.burst;
		saved = begun ? std::min(most, saved + dt * rate - (c - used)) : most - c;   // (what the start took counts)
		begun = true;
		last = now;
		used = c;
		if (saved >= 0 || s.now || rate <= 0) return;
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
}

void Ease(const Stop &s, double worked)
{
	const auto t = std::chrono::steady_clock::now();
	auto gone = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); };
	while (!s.now && !s.pause && gone() < worked * s.warm) std::this_thread::sleep_for(std::chrono::milliseconds(50));
	s.rested = s.rested + gone();
}

void Rest(const Stop &s)
{
	const auto t = std::chrono::steady_clock::now();
	while (s.pause && !s.now) std::this_thread::sleep_for(std::chrono::milliseconds(50));
	const double d = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
	s.rested = s.rested + d;
	s.paused = s.paused + d;
}

Rgb Floats(const Rgb8 &a)
{
	Rgb o;
	for (int z = 0; z < 3; z++) {
		o.c[z] = Plane(a.w, a.h);
		for (size_t i = 0; i < o.c[z].v.size(); i++) o.c[z].v[i] = a.v[i * 3 + (size_t)z];
	}
	return o;
}

Rgb8 Bytes(const Rgb &a)
{
	Rgb8 o;
	o.Create(a.c[0].w, a.c[0].h);
	for (int z = 0; z < 3; z++)
		for (size_t i = 0; i < a.c[z].v.size(); i++) o.v[i * 3 + (size_t)z] = Round(a.c[z].v[i]);
	return o;
}

Rgb8 Crop(const Rgb8 &a, int x0, int y0, int x1, int y1)
{
	Rgb8 o;
	o.Create(x1 - x0, y1 - y0);
	for (int y = y0; y < y1; y++) std::copy(a.At(x0, y), a.At(x0, y) + (size_t)(x1 - x0) * 3, o.At(0, y - y0));
	return o;
}

namespace {
std::vector<float> Bell(double sigma)
{
	const int r = (int)(4 * sigma + .5);
	std::vector<double> k((size_t)r * 2 + 1);
	double sum = 0;
	for (int i = -r; i <= r; i++) sum += k[(size_t)(i + r)] = std::exp(-.5 * i * i / (sigma * sigma));
	std::vector<float> o;
	for (double q : k) o.push_back((float)(q / sum));
	return o;
}

int Mirror(int i, int n)                                         // d c b a | a b c d | d c b a
{
	const int m = 2 * n;
	i %= m;
	if (i < 0) i += m;
	return i < n ? i : m - 1 - i;
}

struct Weights { int n = 0; std::vector<int> first; std::vector<float> k; };   // N numbers for each place, from FIRST on

Weights Make(int in, int out, Filter f)
{
	const double scale = (double)in / out, wide = std::max(1.0, scale), reach = (f == Filter::Bicubic ? 2 : 3) * wide;
	auto at = [f](double x) {
		x = std::fabs(x);
		if (f == Filter::Lanczos) {
			if (x >= 3) return 0.0;
			if (x == 0) return 1.0;
			const double p = x * 3.14159265358979323846;
			return std::sin(p) / p * std::sin(p / 3) / (p / 3);
		}
		if (x < 1) return ((1.5 * x) - 2.5) * x * x + 1;
		return x < 2 ? (((x - 5) * x + 8) * x - 4) * -.5 : 0.0;
	};
	Weights w;
	w.n = (int)std::ceil(reach) * 2 + 1;
	w.k.assign((size_t)w.n * (size_t)out, 0);
	for (int i = 0; i < out; i++) {
		const double mid = (i + .5) * scale;
		const int a = std::max(0, (int)(mid - reach + .5)), b = std::min(in, (int)(mid + reach + .5));
		double sum = 0;
		std::vector<double> q;
		for (int x = a; x < b; x++) { q.push_back(at((x - mid + .5) / wide)); sum += q.back(); }
		for (size_t x = 0; x < q.size(); x++) w.k[(size_t)i * (size_t)w.n + x] = (float)(q[x] / sum);
		w.first.push_back(a);
	}
	return w;
}

Plane Wider(const Plane &a, int W, Filter f)
{
	const Weights w = Make(a.w, W, f);
	Plane o(W, a.h);
	for (int y = 0; y < a.h; y++) {
		const float *s = a.Row(y);
		float *d = o.Row(y);
		for (int x = 0; x < W; x++) {
			const float *k = &w.k[(size_t)x * (size_t)w.n];
			const int n = std::min(w.n, a.w - w.first[(size_t)x]);
			float q = 0;
			for (int i = 0; i < n; i++) q += k[i] * s[w.first[(size_t)x] + i];
			d[x] = q;
		}
	}
	return o;
}
} // namespace

void Gauss(Plane &a, double sigma, const Stop &stop, Edge edge)
{
	const std::vector<float> k = Bell(sigma);
	const int r = (int)k.size() / 2;
	if (a.w < 1 || a.h < 1) return;
	{	// down the columns, a row at a time
		Plane o(a.w, a.h);
		for (int y = 0; y < a.h; y++) {
			if (!(y & 63)) Check(stop);
			float *d = o.Row(y);
			for (int i = -r; i <= r; i++) {
				if (edge == Edge::Constant && (y + i < 0 || y + i >= a.h)) continue;
				const float *s = a.Row(Mirror(y + i, a.h)), q = k[(size_t)(i + r)];
				for (int x = 0; x < a.w; x++) d[x] += q * s[x];
			}
		}
		a.v.swap(o.v);
	}
	std::vector<float> row((size_t)(a.w + 2 * r));
	for (int y = 0; y < a.h; y++) {
		if (!(y & 63)) Check(stop);
		float *d = a.Row(y);
		for (int x = -r; x < a.w + r; x++) row[(size_t)(x + r)] = x >= 0 && x < a.w ? d[x] : edge == Edge::Constant ? 0.f : d[Mirror(x, a.w)];
		std::fill(d, d + a.w, 0.f);
		for (int i = 0; i <= 2 * r; i++) {
			const float *s = row.data() + i, q = k[(size_t)i];
			for (int x = 0; x < a.w; x++) d[x] += q * s[x];
		}
	}
}

void GaussWrapX(Plane &a, double sigma)
{
	const std::vector<float> k = Bell(sigma);
	const int r = (int)k.size() / 2;
	std::vector<float> row((size_t)a.w);
	for (int y = 0; y < a.h; y++) {
		float *d = a.Row(y);
		std::copy(d, d + a.w, row.begin());
		for (int x = 0; x < a.w; x++) {
			float q = 0;
			for (int i = -r; i <= r; i++) q += k[(size_t)(i + r)] * row[(size_t)(((x + i) % a.w + a.w) % a.w)];
			d[x] = q;
		}
	}
}

float Lookup(const Plane &a, double y, double x, bool nearest)
{
	if (nearest) { x = std::clamp(x, 0.0, (double)(a.w - 1)); y = std::clamp(y, 0.0, (double)(a.h - 1)); }
	else if (!(x >= 0 && y >= 0 && x <= a.w - 1 && y <= a.h - 1)) return 0;
	const int x0 = (int)x, y0 = (int)y, x1 = std::min(x0 + 1, a.w - 1), y1 = std::min(y0 + 1, a.h - 1);
	const double fx = x - x0, fy = y - y0;
	return (float)((a.At(x0, y0) * (1 - fx) + a.At(x1, y0) * fx) * (1 - fy) + (a.At(x0, y1) * (1 - fx) + a.At(x1, y1) * fx) * fy);
}

Plane Resize(const Plane &a, int W, int H, Filter f)
{
	const Plane b = Wider(a, W, f);
	const Weights w = Make(a.h, H, f);
	Plane o(W, H);
	for (int y = 0; y < H; y++) {
		float *d = o.Row(y);
		for (int i = 0; i < w.n && w.first[(size_t)y] + i < a.h; i++) {
			const float *s = b.Row(w.first[(size_t)y] + i), q = w.k[(size_t)y * (size_t)w.n + (size_t)i];
			if (q != 0) for (int x = 0; x < W; x++) d[x] += q * s[x];
		}
	}
	return o;
}

RowsUp::RowsUp(const Plane &a, int z, const Stop &stop) 
{
	Check(stop);
	m_wide = Wider(a, a.w * z, Filter::Bicubic);
	Weights w = Make(a.h, a.h * z, Filter::Bicubic);
	m_n = w.n;
	m_first = std::move(w.first);
	m_k = std::move(w.k);
}

void RowsUp::Row(int Y, float *out) const
{
	std::fill(out, out + m_wide.w, 0.f);
	for (int i = 0; i < m_n && m_first[(size_t)Y] + i < m_wide.h; i++) {
		const float q = m_k[(size_t)Y * (size_t)m_n + (size_t)i], *s = m_wide.Row(m_first[(size_t)Y] + i);
		if (q != 0) for (int x = 0; x < m_wide.w; x++) out[x] += q * s[x];
	}
}

Plane ZoomLinear(const Plane &a, int z, const Stop &stop)
{
	Plane o(a.w * z, a.h * z);
	std::vector<int> x0((size_t)o.w), x1((size_t)o.w);
	std::vector<float> fx((size_t)o.w);
	for (int x = 0; x < o.w; x++) {
		const double q = std::clamp((x + .5) / z - .5, 0.0, a.w - 1.0);
		x0[(size_t)x] = (int)q;
		x1[(size_t)x] = std::min((int)q + 1, a.w - 1);
		fx[(size_t)x] = (float)(q - (int)q);
	}
	for (int y = 0; y < o.h; y++) {
		if (!(y & 63)) Check(stop);
		const double q = std::clamp((y + .5) / z - .5, 0.0, a.h - 1.0);
		const float *p = a.Row((int)q), *r = a.Row(std::min((int)q + 1, a.h - 1)), fy = (float)(q - (int)q);
		float *d = o.Row(y);
		for (int x = 0; x < o.w; x++) {
			const size_t i = (size_t)x0[(size_t)x], j = (size_t)x1[(size_t)x];
			const float g = fx[(size_t)x];
			d[x] = (p[i] * (1 - g) + p[j] * g) * (1 - fy) + (r[i] * (1 - g) + r[j] * g) * fy;
		}
	}
	return o;
}

int Label(const Mask &on, bool eight, std::vector<int> &out, std::vector<int> &count)
{
	out.assign(on.v.size(), 0);
	count.assign(1, 0);
	std::vector<int> todo;
	for (size_t i = 0; i < on.v.size(); i++) {
		if (!on.v[i] || out[i]) continue;
		const int n = (int)count.size();
		count.push_back(0);
		out[i] = n;
		todo.push_back((int)i);
		while (!todo.empty()) {
			const int c = todo.back(), x = c % on.w, y = c / on.w;
			todo.pop_back();
			count[(size_t)n]++;
			for (int dy = -1; dy <= 1; dy++)
				for (int dx = -1; dx <= 1; dx++) {
					if ((!eight && dx && dy) || !on.In(x + dx, y + dy) || !on.At(x + dx, y + dy)) continue;
					int &q = out[(size_t)(c + dy * on.w + dx)];
					if (!q) { q = n; todo.push_back(c + dy * on.w + dx); }
				}
		}
	}
	return (int)count.size() - 1;
}

Mask Dilate(const Mask &a)
{
	Mask o = a;
	for (int y = 0; y < a.h; y++)
		for (int x = 0; x < a.w; x++)
			o.At(x, y) = a.At(x, y) || (x && a.At(x - 1, y)) || (y && a.At(x, y - 1)) || (x + 1 < a.w && a.At(x + 1, y)) || (y + 1 < a.h && a.At(x, y + 1));
	return o;
}

Mask Erode(const Mask &a, int n)
{
	Mask o(a.w, a.h);
	const int hi = n == 2 ? 0 : 1;
	for (int y = 0; y < a.h; y++)
		for (int x = 0; x < a.w; x++) {
			bool all = true;
			for (int j = -1; j <= hi && all; j++)
				for (int i = -1; i <= hi && all; i++) all = a.In(x + i, y + j) && a.At(x + i, y + j);
			o.At(x, y) = all;
		}
	return o;
}

void Spread(Rgb &a, const Mask &on, const Stop &stop)
{
	const int w = on.w, h = on.h;
	if (!on.Any(false) || !on.Any(true)) return;
	// the nearest solid pixel: in its column first, then along the row over the columns' parabolas (exact)
	std::vector<int> up((size_t)w * (size_t)h, -1);              // the row of the nearest solid pixel of the same column
	for (int x = 0; x < w; x++) {
		int last = -1;
		for (int y = 0; y < h; y++) { if (on.At(x, y)) last = y; up[(size_t)y * (size_t)w + (size_t)x] = last; }
		last = -1;
		for (int y = h - 1; y >= 0; y--) {
			if (on.At(x, y)) last = y;
			int &q = up[(size_t)y * (size_t)w + (size_t)x];
			if (last >= 0 && (q < 0 || last - y < y - q)) q = last;
		}
	}
	const Rgb old = a;
	std::vector<int> v((size_t)w);
	std::vector<double> from((size_t)w + 1);
	for (int y = 0; y < h; y++) {
		int n = 0;
		auto f = [&](int x) { const double d = y - up[(size_t)y * (size_t)w + (size_t)x]; return d * d; };
		for (int x = 0; x < w; x++) {
			if (up[(size_t)y * (size_t)w + (size_t)x] < 0) continue;
			double s = -1e30;
			while (n) {
				const int q = v[(size_t)n - 1];
				s = ((f(x) + (double)x * x) - (f(q) + (double)q * q)) / (2.0 * (x - q));
				if (s > from[(size_t)n - 1]) break;
				n--;
			}
			if (!n) s = -1e30;
			v[(size_t)n] = x;
			from[(size_t)n++] = s;
		}
		for (int x = 0, i = 0; x < w; x++) {
			while (i + 1 < n && from[(size_t)i + 1] < x) i++;
			const int sx = v[(size_t)i], sy = up[(size_t)y * (size_t)w + (size_t)sx];
			for (int z = 0; z < 3; z++) a.c[z].At(x, y) = old.c[z].At(sx, sy);
		}
	}
	for (int k = 0; k < 6; k++)
		for (Plane &p : a.c) {
			Check(stop);
			const Plane q = p;
			for (int y = 0; y < h; y++)
				for (int x = 0; x < w; x++) {
					if (on.At(x, y)) continue;                   // (these stay as they were)
					double s = 0;
					for (int j = -1; j <= 1; j++)
						for (int i = -1; i <= 1; i++) s += q.At(std::clamp(x + i, 0, w - 1), std::clamp(y + j, 0, h - 1));
					p.At(x, y) = (float)(s / 9);
				}
		}
}

} // namespace hd
} // namespace pb
