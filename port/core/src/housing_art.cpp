// housing_art.cpp -- WID1 (docs/PORT_WIDE.md): the pictures of the WIDE view's housing, version 1. See pb/housing_art.h.
#include "pb/housing_art.h"
#include "pb/font.h"
#include "pb/hdui.h"
#include "pb/surface.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace pb {
namespace housing {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSharp = 4;                                   // the scale of the screens in the file hdui
double Clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
uint8_t Byte(double v) { return (uint8_t)Clamp(v + 0.5, 0.0, 255.0); }
double Cover(double d) { return Clamp(0.5 - d, 0.0, 1.0); }   // the share of a pixel inside an edge D pixels away (negative = inside)

struct V { double x, y; };

double SegDist(V p, V a, V b)
{
	double bx = b.x - a.x, by = b.y - a.y, px = p.x - a.x, py = p.y - a.y, l = bx * bx + by * by;
	double t = l > 0 ? Clamp((px * bx + py * by) / l, 0, 1) : 0;
	return std::hypot(px - t * bx, py - t * by);
}

double PolyDist(V p, const V *v, int n)   // signed: negative inside
{
	double d = 1e9;
	bool in = false;
	for (int i = 0, j = n - 1; i < n; j = i++) {
		d = std::min(d, SegDist(p, v[j], v[i]));
		if ((v[i].y > p.y) != (v[j].y > p.y) && p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / (v[j].y - v[i].y) + v[i].x) in = !in;
	}
	return in ? -d : d;
}

double BoxDist(V p, V c, double hw, double hh, double r)   // a rounded box
{
	double x = std::fabs(p.x - c.x) - hw + r, y = std::fabs(p.y - c.y) - hh + r;
	return std::hypot(std::max(x, 0.0), std::max(y, 0.0)) + std::min(std::max(x, y), 0.0) - r;
}

// a bent arrow: the ring piece from A0 to A1 (degrees, y down) and its head at the end the arrow turns to
double ArcArrow(V p, double c, double r, double wd, double a0, double a1, bool cw)
{
	double x = p.x - c, y = p.y - c, rad = std::hypot(x, y), a = std::atan2(y, x) * 180 / kPi;
	while (a < a0) a += 360;
	double d = a <= a1 ? std::fabs(rad - (r - wd / 2)) - wd / 2 : 1e9;
	for (double e : {a0, a1}) {   // the ends (straight cuts: near enough to a round one at this size)
		double q = e * kPi / 180;
		if (a > a1) d = std::min(d, SegDist(p, V{c + (r - wd) * std::cos(q), c + (r - wd) * std::sin(q)}, V{c + r * std::cos(q), c + r * std::sin(q)}));
	}
	double q = (cw ? a1 : a0) * kPi / 180, m = r - wd / 2, s = cw ? 1 : -1, L = wd * 1.75;
	V t{-std::sin(q) * s, std::cos(q) * s}, n{std::cos(q), std::sin(q)}, h{c + m * std::cos(q), c + m * std::sin(q)};
	V tri[3] = {{h.x + t.x * L, h.y + t.y * L}, {h.x + n.x * L * .95, h.y + n.y * L * .95}, {h.x - n.x * L * .95, h.y - n.y * L * .95}};
	return std::min(d, PolyDist(p, tri, 3));
}

// the distance (pixels) of a point to a sign drawn N pixels wide
double SignDist(Sign k, V p, double n)
{
	double c = n / 2, w = n * .085, d = 1e9;
	auto poly = [&](std::initializer_list<V> v) { d = std::min(d, PolyDist(p, v.begin(), (int)v.size())); };
	auto box = [&](double cx, double cy, double hw, double hh, double r) { d = std::min(d, BoxDist(p, V{cx, cy}, hw, hh, r)); };
	auto line = [&](V a, V b, double wd) { d = std::min(d, SegDist(p, a, b) - wd / 2); };
	switch (k) {
	case Sign::Cw: return ArcArrow(p, c, n * .29, w, -200, 55, true);
	case Sign::Ccw: return ArcArrow(p, c, n * .29, w, 125, 380, false);
	case Sign::FlipH:
		for (double s : {-1.0, 1.0}) poly({{c + s * n * .30, c}, {c + s * n * .13, c - n * .17}, {c + s * n * .13, c + n * .17}});
		box(c, c, n * .15, w * .55, 0);
		break;
	case Sign::FlipV:
		for (double s : {-1.0, 1.0}) poly({{c, c + s * n * .30}, {c - n * .17, c + s * n * .13}, {c + n * .17, c + s * n * .13}});
		box(c, c, w * .55, n * .15, 0);
		break;
	case Sign::Zoom: {
		double r = n * .18, q = c - n * .06;
		d = std::fabs(std::hypot(p.x - q, p.y - q) - (r - w / 2)) - w / 2;
		line({q + r * .75, q + r * .75}, {c + n * .25, c + n * .25}, w * 1.45);
		break;
	}
	case Sign::Back: poly({{c - n * .21, c}, {c + n * .13, c - n * .22}, {c + n * .13, c + n * .22}}); break;
	case Sign::Menu:
		for (int q = -1; q <= 1; q++) box(c, c + q * n * .135, n * .2, w * .42, w * .4);
		break;
	case Sign::Left: case Sign::Right: {   // look round the corner: a triangle and a post behind it
		double s = k == Sign::Right ? 1 : -1;
		poly({{c + s * n * .27, c}, {c + s * n * .02, c - n * .19}, {c + s * n * .02, c + n * .19}});
		box(c - s * n * .1, c, w * .5, n * .19, 0);
		box(c - s * n * .22, c, w * .5, n * .19, 0);
		break;
	}
	case Sign::Grid:
		for (int q = -1; q <= 1; q++) {
			box(c + q * n * .15, c, w * .32, n * .24, 0);
			box(c, c + q * n * .15, n * .24, w * .32, 0);
		}
		break;
	case Sign::Slow: case Sign::Normal: {   // an hourglass; a running triangle
		if (k == Sign::Normal) {
			poly({{c + n * .22, c}, {c - n * .13, c - n * .21}, {c - n * .13, c + n * .21}});
			break;
		}
		poly({{c - n * .17, c - n * .22}, {c + n * .17, c - n * .22}, {c, c + n * .02}});
		poly({{c - n * .17, c + n * .22}, {c + n * .17, c + n * .22}, {c, c - n * .02}});
		box(c, c - n * .23, n * .2, w * .35, 0);
		box(c, c + n * .23, n * .2, w * .35, 0);
		break;
	}
	case Sign::Remove:
		line({c - n * .17, c - n * .17}, {c + n * .17, c + n * .17}, w * 1.25);
		line({c + n * .17, c - n * .17}, {c - n * .17, c + n * .17}, w * 1.25);
		break;
	case Sign::Blue: case Sign::Yellow: case Sign::Red: case Sign::Green: return std::hypot(p.x - c, p.y - c) - n * .25;
	case Sign::Eraser: {   // a rubber lying aslant, its band cut out
		double q = kPi / 5, x = (p.x - c) * std::cos(q) - (p.y - c) * std::sin(q), y = (p.x - c) * std::sin(q) + (p.y - c) * std::cos(q);
		d = BoxDist(V{x, y}, V{0, 0}, n * .25, n * .13, n * .03);
		return std::max(d, w * .22 - std::fabs(x + n * .08));
	}
	case Sign::Undo: {   // PAN1: back to the left over the top, open below: neither Restart's circle nor the arrows that turn
		const double cy = c + n * .045, r = n * .18, wd = n * .072, top = cy - r;
		double a = std::atan2(p.y - cy, p.x - c) * 180 / kPi;
		if (a < -90) a += 360;
		d = a <= 120 ? std::fabs(std::hypot(p.x - c, p.y - cy) - r) - wd / 2 : 1e9;
		const double q = 120 * kPi / 180;
		d = std::min(d, SegDist(p, V{c + (r - wd / 2) * std::cos(q), cy + (r - wd / 2) * std::sin(q)}, V{c + (r + wd / 2) * std::cos(q), cy + (r + wd / 2) * std::sin(q)}));
		d = std::min(d, BoxDist(p, V{c - n * .075, top}, n * .08, wd / 2, 0));
		poly({{c - n * .29, top}, {c - n * .12, top - n * .13}, {c - n * .12, top + n * .13}});
		break;
	}
	case Sign::Pause:
		for (double q : {-1.0, 1.0}) box(c + q * n * .1, c, w * .62, n * .2, 0);
		break;
	case Sign::Hint: {   // a lamp
		d = std::hypot(p.x - c, p.y - (c - n * .07)) - n * .17;
		box(c, c + n * .15, n * .075, w * .3, 0);
		box(c, c + n * .225, n * .06, w * .25, 0);
		break;
	}
	case Sign::Help: break;   // a letter: Art::Button
	}
	return d;
}

bool PaintOf(Sign k, double rgb[3])   // the four colours of Find and Fill
{
	switch (k) {
	case Sign::Blue: rgb[0] = 40; rgb[1] = 74; rgb[2] = 200; return true;
	case Sign::Yellow: rgb[0] = 238; rgb[1] = 206; rgb[2] = 40; return true;
	case Sign::Red: rgb[0] = 196; rgb[1] = 30; rgb[2] = 26; return true;
	case Sign::Green: rgb[0] = 36; rgb[1] = 140; rgb[2] = 48; return true;
	default: return false;
	}
}

// ---------------------------------------------------------------- text
// The game's text look (a setting) may be without grey levels. The housing's text is drawn four times larger in single pixels and brought
// down, so it is smooth in both looks and the game's setting is not touched.
constexpr int kTextOver = 4;

std::shared_ptr<font::Realized> FontOf(double size)
{
	font::Request r;
	r.height = -(int32_t)std::max(4.0, std::floor(size * kTextOver + 0.5));
	r.weight = 0;
	r.faceName = "Book Antiqua";
	return font::Realize(r);
}

// the coverage of a line (0 .. 1) with its left edge at x0, baseline row BASE of the mask
struct Mask {
	int w = 0, h = 0;
	std::vector<float> v;
	double At(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.0 : v[(size_t)y * (size_t)w + (size_t)x]; }
	double Bi(double x, double y) const
	{
		int ix = (int)std::floor(x), iy = (int)std::floor(y);
		double fx = x - ix, fy = y - iy;
		return (At(ix, iy) * (1 - fx) + At(ix + 1, iy) * fx) * (1 - fy) + (At(ix, iy + 1) * (1 - fx) + At(ix + 1, iy + 1) * fx) * fy;
	}
};

// S drawn so that its pen starts at (fx, fy) (parts of a pixel) of the mask's pixel (padX, padTop)
Mask LineMask(const std::string &s, double size, double fx, double fy, int &padX, int &padTop)
{
	Mask m;
	auto f = FontOf(size);
	padX = 4;
	padTop = (int)(size * 1.3) + 3;
	if (!f || s.empty()) return m;
	double adv = 0;
	for (unsigned char c : s) adv += f->Advance(c);
	m.w = (int)(adv / kTextOver) + 2 * padX + 3;
	m.h = padTop + (int)(size * .6) + 4;
	if (m.w > 8192 || m.h > 4096) { m = Mask(); return m; }
	m.v.assign((size_t)m.w * (size_t)m.h, 0.f);
	int ox = (int)std::floor((padX + fx) * kTextOver + 0.5), oy = (int)std::floor((padTop + fy) * kTextOver + 0.5);
	const float one = 1.f / (kTextOver * kTextOver);
	for (unsigned char c : s) {
		const font::Glyph &g = f->GlyphOf(c, false);
		for (int y = 0; y < g.rows; y++)
			for (int x = 0; x < g.width; x++)
				if (g.coverage[(size_t)y * (size_t)g.width + (size_t)x] > 7) {
					int px = ox + g.left + x, py = oy - g.top + y;
					if (px < 0 || py < 0) continue;
					px /= kTextOver; py /= kTextOver;
					if (px < m.w && py < m.h) m.v[(size_t)py * (size_t)m.w + (size_t)px] += one;
				}
		ox += f->Advance(c);
	}
	for (float &q : m.v) q = std::min(q, 1.f);
	return m;
}

void Mix(uint8_t *d, double r, double g, double b, double a)   // colour over a pixel with straight alpha
{
	if (a <= 0) return;
	double da = d[3] / 255.0, oa = a + da * (1 - a);
	double c[3] = {r, g, b};
	for (int i = 0; i < 3; i++) d[i] = Byte((c[i] * a + d[i] * da * (1 - a)) / oa);
	d[3] = Byte(oa * 255);
}

} // namespace

// ================================================================ Picture
void Picture::Create(int width, int height, uint32_t rgba)
{
	w = h = 0;
	px.clear();
	if (width < 1 || height < 1 || width > 16384 || height > 16384) return;
	w = width;
	h = height;
	px.resize((size_t)w * (size_t)h * 4);
	for (size_t i = 0; i < px.size(); i += 4) {
		px[i] = (uint8_t)(rgba >> 24);
		px[i + 1] = (uint8_t)(rgba >> 16);
		px[i + 2] = (uint8_t)(rgba >> 8);
		px[i + 3] = (uint8_t)rgba;
	}
}

void Picture::Blend(const Picture &src, int x, int y)
{
	for (int j = std::max(0, -y); j < src.h && y + j < h; j++)
		for (int i = std::max(0, -x); i < src.w && x + i < w; i++) {
			const uint8_t *s = src.At(i, j);
			if (s[3] == 255) std::copy(s, s + 4, At(x + i, y + j));
			else if (s[3]) Mix(At(x + i, y + j), s[0], s[1], s[2], s[3] / 255.0);
		}
}

// ================================================================ the disc's pictures
struct Art::Rgb {
	int w = 0, h = 0;
	std::vector<float> v;
	void Create(int a, int b, float r = 0, float g = 0, float bl = 0)
	{
		w = std::max(1, a);
		h = std::max(1, b);
		v.resize((size_t)w * (size_t)h * 3);
		for (size_t i = 0; i < v.size(); i += 3) { v[i] = r; v[i + 1] = g; v[i + 2] = bl; }
	}
	float *At(int x, int y) { return v.data() + ((size_t)y * (size_t)w + (size_t)x) * 3; }
	const float *At(int x, int y) const { return v.data() + ((size_t)y * (size_t)w + (size_t)x) * 3; }
};

struct Art::Faces {
	bool ok = false;
	int x = 0, y = 0;                       // the box in the button's picture
	Rgb f[4], a[4];                         // the box alone: colours (spread under the transparent part), outline (0 or 1)
	int sharp[4] = {-1, -1, -1, -1};        // (HDU1) the same picture in the file hdui
};

struct Art::Parts {
	Rgb post, wood, plate, rails[2][4];   // rails: 0 top and 1 bottom of the screen's left end, 2 top and 3 bottom of its right end
	Rgb gold, menu;
	// HDU1: which pictures of the file the pieces come from (the main menu, the rails' two), the pieces kSharp times the size, whether they were looked for
	int screen[3] = {-1, -1, -1};
	bool cut[3] = {false, false, false};
	Rgb large[3];                           // post, wood, plate
	Rgb largeRails[2][4];
	std::map<int, Faces> faces;
};

Art::Art() : m(new Parts) {}
Art::~Art() { delete m; }

bool Art::Fetch(Rgb &out, const char *name, Directory *dir, int minW, int minH)
{
	out = Rgb();
	if (!dir) return false;
	try {
		Surface s;
		if (!s.Load(name, dir) || !s.HasPixels() || s.Width() < minW || s.Height() < minH || s.Width() > 8192 || s.Height() > 8192) return false;
		// a damaged head: lines longer than the file's own line length would be read past its end (LoadRim takes the numbers as they are)
		const int depth = s.Depth();
		if ((depth != 16 && depth != 24) || std::abs((int64_t)s.Pitch()) * 8 < (int64_t)s.Width() * depth) return false;
		out.Create(s.Width(), s.Height());
		for (int y = 0; y < out.h; y++)
			for (int x = 0; x < out.w; x++) {
				ColorRef c = s.GetPixel((uint32_t)x, y);
				float *d = out.At(x, y);
				d[0] = (float)RedOf(c); d[1] = (float)GreenOf(c); d[2] = (float)BlueOf(c);
			}
	} catch (const std::exception &) {   // (a picture too large for this machine, a damaged stream: as if it were not there)
		out = Rgb();
		return false;
	}
	return true;
}

Art::Rgb Art::Crop(const Rgb &s, int x0, int y0, int x1, int y1)
{
	Rgb o;
	o.Create(x1 - x0, y1 - y0);
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			const float *p = s.At(std::min(s.w - 1, std::max(0, x0 + x)), std::min(s.h - 1, std::max(0, y0 + y)));
			std::copy(p, p + 3, o.At(x, y));
		}
	return o;
}

// Lanczos (three lobes; widened when it shrinks), one direction after the other
Art::Rgb Art::Resize(const Rgb &s, int w, int h, bool soft)
{
	w = std::max(1, w);
	h = std::max(1, h);
	auto pass = [soft](const Rgb &a, int n, bool across) {
		Rgb o;
		o.Create(across ? n : a.w, across ? a.h : n);
		int len = across ? a.w : a.h;
		double step = (double)len / n, f = std::max(1.0, step);
		std::vector<double> k;
		for (int i = 0; i < n; i++) {
			double c = (i + 0.5) * step - 0.5;
			int lo = (int)std::ceil(c - 3 * f), hi = (int)std::floor(c + 3 * f);
			k.assign((size_t)(hi - lo + 1), 0);
			double sum = 0;
			for (int j = lo; j <= hi; j++) {
				double t = (j - c) / f, u = t * kPi;
				double q = std::fabs(t) < 1e-9 ? 1 : std::fabs(t) >= 3 ? 0 : 3 * std::sin(u) * std::sin(u / 3) / (u * u);
				if (soft) {
					const double v = std::fabs(t);
					q = v < 1 ? 2 / 3.0 - v * v + v * v * v / 2 : v < 2 ? (2 - v) * (2 - v) * (2 - v) / 6 : 0;
				}
				k[(size_t)(j - lo)] = q;
				sum += q;
			}
			int other = across ? a.h : a.w;
			for (int q = 0; q < other; q++) {
				double r[3] = {0, 0, 0};
				for (int j = lo; j <= hi; j++) {
					int at = std::min(len - 1, std::max(0, j));
					const float *p = across ? a.At(at, q) : a.At(q, at);
					double e = k[(size_t)(j - lo)];
					r[0] += p[0] * e; r[1] += p[1] * e; r[2] += p[2] * e;
				}
				float *d = across ? o.At(i, q) : o.At(q, i);
				for (int z = 0; z < 3; z++) d[z] = (float)Clamp(r[z] / sum, 0, 255);
			}
		}
		return o;
	};
	Rgb r = w == s.w ? s : pass(s, w, true);
	return h == r.h ? r : pass(r, h, false);
}

Art::Rgb Art::Join(const Rgb &s, int w, int z)
{
	if (s.w < w) return Resize(s, w, s.h);
	if (s.w == w) return s;
	if (w < 24 * z) return Crop(s, 0, 0, w, s.h);
	int a = w / 2 + 6 * z, b = w - a + 12 * z;
	Rgb o = Crop(s, 0, 0, w, s.h), r = Crop(s, s.w - b, 0, s.w, s.h);
	for (int y = 0; y < s.h; y++)
		for (int x = 0; x < b; x++) {
			double t = Clamp((x + 1) / (13.0 * z), 0, 1);
			float *d = o.At(w - b + x, y);
			const float *p = r.At(x, y);
			for (int z = 0; z < 3; z++) d[z] = (float)(d[z] * (1 - t) + p[z] * t);
		}
	return o;
}

void Art::Mirror(Rgb &s)
{
	for (int y = 0; y < s.h; y++)
		for (int x = 0; x < s.w / 2; x++) std::swap_ranges(s.At(x, y), s.At(x, y) + 3, s.At(s.w - 1 - x, y));
}

void Art::Paste(Rgb &d, const Rgb &s, int x, int y)
{
	for (int j = std::max(0, -y); j < s.h && y + j < d.h; j++)
		for (int i = std::max(0, -x); i < s.w && x + i < d.w; i++) std::copy(s.At(i, j), s.At(i, j) + 3, d.At(x + i, y + j));
}

void Art::Load(Directory *dir)
{
	m_missing = 0;
	*m = Parts();
	Rgb a;
	if (Fetch(a, "100.RIM", dir, 800, 600)) {   // the main menu
		m->post = Resize(Crop(a, 746, 42, 800, 557), (int)kPost, 540);
		m->wood = Crop(a, 502, 362, 745, 512);
		m->plate = Crop(a, 516, 77, 732, 325);
		m->screen[0] = SharpOf(a, false);
	} else m_missing |= kWood;
	for (int i = 0; i < 2; i++) {   // the rails that run through every screen, at the heights the screens have them; two kinds
		if (!Fetch(a, i ? "400.RIM" : "300.RIM", dir, 800, 600)) { m_missing |= kRails; continue; }
		m->screen[1 + i] = SharpOf(a, false);
		m->rails[i][0] = Crop(a, 0, 0, 290, 42);
		m->rails[i][1] = Crop(a, 0, 582, 290, 600);
		m->rails[i][2] = Crop(a, 510, 0, 800, 42);
		m->rails[i][3] = Crop(a, 510, 582, 800, 600);
		if (!i) {
			static const struct { int key; const char *name; int x, y, w, h; } nav[] = {{0x36, "54B.RIM", 704, 6, 27, 26}, {0x34, "52B.RIM", 737, 6, 27, 26},
				{0x32, "50B.RIM", 770, 6, 27, 26}, {0x12f, "303B.RIM", 750, 55, 38, 46}, {0x133, "307B.RIM", 751, 179, 37, 37},
				{0x130, "304B.RIM", 748, 117, 43, 43}, {0x132, "306B.RIM", 752, 233, 37, 46}};
			for (const auto &n : nav) {
				Rgb s, f[4];
				m->faces[n.key];                             // (looked for)
				if (!Fetch(s, n.name, dir, 4 * n.w, n.h) || s.w != 4 * n.w || s.h != n.h) { m_missing |= kNav; continue; }
				for (int k = 0; k < 4; k++) f[k] = Crop(s, k * n.w, 0, k * n.w + n.w, n.h);
				Put(n.key, f, true, false);
			}
		}
	}
	for (int i = 0; i < 2; i++)
		if (m->rails[i][0].v.empty())
			for (int k = 0; k < 4; k++) m->rails[i][k] = m->rails[1 - i][k];
	if (Fetch(a, "900.RIM", dir, 482, 468)) m->menu = Crop(a, 0, 0, 482, 468);
	if (Fetch(a, "704B.RIM", dir, 588, 31)) {                   // the bare plate, four states side by side on black
		Rgb f[4];
		for (int k = 0; k < 4; k++) {
			Rgb &q = f[k] = Crop(a, k * 147, 0, k * 147 + 147, 31);
			std::vector<std::pair<int, int>> todo;
			auto dark = [&](int x, int y) { const float *c = q.At(x, y); return c[0] * .3f + c[1] * .6f + c[2] * .1f < 24; };
			auto visit = [&](int x, int y) {
				if (x < 0 || y < 0 || x >= q.w || y >= q.h || !dark(x, y)) return;
				q.At(x, y)[0] = q.At(x, y)[1] = 0;
				q.At(x, y)[2] = 255;                            // (seen: 25 and more, not dark)
				todo.push_back({x, y});
			};
			for (int x = 0; x < q.w; x++) { visit(x, 0); visit(x, q.h - 1); }
			for (int y = 0; y < q.h; y++) { visit(0, y); visit(q.w - 1, y); }
			while (!todo.empty()) {
				const auto c = todo.back();
				todo.pop_back();
				visit(c.first - 1, c.second); visit(c.first + 1, c.second); visit(c.first, c.second - 1); visit(c.first, c.second + 1);
			}
		}
		Put(kPlateKey, f, false, false);
	}
	if (Fetch(a, "GOLDTILE.RIM", dir, 8, 8)) {
		double mean[3] = {0, 0, 0};
		for (size_t i = 0; i < a.v.size(); i++) mean[i % 3] += a.v[i];
		for (double &q : mean) q = std::max(1.0, q / ((double)a.w * a.h));
		for (size_t i = 0; i < a.v.size(); i++) a.v[i] = (float)std::pow(a.v[i] / mean[i % 3], .8);
		m->gold = a;
	} else m_missing |= kGold;
}

double Art::PlateWidth(double units)
{
	return HasPlate(units) ? std::min(216.0, std::floor(units + .5) - kPost - 16) : 0;
}

Picture Art::Panel(bool left, double units, int pxW, int pxH, bool plate, int rails, double postWidth) const
{
	Picture out;
	units = std::min(units, kMaxSide);
	int w = (int)std::floor(units + 0.5);
	if (w < 1 || pxW < 1 || pxH < 1) return out;
	const bool sharp = SharpParts(rails == 1);
	const int Z = sharp ? kSharp : 1;                           // (HDU1: with the sharp pieces everything is this much larger)
	const Rgb &aPost = sharp ? m->large[0] : m->post, &aWood = sharp ? m->large[1] : m->wood, &aPlate = sharp ? m->large[2] : m->plate;
	Rgb o;   // built at one pixel a unit, as a RIGHT side (the post at the outer = right edge), then mirrored for the left
	o.Create(w * Z, 600 * Z, 30, 11, 5);
	int post = std::min(w, (int)(std::min(kPost, std::max(0.0, postWidth)) + .5)), d = w - post;
	if (!aWood.v.empty()) {
		if (d > 0) {
			const Rgb &tile = aWood;
			Rgb col;
			col.Create(tile.w, 544 * Z);
			for (int y = 0; y < col.h; y++) {   // the door's wood, every second piece upside down so that the ends meet
				int k = y / tile.h, q = y % tile.h;
				const float *s = tile.At(0, k % 2 ? tile.h - 1 - q : q);
				std::copy(s, s + tile.w * 3, col.At(0, y));
			}
			Rgb door = Join(col, d * Z, Z);
			for (int y = 0; y < door.h; y++)
				for (int x = 0; x < door.w; x++) {
					auto edge = [Z](double q) { return 0.35 + 0.65 * std::pow(Clamp(q / (16.0 * Z), 0, 1), .7); };
					double e = edge(std::min(x, door.w - 1 - x)) * edge(std::min(y, door.h - 1 - y));
					float *p = door.At(x, y);
					for (int z = 0; z < 3; z++) p[z] = (float)(p[z] * e);
				}
			Paste(o, door, 0, 40 * Z);
			if (plate && HasPlate(units)) {
				int bw = (int)PlateWidth(units);
				Paste(o, Join(aPlate, bw * Z, Z), (d - bw) / 2 * Z, (int)kPlateTop * Z);
			}
		}
		if (post > 0) Paste(o, post < (int)kPost ? Crop(aPost, ((int)kPost - post) * Z, 0, (int)kPost * Z, aPost.h) : aPost, d * Z, 42 * Z);
	}
	if (left) Mirror(o);
	const Rgb *rail = (sharp ? m->largeRails : m->rails)[rails == 1];
	if (!rail[0].v.empty()) {
		const Rgb &t = rail[left ? 0 : 2], &b = rail[left ? 1 : 3];
		// each rail goes on as the mirror image of the game's own from the join outwards: no step in light or grain there (and back again
		// where the piece ends)
		auto cut = [&](const Rgb &r) {
			Rgb q;
			q.Create(w * Z, r.h);
			for (int x = 0; x < q.w; x++) {
				const int k = x % (2 * r.w), in = k < r.w ? k : 2 * r.w - 1 - k;   // X pixels from the join
				for (int y = 0; y < r.h; y++) {
					const float *p = r.At(left ? in : r.w - 1 - in, y);
					std::copy(p, p + 3, q.At(left ? q.w - 1 - x : x, y));
				}
			}
			return q;
		};
		Paste(o, cut(t), 0, 0);
		Paste(o, cut(b), 0, 582 * Z);
	}
	o = sharp ? Shrink(o, pxW, pxH) : Resize(o, pxW, pxH);
	// a soft dark joint, 7 units wide, where the game's picture meets the panel
	const bool none = rails == 2;                              // no rails there: a wider, darker one over the whole height
	double s = pxH / kUnitsHigh, j = (none ? 22 : 7) * s;
	for (int y = none ? 0 : (int)(42 * s); y < (none ? pxH : (int)(582 * s)); y++)
		for (int k = 0; k < (int)j && k < pxW; k++) {
			double a = 1 - (none ? .85 : 120 / 255.0) * (1 - k / j) * (1 - k / j);
			float *p = o.At(left ? pxW - 1 - k : k, y);
			for (int z = 0; z < 3; z++) p[z] = (float)(p[z] * a);
		}
	out.Create(pxW, pxH, 255);
	for (size_t i = 0, n = (size_t)pxW * (size_t)pxH; i < n; i++)
		for (size_t z = 0; z < 3; z++) out.px[i * 4 + z] = Byte(o.v[i * 3 + z]);
	return out;
}

Picture Art::MenuBox(int pxW, int pxH) const
{
	Picture o;
	if (pxW < 8 || pxH < 8 || pxW > 4096 || pxH > 4096) return o;
	o.Create(pxW, pxH, 0x2a0e06ff);
	if (m->menu.v.empty()) {                                    // (missing: a plain board with a copper edge)
		const int e = std::max(1, pxW / 160);
		for (int y = 0; y < pxH; y++)
			for (int x = 0; x < pxW; x++)
				if (x < e || y < e || x >= pxW - e || y >= pxH - e) { uint8_t *p = o.At(x, y); p[0] = 206; p[1] = 126; p[2] = 58; }
		return o;
	}
	Rgb r;
	const int was = std::min(pxH, (int)((double)pxW * m->menu.h / m->menu.w + .5));   // (the disc's own shape; UIX1: what the box is higher goes into the plain wood)
	if (!Large(m->menu, pxW, was, r)) r = Resize(m->menu, pxW, was);
	if (was < pxH) {                                            // there and back and on, twice: no step in the grain
		Rgb q;
		q.Create(pxW, pxH, 3);
		const int back = (pxH - was) / 2, at = (int)(was * .62);
		for (int y = 0; y < pxH; y++) {
			const int from = y < at ? y : y < at + back ? 2 * at - 1 - y : std::min(was - 1, y - 2 * back);
			std::copy(r.At(0, from), r.At(0, from) + 3 * pxW, q.At(0, y));
		}
		r = q;
	}
	for (int y = 0; y < pxH; y++)
		for (int x = 0; x < pxW; x++)
			for (int z = 0; z < 3; z++) o.At(x, y)[z] = Byte(r.At(x, y)[z]);
	return o;
}

Picture Art::Button(int diam, Sign sign, Look look) const
{
	Picture o;
	if (diam < 8 || diam > 2048) return o;
	const bool down = look == Look::Pressed, lit = look == Look::Lit;
	const int pad = ButtonPad(diam), T = diam + 2 * pad;
	const double n = diam, c = T / 2.0, r = n / 2, off = down ? 0 : n * .055, cc = c - off * .3, fr = r * .95;
	const bool gold = !m->gold.v.empty();
	Rgb tex;
	if (gold) tex = Resize(m->gold, std::max(8, (int)(115 * n / 155)), std::max(8, (int)(115 * n / 155)));
	// the sign, once, as a mask of the whole picture
	Mask g;
	g.w = g.h = T;
	g.v.assign((size_t)T * (size_t)T, 0.f);
	const double gx = cc - n / 2;
	if (sign == Sign::Help) {
		int px, py;
		double size = n * .66, wd = TextWidth("?", size), bx = cc - wd / 2, by = cc + size * .33;
		Mask t = LineMask("?", size, bx - std::floor(bx), by - std::floor(by), px, py);
		for (int y = 0; y < t.h; y++)
			for (int x = 0; x < t.w; x++) {
				int X = x + (int)std::floor(bx) - px, Y = y + (int)std::floor(by) - py;
				if (X >= 0 && Y >= 0 && X < T && Y < T) g.v[(size_t)Y * (size_t)T + (size_t)X] = (float)t.At(x, y);
			}
	} else {
		for (int y = 0; y < T; y++)
			for (int x = 0; x < T; x++) g.v[(size_t)y * (size_t)T + (size_t)x] = (float)Cover(SignDist(sign, V{x + .5 - gx, y + .5 - gx}, n));
	}
	double paint[3];
	const bool painted = PaintOf(sign, paint);
	const double e = std::max(2.0, n * 3 / 75) / 3;
	o.Create(T, T, 0);
	for (int y = 0; y < T; y++)
		for (int x = 0; x < T; x++) {
			uint8_t *p = o.At(x, y);
			const double X = x + .5, Y = y + .5;
			auto dist = [&](double cx, double cy) { return std::hypot(X - cx, Y - cy); };
			// the shadow on the wood, the lower right
			double sh = dist(c + n * .06, c + n * .07) - r * 1.02;
			Mix(p, 10, 2, 0, .8 * .5 * std::erfc(sh / (n * .045 * 1.41421356)));
			if (lit) Mix(p, 255, 196, 84, .85 * .5 * std::erfc((dist(c, c) - r * 1.07) / (n * .035 * 1.41421356)));   // the tool in use glows
			Mix(p, 52, 18, 6, Cover(dist(c, c) - r * 1.05));
			if (dist(c, c) > r * 1.05 + 2) continue;
			for (int i = 0; i < 14; i++) {   // the side: from the lower right edge up to the face
				double q = 1 - i / 13.0, t = 1 - q, w = c + off * q - off * .3;
				Mix(p, (int)(92 + 70 * t), (int)(36 + 42 * t), (int)(10 + 16 * t), Cover(dist(w, w) - r * .95));
			}
			// the face: copper with the light from the upper left, a raised ring and a groove inside it
			double ux = (X - cc) / fr, uy = (Y - cc) / fr, rad = std::hypot(ux, uy), li = Clamp(-(ux + uy) * .42, -1, 1);
			double ring = std::exp(-((rad - .93) / .05) * ((rad - .93) / .05)), groove = std::exp(-((rad - .83) / .028) * ((rad - .83) / .028));
			double lift = 1 + li * .34 + ring * (.16 + li * .75) - groove * (.26 + li * .25);
			if (down) lift *= .8;
			if (lit) lift *= 1.16;
			static const double base[3] = {226 * 1.04, 142, 58 * .95};
			double col[3];
			for (int z = 0; z < 3; z++) col[z] = Clamp(base[z] * (gold ? tex.At(x % tex.w, y % tex.h)[z] : 1.0) * lift, 0, 255);
			Mix(p, col[0], col[1], col[2], Cover(dist(cc, cc) - fr));
			// the sign, cut in: a light edge at the lower right, dark metal, lighter where the light reaches the ground of the cut
			double at = g.At(x, y);
			Mix(p, 255, 214, 140, .75 * g.Bi(x - e, y - e));
			if (painted) {
				double sl = 1 - .22 * (ux + uy);
				Mix(p, 104, 44, 10, at);
				Mix(p, Clamp(paint[0] * sl, 0, 255), Clamp(paint[1] * sl, 0, 255), Clamp(paint[2] * sl, 0, 255), Cover(dist(cc, cc) - (n * .25 - std::max(1.0, e))));
			} else {
				Mix(p, 104, 44, 10, at);
				Mix(p, 140, 66, 20, at * g.Bi(x - e * 1.4, y - e * 1.4));
			}
		}
	return o;
}

// ================================================================ the game's own buttons, enlarged
// WOOD: what lies under the button in the game's picture (the strips have it round the button); BODY: a round-ended body in wood of its own
// ALN1 (the owner, 2026-12-24: the edges round the shadows do not match the wood): the game's pictures bring their shadow along, on a piece of the
// lighter wood they were painted for. Only the button is kept (Face draws a soft shadow of ours on whatever lies under it):
// the copper discs (Menu, Back, Help, the tray arrows) by their shape, a circle with its side to the lower right; the watch and the others by their
// colour in the picture "down, lit", which stands on plain blue and has no wood, moved back by the two pixels they go down
void Art::Outline(int key, const Rgb f[4], std::vector<uint8_t> cut[2], std::vector<float> round[2])
{
	const int w = f[0].w, h = f[0].h;
	const size_t n = (size_t)w * (size_t)h;
	auto light = [](const float *p) { return p[0] * .3 + p[1] * .6 + p[2] * .1; };
	auto blue = [](const float *p) { return p[0] < 9 && p[1] < 9 && p[2] > 246; };
	double cx = 10.5, cy = 10.1, rad = 10.6;
	bool disc = key == 0x32 || key == 0x34 || key == 0x36;
	if (key >= 0x10000) {
		int x0 = w, y0 = h, x1 = 0, y1 = 0;
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				if (!blue(f[0].At(x, y)) && light(f[0].At(x, y)) >= 130) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); }
		disc = x1 - x0 >= 18 && x1 - x0 <= 24 && std::abs((x1 - x0) - (y1 - y0)) <= 2;
		if (!disc) return;                                       // (another shape: as the game has it)
		cx = (x0 + x1) / 2.0; cy = (y0 + y1) / 2.0; rad = std::max(x1 - x0, y1 - y0) / 2.0 + .1;
	}
	for (int k = 0; k < 2; k++) cut[k].assign(n, 0);
	if (disc) {
		for (int k = 0; k < 2; k++) {
			round[k].assign((size_t)(w + 2) * (size_t)(h + 2), 0.f);
			for (int y = -1; y <= h; y++)
				for (int x = -1; x <= w; x++) {
					double c = 0;
					for (int t = 0; t <= 12; t++) {
						const double go = k + (1 - k * .4) * t / 12.0 * 2.5;
						c = std::max(c, Cover(std::hypot(x + .5 - cx - go, y + .5 - cy - go) - rad));
					}
					round[k][(size_t)(y + 1) * (size_t)(w + 2) + (size_t)(x + 1)] = (float)c;
					if (x >= 0 && y >= 0 && x < w && y < h) cut[k][(size_t)y * (size_t)w + (size_t)x] = c >= .5;
				}
		}
		return;
	}
	std::vector<uint8_t> &v = cut[1];
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const float *p = f[3].At(x, y);
			v[(size_t)y * (size_t)w + (size_t)x] = !blue(p) && ((p[1] > p[0] * .5 && p[0] > 75 && p[0] > p[2] * 1.3) || light(p) > 125);
		}
	// single specks go, small holes inside (the dark of a sign, the ornaments) are closed; the large hole of Restart stays open
	auto parts = [&](uint8_t of, bool corners, auto &&act) {
		std::vector<uint8_t> seen(n, 0);
		for (size_t i = 0; i < n; i++) {
			if (seen[i] || v[i] != of) continue;
			std::vector<size_t> q{i};
			seen[i] = 1;
			bool edge = false;
			for (size_t a = 0; a < q.size(); a++) {
				const int x = (int)(q[a] % (size_t)w), y = (int)(q[a] / (size_t)w);
				edge |= !x || !y || x == w - 1 || y == h - 1;
				for (int b = -1; b <= 1; b++)
					for (int c = -1; c <= 1; c++) {
						if (x + c < 0 || y + b < 0 || x + c >= w || y + b >= h || (b && c && !corners)) continue;
						const size_t j = (size_t)(y + b) * (size_t)w + (size_t)(x + c);
						if (!seen[j] && v[j] == of) { seen[j] = 1; q.push_back(j); }
					}
			}
			act(q, edge);
		}
	};
	size_t most = 0;
	parts(1, true, [&](const std::vector<size_t> &q, bool) { most = std::max(most, q.size()); });
	std::vector<uint8_t> r = v;
	parts(1, true, [&](const std::vector<size_t> &q, bool) { if (q.size() * 20 < most) for (size_t i : q) r[i] = 0; });
	v = r;
	parts(0, false, [&](const std::vector<size_t> &q, bool edge) { if (!edge && q.size() <= 60) for (size_t i : q) r[i] = 1; });
	v = r;
	for (int y = 0; y < h; y++)                                 // (a pixel that hangs on one other only)
		for (int x = 0; x < w; x++) {
			int c = 0;
			for (int b = std::max(0, y - 1); b <= std::min(h - 1, y + 1); b++)
				for (int a = std::max(0, x - 1); a <= std::min(w - 1, x + 1); a++) c += v[(size_t)b * (size_t)w + (size_t)a];
			if (c < 3) r[(size_t)y * (size_t)w + (size_t)x] = 0;
		}
	v = r;
	for (int y = 0; y + 2 < h; y++)
		for (int x = 0; x + 2 < w; x++) cut[0][(size_t)y * (size_t)w + (size_t)x] = v[(size_t)(y + 2) * (size_t)w + (size_t)(x + 2)];
}

void Art::Put(int key, const Rgb f[4], bool wood, bool body)
{
	Faces &o = m->faces[key];
	const int w = f[0].w, h = f[0].h;
	std::vector<uint8_t> in[4], cut[2];                         // CUT: the button alone, up and down, without its shadow and the wood in that
	std::vector<float> round[2];                                // (a disc's outline to the part of a pixel, one pixel more on every side)
	if (wood || key >= 0x10000) Outline(key, f, cut, round);
	int x0 = w, y0 = h, x1 = 0, y1 = 0;
	for (int k = 0; k < 4; k++) {
		std::vector<uint8_t> &v = in[k];
		v.assign((size_t)w * (size_t)h, 0);
		auto at = [&](const std::vector<uint8_t> &q, int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && q[(size_t)y * (size_t)w + (size_t)x]; };
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) {
				const float *p = f[k].At(x, y);
				bool on = !(p[0] < 9 && p[1] < 9 && p[2] > 246);
				if (on && !cut[k & 1].empty()) on = cut[k & 1][(size_t)y * (size_t)w + (size_t)x] != 0;
				if (on && body) on = BoxDist(V{x + .5, y + .5}, V{(w - 1) / 2.0, (h - 1) / 2.0}, (w - 5) / 2.0, (h - 5) / 2.0, (h - 5) / 2.0) < 0;
				v[(size_t)y * (size_t)w + (size_t)x] = on;
			}
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				if (at(v, x, y)) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); }
	}
	if (x1 - x0 < 8 || y1 - y0 < 8) return;                     // nothing but wood or blue: as if it were missing
	for (int k = 0; k < 4; k++) {
		Rgb c = f[k];
		std::vector<uint8_t> v = in[k];
		for (size_t i = 0; i < v.size(); i++)                    // (a blue pixel the smoothing took in has no colour of its own)
			if (c.v[i * 3] < 9 && c.v[i * 3 + 1] < 9 && c.v[i * 3 + 2] > 246) v[i] = 0;
		for (int round = 0; round < 12; round++) {               // the colours go on under the transparent part: no blue and no wood gets into the edge
			const std::vector<uint8_t> q = v;
			for (int y = 0; y < h; y++)
				for (int x = 0; x < w; x++) {
					if (q[(size_t)y * (size_t)w + (size_t)x]) continue;
					float s[3] = {0, 0, 0};
					int n = 0;
					for (int b = std::max(0, y - 1); b <= std::min(h - 1, y + 1); b++)
						for (int a = std::max(0, x - 1); a <= std::min(w - 1, x + 1); a++)
							if (q[(size_t)b * (size_t)w + (size_t)a]) { const float *p = c.At(a, b); s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; n++; }
					if (!n) continue;
					for (int z = 0; z < 3; z++) c.At(x, y)[z] = s[z] / (float)n;
					v[(size_t)y * (size_t)w + (size_t)x] = 1;
				}
		}
		for (size_t i = 0; i < v.size(); i++)
			if (!v[i]) { c.v[i * 3] = 70; c.v[i * 3 + 1] = 28; c.v[i * 3 + 2] = 8; }
		o.f[k] = Crop(c, x0, y0, x1, y1);
		// one empty pixel more on every side, so that the outline is round there too
		o.a[k].Create(x1 - x0 + 2, y1 - y0 + 2);
		for (int y = y0; y < y1; y++)
			for (int x = x0; x < x1; x++)
				for (int z = 0; z < 3; z++) o.a[k].At(x - x0 + 1, y - y0 + 1)[z] = in[k][(size_t)y * (size_t)w + (size_t)x];
		if (!round[k & 1].empty())
			for (int y = y0 - 1; y <= y1; y++)
				for (int x = x0 - 1; x <= x1; x++)
					for (int z = 0; z < 3; z++) o.a[k].At(x - x0 + 1, y - y0 + 1)[z] = round[k & 1][(size_t)(y + 1) * (size_t)(w + 2) + (size_t)(x + 1)];
	}
	o.x = x0;
	o.y = y0;
	o.ok = true;
	for (int k = 0; k < 4; k++) o.sharp[k] = SharpOf(f[k], true);
}

bool Art::LoadFaces(int key, Directory *dir, const std::string names[4])
{
	auto it = m->faces.find(key);
	if (it != m->faces.end()) return it->second.ok;
	m->faces[key];                                              // (looked for)
	Rgb f[4];
	for (int k = 0; k < 4; k++)
		if (!Fetch(f[k], names[k].c_str(), dir, 12, 12) || f[k].w > 256 || f[k].h > 256 || f[k].w != f[0].w || f[k].h != f[0].h) return false;
	Put(key, f, false, key >= 0x332f && key <= 0x3334);
	return HasFaces(key);
}

bool Art::Tried(int key) const { return m->faces.count(key) != 0; }

bool Art::HasFaces(int key) const
{
	auto it = m->faces.find(key);
	return it != m->faces.end() && it->second.ok;
}

void Art::FaceBox(int key, int &x, int &y, int &w, int &h) const
{
	x = y = w = h = 0;
	if (!HasFaces(key)) return;
	const Faces &f = m->faces.find(key)->second;
	x = f.x;
	y = f.y;
	w = f.f[0].w;
	h = f.f[0].h;
}

void Art::FaceBody(int key, double &x, double &y, double &w, double &h) const
{
	x = y = w = h = 0;
	if (!HasFaces(key)) return;
	const Faces &f = m->faces.find(key)->second;
	const Rgb &p = f.f[0];
	int x0 = p.w, y0 = p.h, x1 = 0, y1 = 0;
	for (int j = 0; j < p.h; j++)
		for (int i = 0; i < p.w; i++) {
			const float *c = p.At(i, j);
			if (f.a[0].At(i + 1, j + 1)[0] < .5f || c[0] * .3 + c[1] * .6 + c[2] * .1 < 130) continue;
			x0 = std::min(x0, i); y0 = std::min(y0, j); x1 = std::max(x1, i + 1); y1 = std::max(y1, j + 1);
		}
	if (x1 - x0 < p.w / 2 || y1 - y0 < p.h / 2) { x0 = y0 = 0; x1 = p.w; y1 = p.h; }
	x = x0; y = y0; w = x1 - x0; h = y1 - y0;
}

bool Art::PutFaces(int key, const Picture p[4])
{
	auto it = m->faces.find(key);
	if (it != m->faces.end()) return it->second.ok;
	m->faces[key];
	Rgb f[4];
	for (int k = 0; k < 4; k++) {
		if (p[k].Empty() || p[k].w > 256 || p[k].h > 256 || p[k].w != p[0].w || p[k].h != p[0].h) return false;
		f[k].Create(p[k].w, p[k].h);
		for (int y = 0; y < p[k].h; y++)
			for (int x = 0; x < p[k].w; x++) {
				const uint8_t *c = p[k].At(x, y);
				for (int z = 0; z < 3; z++) f[k].At(x, y)[z] = c[3] > 127 ? (float)c[z] : z == 2 ? 255.f : 0.f;
			}
	}
	Put(key, f, false, false);
	return HasFaces(key);
}

Picture Art::Face(int key, int state, int pxW, int pxH, bool grey, bool mirror) const { return Draw(key, state, pxW, pxH, grey, mirror, 0, true); }

Picture Art::Bar(int state, int pxW, int pxH, bool grey, bool ends) const
{
	if (!HasFaces(kPlateKey)) {                                 // (missing: a plain plate)
		Picture out;
		const int pad = FacePad(pxH), e = std::max(1, pxH / 24);
		out.Create(pxW + 2 * pad, pxH + 2 * pad, 0);
		for (int y = pad; y < pad + pxH; y++)
			for (int x = pad; x < pad + pxW; x++) {
				const bool edge = x < pad + e || y < pad + e || x >= pad + pxW - e || y >= pad + pxH - e;
				uint8_t *p = out.At(x, y);
				p[0] = edge ? 120 : state & 2 ? 244 : 220; p[1] = edge ? 60 : state & 2 ? 176 : 140; p[2] = edge ? 20 : state & 2 ? 88 : 60; p[3] = grey ? 128 : 255;
			}
		return out;
	}
	const Faces &f = m->faces.find(kPlateKey)->second;           // (the plate alone is 25 of its rows high; its body from column 6 to 135, the handles to 142)
	const double k = pxH / 25.0;
	return Draw(kPlateKey, state, (int)(f.f[0].w * k + .5), (int)(f.f[0].h * k + .5), grey, false, std::min(pxW, (int)((ends ? 142 : 129) * k)), ends);
}

// WIDE (0: PXW): the picture PXW wide cut to so much, its two ends left; without ENDS from the plate's own edge on
Picture Art::Draw(int key, int state, int pxW, int pxH, bool grey, bool mirror, int wide, bool ends) const
{
	Picture out;
	if (!HasFaces(key) || pxW < 4 || pxH < 4 || pxW > 2048 || pxH > 2048) return out;
	const Faces &f = m->faces.find(key)->second;
	state = std::min(3, std::max(0, state));
	const int w = f.f[state].w, h = f.f[state].h, pad = FacePad(pxH);
	Rgb src = f.f[state];
	Rgb c, a;
	double slope = std::max(1.0, .9 * pxH / h);
	if (!SharpFace(f, state, pxW, pxH, c, a, slope)) {
		c = Resize(src, pxW, pxH);
		a = Resize(f.a[state], pxW * (w + 2) / w, pxH * (h + 2) / h, true);
	}
	if (wide > 0) {
		const double k = (double)pxW / w;
		const int m0 = ends ? (int)((a.w - pxW) / 2) : 0, from = ends ? 0 : (int)std::ceil((6 + (state & 1)) * k), to = (int)std::floor((ends ? 142 : 135 + (state & 1)) * k), soft = std::max(2, wide - (int)((ends ? 40 : 20) * k));   // (all over the middle: the copper is brighter at one end than at the other)
		const int ax = (a.w - pxW) / 2;
		auto cut = [&](const Rgb &p, int at, int margin) {      // AT: where PXW begins in P
			Rgb q;
			const int n = wide + 2 * margin, half = wide / 2 + margin;
			q.Create(n, p.h);
			for (int y = 0; y < p.h; y++)
				for (int x = 0; x < n; x++) {
					const int l = at + from - margin + x, r = at + to + margin - n + x;
					const float t = (float)Clamp((x - half + soft / 2.0) / soft, 0, 1);
					const float *u = p.At(std::min(p.w - 1, std::max(0, l)), y), *v = p.At(std::min(p.w - 1, std::max(0, r)), y);
					for (int z = 0; z < 3; z++) q.At(x, y)[z] = u[z] * (1 - t) + v[z] * t;
				}
			return q;
		};
		if (!ends)                                               // (no trace of the handles on the plate's own edge: there it is all the way as in its middle)
			for (int side = 0; side < 2; side++)
				for (int x = side ? to - (int)(4 * k) : from; x < (side ? to : from + (int)(4 * k)); x++) {
					const int d = state & 1, X = std::min(c.w - 1, std::max(0, x)), m0 = (int)((10 + d) * k), m1 = (int)((15 + d) * k);
					double sum[3] = {0, 0, 0};
					for (int y = m0; y < m1; y++) for (int z = 0; z < 3; z++) sum[z] += c.At(X, y)[z];
					const double x1 = (side ? (to - x) / k : (x - from) / k), a0 = d + (side ? 1.2 + x1 * .5 : 1.2 + x1 * .8), a1 = d + (side ? 23.6 - x1 * .3 : 23.4 - x1 * .5);   // (as the corners are cut)
					for (int y = 0; y < c.h; y++) {
						const double t = Clamp(std::min((y + .5) / k - a0, a1 - (y + .5) / k) / .8, 0, 1);
						for (int z = 0; z < 3; z++) c.At(X, y)[z] = (float)(c.At(X, y)[z] * (1 - t) + sum[z] / (m1 - m0) * t);
					}
				}
		a = cut(a, ax, m0);
		c = cut(c, 0, 0);
		pxW = wide;
	}
	const double ex = (a.w - pxW) / 2.0, ey = (a.h - pxH) / 2.0;
	const int W = pxW + 2 * pad, H = pxH + 2 * pad;
	std::vector<float> al((size_t)W * (size_t)H, 0.f), sh;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			const int ax = (int)std::floor(x - pad + ex), ay = (int)std::floor(y - pad + ey);
			if (ax >= 0 && ay >= 0 && ax < a.w && ay < a.h) al[(size_t)y * (size_t)W + (size_t)x] = (float)Clamp((a.At(ax, ay)[0] - .5) * slope + .5, 0, 1);
		}
	sh = al;                                                    // the shadow: three box blurs, to the lower right
	const int r = std::max(1, pad / 4), off = std::max(1, pad / 4);
	for (int round = 0; round < 3; round++)
		for (int pass = 0; pass < 2; pass++) {
			const std::vector<float> q = sh;
			for (int y = 0; y < H; y++)
				for (int x = 0; x < W; x++) {
					float s = 0;
					for (int k = -r; k <= r; k++) {
						const int X = pass ? x : x + k, Y = pass ? y + k : y;
						if (X >= 0 && Y >= 0 && X < W && Y < H) s += q[(size_t)Y * (size_t)W + (size_t)X];
					}
					sh[(size_t)y * (size_t)W + (size_t)x] = s / (float)(2 * r + 1);
				}
		}
	// the sign alone is mirrored: a round piece of the disc (its side at the lower right and the light on its edge stay)
	const double cx = pxW * .43, cy = pxH * .425, rad = std::min(pxW, pxH) * .385;
	out.Create(W, H, 0);
	const double k = grey ? wide > 0 ? .62 : .5 : 1;            // (UIX1: a plate with a word is less see-through, so that the word can be read)
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			uint8_t *p = out.At(x, y);
			if (x >= off && y >= off) Mix(p, 8, 2, 0, .6 * k * sh[(size_t)(y - off) * (size_t)W + (size_t)(x - off)]);
			const double al1 = al[(size_t)y * (size_t)W + (size_t)x];
			if (al1 <= 0) continue;
			const int X = std::min(pxW - 1, std::max(0, x - pad)), Y = std::min(pxH - 1, std::max(0, y - pad));
			double col[3] = {c.At(X, Y)[0], c.At(X, Y)[1], c.At(X, Y)[2]};
			if (mirror) {
				const double t = Clamp((rad - std::hypot(X - cx, Y - cy)) / (rad * .12), 0, 1);
				const float *q = c.At(std::min(pxW - 1, std::max(0, (int)(2 * cx - X + .5))), Y);
				for (int z = 0; z < 3; z++) col[z] = col[z] * (1 - t) + q[z] * t;
			}
			if (grey) {                                            // (its shadow must not show through)
				const double was = p[3] / 255.0;
				p[3] = Byte(255 * was * (1 - al1));
				Mix(p, col[0], col[1], col[2], k * al1);
			} else Mix(p, col[0], col[1], col[2], al1);
		}
	return out;
}

// ================================================================ HDU1: the same pictures out of the file hdui
int Art::SharpOf(const Rgb &s, bool cut) const
{
	if (!m_hd || s.v.empty()) return -1;
	std::vector<uint16_t> px((size_t)s.w * (size_t)s.h);
	for (size_t i = 0; i < px.size(); i++) px[i] = (uint16_t)((int)s.v[i * 3] >> 3 << 10 | (int)s.v[i * 3 + 1] >> 3 << 5 | (int)s.v[i * 3 + 2] >> 3);
	return m_hd->Find(s.w, s.h, px.data(), cut);
}

Art::Rgb Art::Piece(const Picture &s, int x0, int y0, int x1, int y1)
{
	Rgb o;
	o.Create(x1 - x0, y1 - y0);
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			const uint8_t *p = s.At(std::min(s.w - 1, std::max(0, x0 + x)), std::min(s.h - 1, std::max(0, y0 + y)));
			float *q = o.At(x, y);
			for (int z = 0; z < 3; z++) q[z] = p[z];
		}
	return o;
}

bool Art::SharpParts(int rails) const
{
	if (!SharpShown()) return false;
	const int Z = kSharp;
	for (int i = 0; i < 3; i++) if (m->screen[i] < 0 || m_hd->At(m->screen[i]).scale != Z) return false;   // (all or none: no sharp piece beside a soft one)
	Picture p;
	if (!m->cut[0]) {
		m->cut[0] = true;
		if (m_hd->Get(m->screen[0], p)) {
			m->large[0] = Shrink(Piece(p, 746 * Z, 42 * Z, 800 * Z, 557 * Z), (int)kPost * Z, 540 * Z);
			m->large[1] = Piece(p, 502 * Z, 362 * Z, 745 * Z, 512 * Z);
			m->large[2] = Piece(p, 516 * Z, 77 * Z, 732 * Z, 325 * Z);
		}
	}
	Rgb *r = m->largeRails[rails];
	if (!m->cut[1 + rails]) {
		m->cut[1 + rails] = true;
		if (m_hd->Get(m->screen[1 + rails], p)) {
			r[0] = Piece(p, 0, 0, 290 * Z, 42 * Z);
			r[1] = Piece(p, 0, 582 * Z, 290 * Z, 600 * Z);
			r[2] = Piece(p, 510 * Z, 0, 800 * Z, 42 * Z);
			r[3] = Piece(p, 510 * Z, 582 * Z, 800 * Z, 600 * Z);
		}
	}
	return !m->large[0].v.empty() && !r[0].v.empty();
}

Art::Rgb Art::Shrink(const Rgb &s, int w, int h)
{
	struct Tap { int first = 0; std::vector<float> k; };
	auto taps = [](int len, int n) {
		std::vector<Tap> t((size_t)n);
		const double step = (double)len / n, f = std::max(1.0, step);
		for (int i = 0; i < n; i++) {
			const double c = (i + 0.5) * step - 0.5;
			const int lo = (int)std::ceil(c - 3 * f), hi = (int)std::floor(c + 3 * f);
			Tap &q = t[(size_t)i];
			q.first = std::max(0, lo);
			q.k.assign((size_t)(std::min(len - 1, hi) - q.first + 1), 0.f);
			double sum = 0;
			std::vector<double> k(q.k.size(), 0);
			for (int j = lo; j <= hi; j++) {
				const double x = (j - c) / f, u = x * kPi, v = std::fabs(x) < 1e-9 ? 1 : std::fabs(x) >= 3 ? 0 : 3 * std::sin(u) * std::sin(u / 3) / (u * u);
				k[(size_t)(std::min(len - 1, std::max(0, j)) - q.first)] += v;
				sum += v;
			}
			for (size_t j = 0; j < k.size(); j++) q.k[j] = (float)(k[j] / sum);
		}
		return t;
	};
	w = std::max(1, w);
	h = std::max(1, h);
	const std::vector<Tap> X = taps(s.w, w), Y = taps(s.h, h);
	Rgb a, o;
	a.Create(w, s.h);
	for (int y = 0; y < s.h; y++) {
		const float *p = s.At(0, y);
		float *d = a.At(0, y);
		for (int x = 0; x < w; x++, d += 3) {
			const Tap &t = X[(size_t)x];
			const float *q = p + (size_t)t.first * 3;
			float r = 0, g = 0, b = 0;
			for (float k : t.k) { r += q[0] * k; g += q[1] * k; b += q[2] * k; q += 3; }
			d[0] = r; d[1] = g; d[2] = b;
		}
	}
	o.Create(w, h);
	const size_t n = (size_t)w * 3;
	for (int y = 0; y < h; y++) {
		float *d = o.At(0, y);
		const Tap &t = Y[(size_t)y];
		for (size_t j = 0; j < t.k.size(); j++) {
			const float *q = a.At(0, t.first + (int)j), k = t.k[j];
			for (size_t i = 0; i < n; i++) d[i] += q[i] * k;
		}
		for (size_t i = 0; i < n; i++) d[i] = std::min(255.f, std::max(0.f, d[i]));
	}
	return o;
}

bool Art::SharpFace(const Faces &f, int state, int pxW, int pxH, Rgb &colour, Rgb &outline, double &slope) const
{
	Picture p;
	if (!SharpShown() || !m_hd->Get(f.sharp[state], p)) return false;
	const int Z = m_hd->At(f.sharp[state]).scale, w = f.f[state].w, h = f.f[state].h;
	colour = Resize(Piece(p, f.x * Z, f.y * Z, (f.x + w) * Z, (f.y + h) * Z), pxW, pxH);
	Rgb a;                                                      // (one old pixel more on every side, as Faces::a)
	a.Create((w + 2) * Z, (h + 2) * Z);
	for (int y = 0; y < a.h; y++)
		for (int x = 0; x < a.w; x++) {
			const int X = x + (f.x - 1) * Z, Y = y + (f.y - 1) * Z;
			if (X < 0 || Y < 0 || X >= p.w || Y >= p.h) continue;
			for (int z = 0; z < 3; z++) a.At(x, y)[z] = p.At(X, Y)[3] / 255.f;
		}
	slope = std::max(1.0, .9 * pxH / (h * Z));
	outline = Resize(a, pxW * (w + 2) / w, pxH * (h + 2) / h, slope > 1);
	return true;
}

bool Art::Large(const Rgb &s, int pxW, int pxH, Rgb &out) const
{
	Picture p;
	const int i = SharpShown() ? SharpOf(s, false) : -1;
	if (i < 0 || !m_hd->Get(i, p)) return false;
	out = Shrink(Piece(p, 0, 0, p.w, p.h), pxW, pxH);
	return true;
}

double Art::TextWidth(const std::string &s, double size)
{
	auto f = FontOf(size);
	double a = 0;
	if (f)
		for (unsigned char c : s) a += f->Advance(c);
	return a / kTextOver;
}

void Art::Text(Picture &dst, double x, double baseline, const std::string &s, double size, uint32_t rgb, bool shadow)
{
	if (dst.Empty() || s.empty() || !(size >= 2) || size > 512) return;
	int px, py, ix = (int)std::floor(x), iy = (int)std::floor(baseline);
	Mask t = LineMask(s, size, x - ix, baseline - iy, px, py);
	const double so = std::max(1.0, size / 14);
	for (int y = 0; y < t.h + (int)so + 1; y++)
		for (int xx = 0; xx < t.w + (int)so + 1; xx++) {
			int X = ix - px + xx, Y = iy - py + y;
			if (X < 0 || Y < 0 || X >= dst.w || Y >= dst.h) continue;
			if (shadow) Mix(dst.At(X, Y), 16, 4, 2, t.Bi(xx - so, y - so));
			Mix(dst.At(X, Y), rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, t.At(xx, y));
		}
}

void Art::TextCentred(Picture &dst, double cx, double cy, const std::string &s, double size, uint32_t rgb, bool shadow)
{
	Text(dst, cx - TextWidth(s, size) / 2, cy + size * .3, s, size, rgb, shadow);
}

std::vector<std::string> Art::Wrap(const std::string &s, double size, double width)
{
	std::vector<std::string> out;
	std::string line, word;
	auto put = [&]() {
		if (word.empty()) return;
		std::string t = line.empty() ? word : line + " " + word;
		if (!line.empty() && TextWidth(t, size) > width) { out.push_back(line); line = word; }
		else line = t;
		word.clear();
	};
	for (char c : s) {
		if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
			put();
			if (c == '\n') { out.push_back(line); line.clear(); }
		} else word += c;
	}
	put();
	if (!line.empty()) out.push_back(line);
	return out;
}

} // namespace housing
} // namespace pb
