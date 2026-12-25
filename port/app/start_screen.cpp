// start_screen.cpp -- ISO2 (start_screen.h, docs/PORT_ISO.md)
#include "start_screen.h"
#include "pb/font.h"

#include <algorithm>
#include <cmath>

namespace pbapp {
using pb::housing::Art;
using pb::housing::Picture;
namespace {

const uint8_t kFont[] = {
#include "start_font.inc"
};

constexpr double kPi = 3.14159265358979323846;
const uint32_t kCopper = 0xf0c890, kPale = 0xe4c7a2;

double Clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
double Step(double t) { t = Clamp(t, 0, 1); return t * t * (3 - 2 * t); }
double Cover(double d) { return Clamp(.5 - d, 0, 1); }

struct C3 { double r, g, b; };
C3 Lerp(C3 a, C3 b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
C3 operator*(C3 a, double k) { return {a.r * k, a.g * k, a.b * k}; }

void Mix(uint8_t *d, C3 c, double a)   // a colour over a pixel with straight alpha
{
	if (a <= 0) return;
	const double da = d[3] / 255.0, oa = a + da * (1 - a), v[3] = {c.r, c.g, c.b};
	for (int i = 0; i < 3; i++) d[i] = (uint8_t)Clamp((v[i] * a + d[i] * da * (1 - a)) / oa + .5, 0, 255);
	d[3] = (uint8_t)Clamp(oa * 255 + .5, 0, 255);
}

double Hash(int x, int y)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return ((h ^ (h >> 16)) & 0xffff) / 65535.0;
}

double Noise(double x, double y)
{
	const double fx = std::floor(x), fy = std::floor(y), u = Step(x - fx), v = Step(y - fy);
	const int i = (int)fx, j = (int)fy;
	const double a = Hash(i, j), b = Hash(i + 1, j), c = Hash(i, j + 1), d = Hash(i + 1, j + 1);
	return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v;
}

double Fbm(double x, double y, int n)
{
	double s = 0, a = .5;
	for (int i = 0; i < n; i++, a *= .5, x = x * 2.03 + 17.1, y = y * 2.03 + 5.7) s += a * Noise(x, y);
	return s;
}

double BoxDist(double x, double y, double hw, double hh, double r)
{
	x = std::fabs(x) - hw + r;
	y = std::fabs(y) - hh + r;
	return std::hypot(std::max(x, 0.0), std::max(y, 0.0)) + std::min(std::max(x, y), 0.0) - r;
}

// ---- the materials; x, y in units
C3 Door(double x, double y)              // red-brown wood, its grain upright
{
	const double t = Fbm(x * .012 + 3, y * .0035, 3) * 11 + x * .035, ring = std::fabs(t - std::floor(t) - .5) * 2;
	const double fine = Noise(x * 1.9, y * .035) * .6 + Noise(x * .7 + 9, y * .02) * .4;
	return Lerp({58, 17, 9}, {124, 44, 22}, Clamp(.12 + .45 * ring + .5 * (fine - .2), 0, 1));
}
C3 Burl(double x, double y)              // the lighter, speckled wood of the frame
{
	const double w = Fbm(x * .03, y * .03, 3) * 5, t = Fbm(x * .11 + w, y * .11 - w, 3), s = Noise(x * .8, y * .8);
	return Lerp({104, 38, 17}, {206, 104, 54}, Clamp(.1 + 1.0 * t * (.6 + .5 * s), 0, 1));
}
C3 Dark(double x, double y)              // the dark ground of the board
{
	const double w = Fbm(x * .014, y * .014, 3) * 4, t = std::fabs(Fbm(x * .02 + w, y * .02 + w * .7, 4) - .47) * 5;
	return Lerp({52, 19, 13}, {25, 8, 6}, Clamp(t, 0, 1));
}

// ---- the carving of a post: a stem with leaves and curls, 54 x 200 units, repeated. The value: how deep (0 .. 1) at a point
struct Stroke { double x, y, r; };
const std::vector<std::vector<Stroke>> &Vine()
{
	static const std::vector<std::vector<Stroke>> all = [] {
		std::vector<std::vector<Stroke>> v;
		std::vector<Stroke> s;
		for (int i = -4; i <= 84; i++) {
			const double y = i * 2.5;
			s.push_back({27 + 11 * std::sin(y * kPi / 100), y, 1.7 + .7 * std::sin(y * kPi / 50)});
		}
		v.push_back(s);
		for (int k = 0; k < 2; k++) {                          // a curl in each bend, and a leaf that leaves the stem below it
			const double side = k ? -1 : 1, cx = 27 - side * 9, cy = 50 + 100 * k;
			s.clear();
			for (int i = 0; i <= 60; i++) {
				const double q = i / 60.0, a = q * 3.3 * kPi, r = 17 * std::pow(1 - q, 1.05) + 2.2;
				s.push_back({cx + side * r * std::cos(a) * .92, cy + r * std::sin(a) * 1.35, .7 + 1.5 * (1 - q)});
			}
			s.push_back({s.back().x, s.back().y, 2.8});
			v.push_back(s);
			for (int l = 0; l < 2; l++) {
				s.clear();
				for (int i = 0; i <= 16; i++) {
					const double q = i / 16.0, d = l ? 1 : -1;
					s.push_back({27 + side * (11 + 11 * std::sin(q * 1.9)) * (.55 + .45 * q), cy + d * (12 + 30 * q), 2.9 * std::sin(kPi * std::min(1.0, q * 1.05 + .06)) + .25});
				}
				v.push_back(s);
			}
		}
		return v;
	}();
	return all;
}
double Vined(double x, double y, double soft)
{
	double d = 1e9;
	for (const auto &line : Vine())
		for (size_t i = 1; i < line.size(); i++) {
			const Stroke &a = line[i - 1], &b = line[i];
			const double bx = b.x - a.x, by = b.y - a.y, l = bx * bx + by * by, t = l > 0 ? Clamp(((x - a.x) * bx + (y - a.y) * by) / l, 0, 1) : 0;
			d = std::min(d, std::hypot(x - a.x - t * bx, y - a.y - t * by) - a.r - t * (b.r - a.r));
		}
	return Clamp(.5 - d / soft, 0, 1);
}

// a small ornament under the title: 0 .. 1 at a point, 180 x 14 units round its middle
double Flourish(double x, double y)
{
	const double a = std::fabs(x), line = std::fabs(y - 2.2 * std::sin(a * .075)) - 1.5 * Clamp(1 - a / 92, 0, 1), dot = std::fabs(a) + std::fabs(y) * 1.1 - 6,
		bead = std::hypot(a - 14, y - 1.2) - 2;
	return std::max({a < 92 ? Cover(line * 1.2) : 0, Cover(dot), Cover(bead)});
}

// a copper plate with stepped ends, round its middle: negative inside
double PlateDist(double x, double y, double hw, double hh)
{
	return std::min(BoxDist(x, y, hw - 8, hh, 3), BoxDist(x, y, hw, hh * .5, 2.5));
}

// a frame's light: raised between its two edges, bright from the upper left. NX, NY: outwards; Q: 0 outer edge .. 1 inner edge
double Raised(double nx, double ny, double q)
{
	const double slope = q < .3 ? 1 : q > .7 ? -1 : 0;
	return 1 - slope * (nx + ny) * .34 - (q < .06 || q > .94 ? .35 : 0);
}

} // namespace

const char *StartScreen::NameOf(int id)
{
	static const char *const n[] = {"none", "found", "pick", "address", "quit", "field", "paste", "fetch", "continue", "back", "cancel", "ok", "again", "keep", "delete"};
	return id >= 0 && id <= kDelete ? n[id] : "?";
}

StartScreen::StartScreen()
{
	// no font of the game is there yet: ours stands in for every name until this window closes
	pb::font::AddMemFont(kFont, sizeof kFont, &m_font);
	pb::font::SetSubstitute("PB Start Serif");
}

StartScreen::~StartScreen()
{
	pb::font::RemoveMemFont(m_font);
	pb::font::SetSubstitute("");
}

void StartScreen::Resize(int w, int h, int safeX, int safeY, int safeW, int safeH)
{
	w = std::min(std::max(w, 1), 16384);
	h = std::min(std::max(h, 1), 16384);
	if (safeW < w / 4 || safeH < h / 4) { safeX = safeY = 0; safeW = w; safeH = h; }   // (no answer of the system's is worth that)
	if (w == m_w && h == m_h && safeX == m_safe.x && safeY == m_safe.y && safeW == m_safe.w && safeH == m_safe.h) return;
	m_w = w;
	m_h = h;
	m_safe = Box{(double)safeX, (double)safeY, (double)safeW, (double)safeH};
	m_s = std::min(safeH / 600.0, safeW / 800.0);
	m_plates.clear();
	m_woodStale = m_baseStale = m_dirty = true;
	Lay();
}

void StartScreen::Show(const View &v, uint64_t now)
{
	auto page = [](const View &a) {
		std::string s = a.title + (a.field ? "F" : "") + (a.bar ? "B" : "") + (a.row ? "R" : "");
		for (const auto &t : a.text) s += "\n" + t;
		for (const auto &b : a.buttons) s += "\t" + std::to_string(b.id) + b.text;
		return s;
	};
	const bool other = page(v) != page(m_view) || m_places.empty();
	auto ids = [](const View &a) { std::vector<int> n; for (const auto &b : a.buttons) n.push_back(b.id); return n; };
	const bool others = ids(v) != ids(m_view) || v.title != m_view.title;
	m_view = v;
	if (others) {                                               // (a line of text that changes under a finger takes nothing away from it)
		m_down = kNone;
		m_since = now;
		m_light = v.marked ? v.normal : (int)kNone;
	}
	if (other) {
		m_baseStale = true;
		Lay();
	}
	m_dirty = true;
}

const StartScreen::Place *StartScreen::PlaceOf(int id) const
{
	for (const auto &p : m_places) if (p.id == id) return &p;
	return nullptr;
}

// everything in units first (the board's own, from its upper left corner), then to pixels
void StartScreen::Lay()
{
	m_places.clear();
	m_lines.clear();
	if (m_w < 1) return;
	const View &v = m_view;
	const double W = 610, in = 34, room = W - 2 * in, H = m_safe.h / m_s;
	const double bh = 52, gap = 13;
	double y = 0;
	struct P { int id; double x, y, w, h; };
	std::vector<P> places;
	Box field, bar;
	double under = 0;
	double text = 21;
	for (;; text -= 1) {                                        // (a long reason: smaller letters rather than none)
		places.clear();
		m_lines.clear();
		y = 26;
		const double title = std::min(36.0, 36 * room / std::max(1.0, Art::TextWidth(v.title, 36)));
		m_lines.push_back({v.title, W / 2, y + 18, title, kCopper});
		y += 62;
		if (v.field) {
			field = Box{in, y, room - 118, bh};
			places.push_back({kField, field.x, field.y, field.w, field.h});
			places.push_back({kPaste, in + room - 106, y, 106, bh});
			y += bh + 16;
		}
		for (std::string t : v.text) {
			std::replace(t.begin(), t.end(), '\'', '\x92');        // (the printed apostrophe)
			for (const auto &l : Art::Wrap(t, text, room)) {
				m_lines.push_back({l, W / 2, y + text * .62, text, kPale});
				y += text * 1.28;
			}
			y += 7;
		}
		if (v.bar) {
			y += 10;
			bar = Box{in, y, room, 30};
			y += 30 + 10;
			under = y + 11;
			y += 26;
		}
		y += 11;
		if (v.row) {
			const double n = (double)v.buttons.size(), w = std::min(236.0, (room - (n - 1) * 24) / std::max(1.0, n));
			double x = (W - n * w - (n - 1) * 24) / 2;
			for (const auto &b : v.buttons) {
				places.push_back({b.id, x, y, w, bh});
				x += w + 24;
			}
			if (n > 0) y += bh;
		} else {
			for (const auto &b : v.buttons) {
				places.push_back({b.id, in + 30, y, room - 60, bh});
				y += bh + gap;
			}
			if (!v.buttons.empty()) y -= gap;
		}
		y += 30;
		if (y <= H - 24 || text < 14) break;
	}
	m_fits = y <= H - 24;
	const double bw = W * m_s, tall = std::max(y, v.field ? 0.0 : 300.0) * m_s;
	// in the middle of the screen; beside the cut-out where that would lie under it
	double x0 = (m_w - bw) / 2, y0 = v.field ? m_safe.y + 47 * m_s : (m_h - tall) / 2;
	const double post = (m_safe.w - bw) / 2 > 70 * m_s ? 62 * m_s : 0;
	x0 = Clamp(x0, m_safe.x + post, std::max(m_safe.x + post, m_safe.x + m_safe.w - post - bw));
	y0 = Clamp(y0, m_safe.y, std::max(m_safe.y, m_safe.y + m_safe.h - tall));
	if (Plant == 1) x0 = 0;
	const double down = v.field ? 0 : std::max(0.0, tall / m_s - y) / 2;   // (a short page stands in the middle of its board)
	x0 = std::floor(x0 + .5);
	y0 = std::floor(y0 + .5);
	m_board = Box{x0, y0, bw, tall};
	auto px = [&](const Box &b) { return Box{x0 + b.x * m_s, y0 + (b.y + down) * m_s, b.w * m_s, b.h * m_s}; };
	m_field = v.field ? px(field) : Box();
	m_bar = v.bar ? px(bar) : Box();
	m_underY = y0 + (under + down) * m_s;
	for (auto &l : m_lines) { l.x = x0 + l.x * m_s; l.y = y0 + (l.y + down) * m_s; l.size *= m_s; }
	for (const auto &p : places) {
		const Box b = px(Box{p.x, p.y, p.w, p.h});
		m_places.push_back({p.id, std::floor(b.x + .5), std::floor(b.y + .5), std::floor(b.w + .5), std::floor(b.h + .5)});
	}
	if (Plant == 2 && m_places.size() > 1) m_places[1].y = m_places[0].y + m_places[0].h / 2;
}

// the wall: a door between two carved posts, a rail above and below. It goes on under a camera's cut-out, the posts stand beside it
void StartScreen::Wood()
{
	m_woodStale = false;
	m_wood.Create(m_w, m_h, 255);
	const double s = m_s, top = 40, low = 24, H = m_h / s, xa = m_safe.x / s, xb = (m_safe.x + m_safe.w) / s, post = m_safe.w / s > 760 ? 54 : 0;
	const int tw = std::max(1, (int)std::ceil(54 * s)), th = std::max(1, (int)std::floor(200 * s + .5));   // the carving, once
	std::vector<float> vine((size_t)tw * (size_t)th);
	if (post > 0)
		for (int y = 0; y < th; y++)
			for (int x = 0; x < tw; x++) vine[(size_t)y * (size_t)tw + (size_t)x] = (float)Vined((x + .5) / s, (y + .5) * 200 / th, 1.6 / std::min(s, 1.6));
	auto carved = [&](int x, int y) { return x < 0 || x >= tw ? 0.f : vine[(size_t)(((y % th) + th) % th) * (size_t)tw + (size_t)x]; };
	const int e = std::max(1, (int)(s * 1.2));
	for (int py = 0; py < m_h; py++) {
		const double y = (py + .5) / s, rail = y < top ? top - y : y - (H - low);   // above 0: on a rail, so far from its edge
		for (int px = 0; px < m_w; px++) {
			const double x = (px + .5) / s;
			uint8_t *o = m_wood.At(px, py);
			C3 c;
			if (rail > 0) {
				const double h = y < top ? top : low, q = rail / h;
				c = Burl(y * 1.3 + 40, x * .55) * (.62 + .5 * std::sin(kPi * Clamp(q * .85 + .1, 0, 1)));
				if (rail < 5) c = c * (y < top ? .55 : 1.25);              // the moulding along the door
				if (rail < 1.2) c = c * .3;
			} else {
				const double l = x - xa, r = xb - x, m = std::min(l, r);
				if (post > 0 && m >= 0 && m < post) {
					const bool right = r < l;
					const int cx = right ? (int)(m_safe.x + m_safe.w) - 1 - px : px - (int)m_safe.x;
					c = Burl(x, y) * (.78 + .3 * std::sin(kPi * m / post));
					const double v = carved(cx, py), lit = v - carved(cx + (right ? e : -e), py - e);
					c = Lerp(c, C3{24, 7, 4}, v * .88);
					c = c * (1 + .55 * Clamp(-lit, -.8, 1));
					if (m > post - 6) c = c * (m > post - 1.2 ? .3 : right ? 1.3 : .62);
				} else {
					c = Door(x, y);
					const double edge = post > 0 ? std::max(0.0, m - post) : m + 60;   // shadows of the posts and rails on the door
					c = c * (.42 + .58 * Step(edge / 34)) * (.5 + .5 * Step(-rail / 26));
					if (m < 0) c = c * .8;
				}
			}
			o[0] = (uint8_t)Clamp(c.r, 0, 255);
			o[1] = (uint8_t)Clamp(c.g, 0, 255);
			o[2] = (uint8_t)Clamp(c.b, 0, 255);
		}
	}
}

// STATE: 0 up, 1 pressed, 2 lit. The picture is a pad larger on every side
const Picture &StartScreen::Plate(int w, int h, const std::string &text, int state, bool grey)
{
	Picture &o = m_plates[std::to_string(w) + "x" + std::to_string(h) + "/" + std::to_string(state) + (grey ? "g" : "") + text];
	if (!o.Empty()) return o;
	const double s = m_s;
	const int pad = (int)std::ceil(12 * s);
	o.Create(w + 2 * pad, h + 2 * pad, 0);
	if (o.Empty()) return o;
	const double hw = w / 2.0 / s, hh = h / 2.0 / s, go = state == 1 ? 1.6 : 0;
	const double off = Hash(w, (int)text.size() * 7 + (text.empty() ? 0 : text[0])) * 300;
	for (int py = 0; py < o.h; py++)
		for (int px = 0; px < o.w; px++) {
			uint8_t *p = o.At(px, py);
			const double x = (px + .5 - o.w / 2.0) / s, y = (py + .5 - o.h / 2.0) / s;
			const double sh = PlateDist(x - 3, y - 4, hw, hh);
			Mix(p, {10, 2, 0}, .75 * (1 - Step((sh + 2) / 7)));
			if (state == 2) Mix(p, {255, 190, 90}, .9 * (1 - Step((PlateDist(x, y, hw, hh) + .5) / 5.5)));
			for (int k = 0; k < 3; k++) Mix(p, C3{92.0 + 18 * k, 36.0 + 9 * k, 11.0 + 4 * k}, Cover(PlateDist(x - 2 + k * .7, y - 2 + k * .7, hw, hh) * s));   // its side
			const double X = x - go + .4, Y = y - go + .4, d = PlateDist(X, Y, hw - .6, hh - .6);
			if (d * s > 1) continue;
			const double nx = PlateDist(X + .5, Y, hw - .6, hh - .6) - PlateDist(X - .5, Y, hw - .6, hh - .6), ny = PlateDist(X, Y + .5, hw - .6, hh - .6) - PlateDist(X, Y - .5, hw - .6, hh - .6);
			double li = 1.05 - .16 * Y / hh - .05 * X / hw + .07 * (Fbm((X + off) * .05, Y * .7, 3) - .45) * 3;
			if (d > -2.6) li += -(nx + ny) * .3;                       // the bevel
			const double in = BoxDist(X, Y, hw - 15, hh - 6, 2);         // the engraved line round the words
			if (std::fabs(in) < 1.1) li -= .34 * Clamp(1.1 - std::fabs(in), 0, 1);
			else if (std::fabs(in - 1.2) < 1) li += .14 * Clamp(1 - std::fabs(in - 1.2), 0, 1);
			if (state == 1) li *= .8;
			if (state == 2) li *= 1.1;
			Mix(p, C3{224, 142, 62} * li, Cover(d * s));
		}
	// the words, cut in: dark, with a light edge at the lower right
	const double most = (hw - 21) * 2 * s;
	double size = 23 * s;
	const double wide = Art::TextWidth(text, size);
	if (wide > most) size = std::max(size * most / wide, 4.0);
	const double cx = o.w / 2.0 + go * s, cy = o.h / 2.0 + go * s + size * .02, e = std::max(1.0, size / 20);
	Art::TextCentred(o, cx + e, cy + e, text, size, state == 1 ? 0xd09a58 : 0xffdca4, false);
	Art::TextCentred(o, cx, cy, text, size, 0x431605, false);
	if (grey)
		for (size_t i = 3; i < o.px.size(); i += 4) o.px[i] = (uint8_t)(o.px[i] * 45 / 100);
	return o;
}

namespace {
// a sunken trough: dark ground, dark at the upper left edge, light at the lower right
void Trough(Picture &p, double x0, double y0, double w, double h, double s)
{
	for (int py = std::max(0, (int)(y0 - 4 * s)); py < std::min((double)p.h, y0 + h + 4 * s); py++)
		for (int px = std::max(0, (int)(x0 - 4 * s)); px < std::min((double)p.w, x0 + w + 4 * s); px++) {
			const double x = (px + .5 - x0 - w / 2) / s, y = (py + .5 - y0 - h / 2) / s, d = BoxDist(x, y, w / 2 / s, h / 2 / s, 3);
			const bool upper = (y + h / 2 / s) + (x + w / 2 / s) * 0 < 2 || x + w / 2 / s < 2;
			Mix(p.At(px, py), upper ? C3{70, 28, 14} : C3{212, 124, 66}, Cover((d - 2) * s));
			Mix(p.At(px, py), {15, 4, 3}, Cover(d * s));
			if (d < 0) Mix(p.At(px, py), {54, 20, 12}, .5 * Step((y + h / 2 / s) / (h / s)));
		}
}
} // namespace

size_t StartScreen::CaretAt(double x) const
{
	const double size = 21 * m_s, room = m_field.w - 24 * m_s;
	const std::string &a = m_view.address;
	const double at = Art::TextWidth(a.substr(0, m_view.caret), size), shift = std::max(0.0, at - room);
	x -= m_field.x + 12 * m_s - shift;
	size_t best = 0;
	double off = 1e9, w = 0;
	for (size_t i = 0; i <= a.size(); i++) {
		if (std::fabs(w - x) < off) { off = std::fabs(w - x); best = i; }
		if (i < a.size()) w += Art::TextWidth(a.substr(i, 1), size);
	}
	return best;
}

void StartScreen::DrawField(Picture &p, uint64_t now)
{
	const double s = m_s, size = 21 * s, room = m_field.w - 24 * s;
	Trough(p, m_field.x, m_field.y, m_field.w, m_field.h, s);
	const std::string &a = m_view.address;
	const double at = Art::TextWidth(a.substr(0, m_view.caret), size), shift = std::max(0.0, at - room), mid = m_field.y + m_field.h / 2;
	Picture in;
	in.Create((int)(room + 8 * s), (int)m_field.h, 0);
	if (in.Empty()) return;
	const double x0 = 4 * s - shift, y0 = m_field.h / 2;
	if (m_view.all && !a.empty()) {
		const double w = Art::TextWidth(a, size);
		for (int y = std::max(0, (int)(y0 - size * .7)); y < std::min((double)in.h, y0 + size * .7); y++)
			for (int x = std::max(0, (int)x0); x < std::min((double)in.w, x0 + w); x++) Mix(in.At(x, y), {150, 78, 34}, 1);
	}
	Art::Text(in, x0, y0 + size * .3, a, size, 0xfae0b8, false);
	p.Blend(in, (int)(m_field.x + 8 * s), (int)m_field.y);
	if (m_view.typing && !m_view.all && (now / 530) % 2 == 0) {
		const int cx = (int)(m_field.x + 12 * s + at - shift), t = std::max(1, (int)(1.6 * s));
		for (int y = std::max(0, (int)(mid - size * .62)); y < std::min((double)p.h, mid + size * .62); y++)
			for (int x = cx; x < std::min(cx + t, p.w); x++) Mix(p.At(x, y), {255, 226, 170}, 1);
	}
}

void StartScreen::DrawBar(Picture &p, uint64_t now)
{
	const double s = m_s;
	Trough(p, m_bar.x, m_bar.y, m_bar.w, m_bar.h, s);
	const double g = 4 * s, w = m_bar.w - 2 * g, h = m_bar.h - 2 * g;
	double from = 0, to = Clamp(m_view.part, 0, 1);
	if (m_view.part < 0) {                                      // nobody knows the size: a piece that goes to and fro
		const double t = (double)(now % 2600) / 1300, q = Step(t < 1 ? t : 2 - t);
		from = q * .78;
		to = from + .22;
	}
	const double xa = m_bar.x + g + from * w, xb = m_bar.x + g + to * w;
	for (int py = std::max(0, (int)(m_bar.y + g)); py < std::min((double)p.h, m_bar.y + g + h); py++)
		for (int px = std::max(0, (int)xa); px < std::min((double)p.w, xb + 1); px++) {
			const double a = Clamp(std::min(px + 1 - xa, xb - px), 0, 1), q = (py + .5 - m_bar.y - g) / h;
			double li = 1.12 - .45 * q + .06 * (Fbm(px / s * .06, py / s * .8, 2) - .4) * 3;
			if (q < .12) li += .2;
			if (q > .88) li -= .2;
			Mix(p.At(px, py), C3{228, 142, 62} * li, a);
		}
	Art::TextCentred(p, m_bar.x + m_bar.w / 2, m_underY, m_view.under, 19 * s, kPale);
}

const Picture &StartScreen::Paint(uint64_t now, bool &changed)
{
	if (Moving() && now / 40 != m_tick) { m_tick = now / 40; m_dirty = true; }
	changed = m_dirty;
	if (!m_dirty || m_w < 1) return m_out;
	m_dirty = false;
	if (m_woodStale) { Wood(); m_baseStale = true; }
	const double s = m_s;
	if (m_baseStale) {
		m_baseStale = false;
		m_base = m_wood;
		// the board: a frame of the lighter wood round a dark ground, its shadow on the door
		const Box &b = m_board;
		for (int py = std::max(0, (int)(b.y - 4 * s)); py < std::min((double)m_h, b.y + b.h + 18 * s); py++)
			for (int px = std::max(0, (int)(b.x - 4 * s)); px < std::min((double)m_w, b.x + b.w + 18 * s); px++) {
				uint8_t *p = m_base.At(px, py);
				const double x = (px + .5 - b.x) / s, y = (py + .5 - b.y) / s, w = b.w / s, h = b.h / s;
				const double d = BoxDist(x - w / 2, y - h / 2, w / 2, h / 2, 2);
				Mix(p, {8, 2, 1}, .7 * (1 - Step((BoxDist(x - w / 2 - 5, y - h / 2 - 6, w / 2, h / 2, 2) + 3) / 14)));
				const double l = x, r = w - x, t = y, u = h - y, m = std::min({l, r, t, u});
				if (d * s > 1) continue;
				C3 c;
				if (m < 13) {
					const bool side = m == l || m == r;
					c = (side ? Burl(x + 300, y * .5) : Burl(y + 300, x * .5)) * Raised(m == l ? -1 : m == r ? 1 : 0, m == t ? -1 : m == u ? 1 : 0, m / 13);
				} else {
					c = Dark(x, y) * (.45 + .55 * Step((std::min(l, t) - 13) / 16)) * (.75 + .25 * Step((m - 13) / 10));
				}
				Mix(p, c, Cover(d * s));
			}
		if (!m_lines.empty()) {
			const Line &t = m_lines[0];
			const double cy = t.y + 27 * s;
			for (int py = std::max(0, (int)(cy - 9 * s)); py < std::min((double)m_h, cy + 9 * s); py++)
				for (int px = std::max(0, (int)(t.x - 95 * s)); px < std::min((double)m_w, t.x + 95 * s); px++) {
					const double x = (px + .5 - t.x) / s, y = (py + .5 - cy) / s;
					Mix(m_base.At(px, py), {12, 3, 2}, Flourish(x - 1.2, y - 1.2));
					Mix(m_base.At(px, py), {206, 122, 62}, Flourish(x, y));
				}
		}
		for (const auto &l : m_lines) Art::TextCentred(m_base, l.x, l.y, l.s, l.size, l.rgb);
	}
	m_out = m_base;
	if (m_view.field) DrawField(m_out, now);
	if (m_view.bar) DrawBar(m_out, now);
	for (const auto &p : m_places) {
		if (p.id == kField) continue;
		const Button *b = nullptr;
		static const Button paste{kPaste, "Paste", false};
		for (const auto &q : m_view.buttons) if (q.id == p.id) b = &q;
		if (p.id == kPaste) b = &paste;
		if (!b) continue;
		int state = b->grey ? 0 : m_down == p.id && (m_over == p.id) ? 1 : m_light == p.id || (m_over == p.id && m_down == kNone) ? 2 : 0;
		if (Plant == 3 && state == 1) state = 0;
		const Picture &q = Plate((int)p.w, (int)p.h, b->text, state, b->grey);
		m_out.Blend(q, (int)p.x - (q.w - (int)p.w) / 2, (int)p.y - (q.h - (int)p.h) / 2);
	}
	return m_out;
}

// ---- input
namespace {
bool In(const StartScreen::Place &p, double x, double y, double more) { return x >= p.x - more && y >= p.y - more && x < p.x + p.w + more && y < p.y + p.h + more; }
} // namespace

void StartScreen::Point(double x, double y)
{
	int over = kNone;
	for (const auto &p : m_places) if (In(p, x, y, p.id == m_down ? 12 * m_s : 0)) { over = p.id; break; }
	if (over != m_over) { m_over = over; m_dirty = true; }
}

void StartScreen::Leave() { if (m_over != kNone) { m_over = kNone; m_dirty = true; } }

bool StartScreen::Press(double x, double y, uint64_t now)
{
	Point(x, y);
	m_down = kNone;
	if (m_view.normal != kNone && !m_view.marked) m_light = kNone;   // (the light belongs to the keys)
	m_dirty = true;
	if (now - m_since < kDeaf && Plant != 4) return false;
	for (const auto &b : m_view.buttons) if (b.id == m_over && b.grey) return false;
	m_down = m_over;
	return m_down != kNone;
}

int StartScreen::Release(double x, double y)
{
	Point(x, y);
	const int id = m_down != kNone && m_down == m_over ? m_down : (int)kNone;
	m_down = kNone;
	m_dirty = true;
	return id;
}

int StartScreen::Pressed(Key k, uint64_t now)
{
	if (k == Key::Back) return now - m_since < kDeaf ? (int)kNone : m_view.back;
	std::vector<int> can;
	for (const auto &p : m_places) {
		bool grey = p.id == kField;
		for (const auto &b : m_view.buttons) grey |= b.id == p.id && b.grey;
		if (!grey) can.push_back(p.id);
	}
	if (can.empty()) return kNone;
	auto at = std::find(can.begin(), can.end(), m_light);
	m_dirty = true;
	if (k == Key::Next || k == Key::Before) {
		if (at == can.end()) m_light = k == Key::Next ? can.front() : can.back();
		else m_light = can[(size_t)((at - can.begin() + (k == Key::Next ? 1 : (int)can.size() - 1)) % (int)can.size())];
		return kNone;
	}
	if (now - m_since < kDeaf) return kNone;
	if (at != can.end()) return m_light;
	return k == Key::Enter && std::find(can.begin(), can.end(), m_view.normal) != can.end() ? m_view.normal : (int)kNone;
}

} // namespace pbapp
