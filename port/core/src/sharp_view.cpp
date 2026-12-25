// sharp_view.cpp -- HDU1, HDG1 (pb/sharp_view.h), version 2.
#include "pb/sharp_view.h"
#include "pb/region.h"
#include "pb/housing.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <numeric>
#include <sstream>
#include <thread>

namespace pb {
namespace housing {

namespace {
constexpr double kPi = 3.14159265358979323846;
using Clock = std::chrono::steady_clock;
constexpr int kPhases = 8;                                    // (GroundOf) so many places between two pixels of the output are made for later
constexpr auto kLookAgain = std::chrono::seconds(3);          // a picture that is not in the folder may be made meanwhile

// the part of B from X0, Y0 on (KX and KY of its pixels for one of the new ones) as W x H pixels R G B A: Lanczos, three lobes. Of its rows only as many
// are held as one new row needs
void Part(const HdUi::Big &b, double x0, double y0, double kx, double ky, int W, int H, std::vector<uint8_t> &o)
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
	const std::vector<Tap> X = taps(x0, kx, W, b.w), Y = taps(y0, ky, H, b.h);
	size_t hold = 1;
	for (const Tap &t : Y) hold = std::max(hold, t.k.size());
	const size_t row = (size_t)W * 4;
	std::vector<float> a(row * hold), line(row);
	std::vector<int> has(hold, -1);
	const bool solid = b.mask.empty();
	auto get = [&](int y) -> const float * {                     // row Y of B, W pixels wide
		float *const at = &a[(size_t)y % hold * row], *d = at;
		if (has[(size_t)y % hold] == y) return at;
		has[(size_t)y % hold] = y;
		const uint8_t *q = b.bits.data() + b.row * (size_t)(b.bottomUp ? b.h - 1 - y : y), *m = solid ? nullptr : b.mask.data() + (size_t)y * (size_t)b.w;
		for (const Tap &t : X) {
			const uint8_t *s = q + (size_t)t.first * 3;
			float r = 0, g = 0, l = 0, v = solid ? 255.f : 0.f;
			for (float k : t.k) { l += s[0] * k; g += s[1] * k; r += s[2] * k; s += 3; }
			if (m) for (size_t j = 0; j < t.k.size(); j++) v += m[(size_t)t.first + j] * t.k[j];
			*d++ = r; *d++ = g; *d++ = l; *d++ = v;
		}
		return at;
	};
	o.resize(row * (size_t)H);
	for (int y = 0; y < H; y++) {
		std::fill(line.begin(), line.end(), .5f);
		const Tap &t = Y[(size_t)y];
		for (size_t j = 0; j < t.k.size(); j++) {
			const float *q = get(t.first + (int)j), k = t.k[j];
			for (size_t i = 0; i < row; i++) line[i] += q[i] * k;
		}
		for (size_t i = 0; i < row; i++) o[(size_t)y * row + i] = (uint8_t)std::min(255.f, std::max(0.f, line[i]));
	}
}

// a surface's pixel as the frame has it (5 bits a colour); -1: a kind of surface the game does not show
int PixelOf(const Surface &s, int x, int y)
{
	if (s.HasMask() && s.Mask() && s.Mask()->HasPixels() && s.Mask()->RawPixel((uint32_t)x, y)) return 0x1f;   // (its pure blue was made black)
	if (s.Depth() == 16) return (int)(s.RawPixel((uint32_t)x, y) & 0x7fff);
	if (s.Depth() != 24) return -1;
	const ColorRef c = s.GetPixel((uint32_t)x, y);
	return (int)((c & 255) >> 3 << 10 | (c >> 8 & 255) >> 3 << 5 | (c >> 16 & 255) >> 3);
}
} // namespace

struct SharpView::Known {
	int w = 0, h = 0, entry = -1;                             // ENTRY: of the file; -1: a file of the folder
	std::string name;                                         // there
	std::vector<uint16_t> own;                                // the old pixels, from the game (a file of the folder does not have them)
	bool there = false, bad = false;                          // the file is there; it cannot be used
	Clock::time_point looked{};
	std::shared_ptr<HdUi::Big> big;
	int scale = 0;                                            // (0: not known yet)
	uint64_t used = 0;
	size_t Large() const { const size_t z = scale ? (size_t)scale : 4; return (size_t)w * (size_t)h * z * z; }
};

struct SharpView::Job {
	Key key;
	int known = -1, w = 0, h = 0, entry = -1, scale = 0;
	std::shared_ptr<const HdUi> hd;
	std::string path, name;
	std::shared_ptr<HdUi::Big> big;                           // unpacked already
	bool keep = false;
	int x = 0, y = 0, W = 0, H = 0;
	Rect clip{0, 0, 0, 0};
	double aside = 0, zoom = 1;
	bool flip = false;
	int ground = -1, tall = 0;                                // (>= 0) a whole tile, TALL pixels of the frame, so many 600ths below a pixel of the output
	bool ahead = false;                                       // SNP4: for a screen that may come
	bool idle = false;                                        // for later: nobody waits for it
	Drawn out;
};

struct SharpView::Shared {
	struct Now { Key key; bool idle; };                       // (idle: it is for later)
	std::mutex m;
	std::condition_variable work, idle;
	std::deque<Job> todo, done;
	std::vector<Now> now;                                     // those in work, one for each thread that has something (SNP1: up to three threads)
	Now *Of(const Key &k) { for (Now &n : now) if (n.key == k) return &n; return nullptr; }
	bool stop = false;
	int threads = 0;
	std::atomic<bool> arrived{false};
};

SharpView::SharpView(std::shared_ptr<const HdUi> hd, std::function<void()> wake) : m_hd(std::move(hd)), m_wake(std::move(wake)) {}

SharpView::~SharpView()
{
	if (!m_shared) return;
	std::unique_lock<std::mutex> l(m_shared->m);
	m_shared->stop = true;
	m_shared->todo.clear();
	m_shared->work.notify_all();
	m_shared->idle.wait(l, [&] { return m_shared->now.empty(); });   // (the one in work is finished: WAKE must not come after this)
}

int SharpView::Between(int y, int H, int *whole)
{
	const int n = y * H, q = n >= 0 ? n / kH : -((-n + kH - 1) / kH);
	if (whole) *whole = q;
	return n - q * kH;
}

SharpView::Key SharpView::KeyOf(const Piece &p) const
{
	if (p.ground) return {p.known, p.x, Between(p.y, m_H, nullptr), p.clip.left, p.whole.bottom - p.whole.top, p.clip.right, -1, m_W, m_H, (int)(p.zoom * 4096 + .5), p.flip};
	return {p.known, p.x, p.y, p.clip.left, p.clip.top, p.clip.right, p.clip.bottom, m_W, m_H, (int)(p.zoom * 4096 + .5), p.flip};
}

int SharpView::FromPack(int entry)
{
	for (size_t i = 0; i < m_known.size(); i++) if (m_known[i].entry == entry) return (int)i;
	const HdUi::Entry &e = m_hd->At(entry);
	Known k;
	k.w = e.w;
	k.h = e.h;
	k.entry = entry;
	k.scale = e.scale;
	k.there = true;
	m_known.push_back(std::move(k));
	return (int)m_known.size() - 1;
}

// the sharper picture for the part SRC of a surface of the game, or -1
int SharpView::Lookup(const Surface &s, const pbwin::RECT &src, bool cut)
{
	const int w = src.right - src.left, h = src.bottom - src.top;
	if (w < 1 || h < 1 || w > 2048 || h > 2048 || (s.Depth() != 16 && s.Depth() != 24)) return -1;
	uint64_t sum = 1469598103934665603u ^ (uint64_t)w << 32 ^ (uint64_t)h;
	const int step = w * h > 20000 ? 4 : 1;                      // (a large one by every fourth row: this is done with each frame that changes)
	for (int y = 0; y < h; y += step)
		for (int x = 0; x < w; x++) sum = (sum ^ (uint64_t)PixelOf(s, src.left + x, src.top + y)) * 1099511628211u;
	const auto it = m_seen.find(sum);
	int k = it == m_seen.end() ? -1 : it->second;
	if (it == m_seen.end()) {
		std::vector<uint16_t> px((size_t)w * (size_t)h);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) px[(size_t)y * (size_t)w + (size_t)x] = (uint16_t)PixelOf(s, src.left + x, src.top + y);
		int e = m_hd->Find(w, h, px.data(), false, true);
		if (e < 0 && cut) e = m_hd->Find(w, h, px.data(), true);   // (UIX1: the bare plate, without what is round it)
		if (e >= 0) k = FromPack(e);
		else if (!m_hd->Folder().empty()) {
			Known q;
			q.w = w;
			q.h = h;
			q.name = HdUi::NameOf(w, h, px.data());
			for (size_t i = 0; i < m_known.size() && k < 0; i++) if (m_known[i].name == q.name) k = (int)i;
			if (k < 0) {
				m_known.push_back(std::move(q));
				k = (int)m_known.size() - 1;
			}
		}
		m_seen[sum] = k;
	}
	if (k < 0) return -1;
	Known &q = m_known[(size_t)k];
	if (q.bad) return -1;
	if (!q.there) {
		const auto now = Clock::now();
		if (q.looked != Clock::time_point{} && now - q.looked < kLookAgain) return -1;
		q.looked = now;
		std::error_code ec;
		q.there = std::filesystem::is_regular_file(std::filesystem::u8path(m_hd->Folder() + "/" + q.name), ec);
		if (!q.there) return -1;
	}
	if (q.entry < 0 && q.own.empty()) {
		q.own.resize((size_t)w * (size_t)h);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) q.own[(size_t)y * (size_t)w + (size_t)x] = (uint16_t)PixelOf(s, src.left + x, src.top + y);
	}
	return k;
}

// what the frame is made of, the lowest first
std::vector<SharpView::Piece> SharpView::Pieces(const std::vector<uint16_t> &shown, const ShownPictures &pictures, const Middle &middle)
{
	std::vector<Piece> o;
	auto best = [&](int w, int h, int x0, int y0, int wide, int step, double least) {   // what no object tells: found by its look
		int k = -1;
		for (int i = 0; i < (int)m_hd->Count(); i++) {
			const HdUi::Entry &e = m_hd->At(i);
			if (e.w != w || e.h != h || e.cut) continue;
			long same = 0, all = 0;
			for (int y = step / 2; y < h; y += step)
				for (int x = step / 2; x < wide; x += step) {
					const uint16_t v = e.old[(size_t)y * (size_t)w + (size_t)x];
					if (v == 0x1f) continue;
					all++;
					same += shown[(size_t)(y0 + y) * kW + (size_t)(x0 + x)] == v;
				}
			const double s = all ? (double)same / (double)all : 0;
			if (s > least) { least = s; k = i; }
		}
		if (k < 0) return;
		Piece p;
		p.known = FromPack(k);
		p.x = x0;
		p.y = y0;
		p.clip = Rect{x0, y0, x0 + wide, y0 + h};
		o.push_back(p);
	};
	if (pictures.empty()) best(kW, kH, 0, 0, kW, 9, .12);
	// what has changed in each row; and beside the box in front (the pictures behind it need not be looked at again because its text is scrolled)
	struct Row { int l = kW, r = 0; } none;
	std::vector<Row> rows((size_t)kH, none), beside[2][2]{{rows, rows}, {rows, rows}};   // (beside the box, beside its text; to the left, to the right)
	int top = 0;
	for (const ShownPicture &q : pictures) top = std::max(top, q.layer);
	if (m_shown.size() == shown.size()) {
		auto look = [&](int y, int from, int to, Row &o) {
			const uint16_t *a = &shown[(size_t)y * kW], *b = &m_shown[(size_t)y * kW];
			if (from >= to || std::equal(a + from, a + to, b + from)) return;
			o = Row{from, to};
			while (a[o.l] == b[o.l]) o.l++;
			while (a[o.r - 1] == b[o.r - 1]) o.r--;
		};
		for (int y = 0; y < kH; y++) {
			look(y, 0, kW, rows[(size_t)y]);
			for (int k = 0; k < 2; k++) {
				const Rect &b = k ? middle.text : middle.box;
				const bool in = middle.Any() && y >= b.top && y < b.bottom;
				look(y, 0, in ? std::max(0, b.left) : kW, beside[k][0][(size_t)y]);
				if (in) look(y, std::max(0, std::min(kW, b.right)), kW, beside[k][1][(size_t)y]);
			}
		}
	}
	else m_told.clear();
	const std::vector<Told> old = std::move(m_told);
	m_told.clear();
	auto again = [&](const ShownPicture &q, size_t at) -> const Told * {
		for (const size_t i : {at, at + old.size() - pictures.size()}) {
			if (i >= old.size()) continue;
			const Told &t = old[i];
			const ShownPicture &o = t.q;
			auto same = [](const pbwin::RECT &a, const pbwin::RECT &b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; };
			if (t.s.get() != &q.s->Data() || t.as.get() != (q.as ? &q.as->Data() : nullptr) || o.s != q.s || o.as != q.as || !same(o.src, q.src) || !same(o.clip, q.clip) || o.x != q.x || o.y != q.y || o.ax != q.ax || o.ay != q.ay
				|| o.button != q.button || o.mask != q.mask || o.zoom != q.zoom || o.flip != q.flip || o.ground != q.ground || o.layer != q.layer) continue;
			bool touched = false;
			for (int y = std::max(0, (int)q.clip.top); y < std::min(kH, (int)q.clip.bottom) && !touched; y++) {
				auto in = [&](const Row &w) { return w.l < q.clip.right && w.r > q.clip.left; };
				const auto &b = beside[q.layer >= top];
				touched = q.ground ? in(rows[(size_t)y]) : in(b[0][(size_t)y]) || in(b[1][(size_t)y]);
			}
			if (!touched) return &t;
		}
		return nullptr;
	};
	const auto began = Clock::now();
	bool first = true;
	for (size_t at = 0; at < pictures.size(); at++) {
		const ShownPicture &q = pictures[at];
		m_told.emplace_back();
		if (!q.s || !q.s->HasPixels()) continue;
		Told &told = m_told.back();
		told.q = q;
		told.s = q.s->Hold();
		if (q.as) told.as = q.as->Hold();
		told.asked = began;
		if (const Told *t = again(q, at); t && (t->has ? !m_known[(size_t)t->p.known].bad : m_hd->Folder().empty() || began - t->asked < kLookAgain)) {   // (one that is not there may come: Lookup asks again)
			told.has = t->has;
			told.asked = t->asked;
			told.p = t->p;
			if (told.has) o.push_back(told.p);
			if (first && !o.empty()) best(650, 540, 76, 42, 648, 9, .2);
			first = false;
			continue;
		}
		Piece p;
		p.clip = Rect{std::max(0, (int)q.clip.left), std::max(0, (int)q.clip.top), std::min(kW, (int)q.clip.right), std::min(kH, (int)q.clip.bottom)};
		if (p.clip.right > p.clip.left && p.clip.bottom > p.clip.top) {
			p.known = Lookup(*q.s, q.src, q.zoom != 1);
			p.zoom = q.zoom;
			p.whole = p.clip;
			p.flip = q.flip;
			if (p.known >= 0 && q.as && (q.zoom != 1 || q.flip)) {
				const Rect whole{q.ax, q.ay, q.ax + q.as->Width(), q.ay + q.as->Height()};
				p.ground = q.ground && !q.flip && !PlantSeams && q.y == q.ay && RectIntersect(whole, p.clip).bottom == p.clip.bottom;
				p.lookAt = p.ground ? whole : p.clip;                  // (a text's ground is looked at once: it goes on and on)
				if (p.ground && m_tileLook && m_tileOf.get() == &q.as->Data() && m_tileKnown == p.known && m_tileLook->size() == (size_t)q.as->Width() * (size_t)q.as->Height()) p.look = m_tileLook;
				else {
					auto look = std::make_shared<std::vector<uint16_t>>();
					for (int y = p.lookAt.top; y < p.lookAt.bottom; y++)
						for (int x = p.lookAt.left; x < p.lookAt.right; x++) {
							const bool in = x >= q.ax && y >= q.ay && x < q.ax + q.as->Width() && y < q.ay + q.as->Height();
							look->push_back(in ? (uint16_t)PixelOf(*q.as, x - q.ax, y - q.ay) : (uint16_t)0x1f);
						}
					p.look = std::move(look);
					if (p.ground) {
						m_tileLook = p.look;
						m_tileOf = q.as->Hold();
						m_tileKnown = p.known;
					}
				}
				if (!PlantSeams) p.whole = whole;
			}
			p.x = q.x;
			p.y = q.y;
			p.button = q.button;
			p.mask = q.mask;
			if (p.known >= 0) {
				o.push_back(p);
				told.has = true;
				told.p = p;
			}
		}
		if (first && !o.empty()) best(650, 540, 76, 42, 648, 9, .2);   // (Focus Point's ground: the game draws 648 of its 650 columns)
		first = false;
	}
	return o;
}

const SharpView::Drawn *SharpView::DrawnOf(const Piece &p) const
{
	const auto it = m_drawn.find(KeyOf(p));
	return it == m_drawn.end() || it->second.px.empty() ? nullptr : &it->second;
}

SharpView::Job SharpView::JobOf(const Piece &p) const
{
	const Known &k = m_known[(size_t)p.known];
	Job j;
	j.key = KeyOf(p);
	j.known = p.known;
	j.w = k.w;
	j.h = k.h;
	j.entry = k.entry;
	j.scale = k.scale;
	j.hd = m_hd;
	if (k.entry < 0) {
		j.path = m_hd->Folder() + "/" + k.name;
		j.name = k.name;
	}
	j.big = k.big;
	j.keep = k.Large() <= kBig;
	j.x = p.x;
	j.y = p.y;
	j.clip = p.clip;
	j.W = m_W;
	j.H = m_H;
	j.aside = PlantAside ? 3 : 0;
	j.zoom = p.zoom;
	j.flip = p.flip;
	if (p.ground) {
		j.ground = Between(p.y, m_H, nullptr);
		j.tall = p.whole.bottom - p.whole.top;
	}
	return j;
}

void SharpView::Run(Job &j, std::shared_ptr<HdUi::Big> &big, Drawn &d)
{
	d = Drawn();
	big = j.big;
	if (!big) {
		auto b = std::make_shared<HdUi::Big>();
		if (j.entry >= 0 ? !j.hd->Get(j.entry, *b) : !HdUi::Load(j.path, j.name, j.w, j.h, *b, j.scale)) return;   // (it cannot be read: today's)
		big = b;
	}
	const double kx = (double)j.W / kW, ky = (double)j.H / kH;
	d.x = (int)std::floor(j.clip.left * kx);
	d.y = (int)std::floor(j.clip.top * ky);
	d.w = std::min(j.W, (int)std::ceil(j.clip.right * kx)) - d.x;
	d.h = std::min(j.H, (int)std::ceil(j.clip.bottom * ky)) - d.y;
	if (j.ground >= 0) {
		d.y = 0;                                                // (from the pixel its upper edge lies in)
		d.h = (j.ground + j.tall * j.H + kH - 1) / kH;
	}
	if (d.w < 1 || d.h < 1) return;
	const double z = j.scale / j.zoom;
	const double y0 = j.ground >= 0 ? -(double)j.ground / j.H * z : j.flip ? j.h * (double)j.scale - ((d.y + d.h) / ky - j.y) * z : (d.y / ky - j.y) * z;
	Part(*big, (d.x / kx - j.x + j.aside) * z, y0, z / kx, z / ky, d.w, d.h, d.px);
	d.solid = big->mask.empty();
	if (j.flip)                                                // (made from its lower end up)
		for (int a = 0, b = d.h - 1; a < b; a++, b--) std::swap_ranges(d.px.begin() + (ptrdiff_t)a * d.w * 4, d.px.begin() + ((ptrdiff_t)a + 1) * d.w * 4, d.px.begin() + (ptrdiff_t)b * d.w * 4);
}

void SharpView::Thread(std::shared_ptr<Shared> s, std::function<void()> wake)
{
	for (;;) {
		Job j;
		{
			std::unique_lock<std::mutex> l(s->m);
			// (SNP4: for screens to come never by every thread: one stays free for what is seen now)
			s->work.wait(l, [&] { return s->stop || (!s->todo.empty() && (!s->todo.front().ahead || s->threads < 2 || std::count_if(s->now.begin(), s->now.end(), [](const Shared::Now &n) { return n.idle; }) < s->threads - 1)); });
			if (s->stop) return;
			j = std::move(s->todo.front());
			s->todo.pop_front();
			s->now.push_back({j.key, j.idle});
		}
		bool wakes = true;
		std::shared_ptr<HdUi::Big> big;
		try { Run(j, big, j.out); } catch (const std::exception &) { j.out = Drawn(); }   // (no memory: today's)
		j.big = j.keep ? big : nullptr;
		big.reset();
		j.hd.reset();
		const Key key = j.key;
		{
			std::lock_guard<std::mutex> l(s->m);
			const bool idle = j.idle = s->Of(key)->idle;
			s->done.push_back(std::move(j));
			if (!idle) s->arrived = true;
			wakes = !idle;
		}
		if (wake && wakes) wake();
		std::lock_guard<std::mutex> l(s->m);
		s->now.erase(s->now.begin() + (s->Of(key) - s->now.data()));
		s->idle.notify_all();
		s->work.notify_all();
		if (s->stop) return;
	}
}

bool SharpView::Arrived() const { return m_shared && m_shared->arrived; }

bool SharpView::Wanted() const
{
	if (!m_shared) return false;
	std::lock_guard<std::mutex> l(m_shared->m);
	if (m_shared->arrived || std::any_of(m_shared->now.begin(), m_shared->now.end(), [](const Shared::Now &n) { return !n.idle; })) return true;
	return std::any_of(m_shared->todo.begin(), m_shared->todo.end(), [](const Job &j) { return !j.idle; });
}

bool SharpView::Busy() const
{
	if (!m_shared) return false;
	std::lock_guard<std::mutex> l(m_shared->m);
	return !m_shared->todo.empty() || !m_shared->now.empty();
}

void SharpView::Settle()
{
	if (!m_shared) return;
	std::unique_lock<std::mutex> l(m_shared->m);
	m_shared->idle.wait(l, [&] { return m_shared->todo.empty() && m_shared->now.empty(); });
}

void SharpView::Drop()
{
	if (m_shared) {
		std::lock_guard<std::mutex> l(m_shared->m);
		m_shared->todo.clear();
	}
	m_drawn.clear();
	m_pieces.clear();
	m_known.clear();                                            // (and what is in work now is thrown away when it comes: see Make)
	m_seen.clear();
	m_told.clear();
	m_tileLook.reset();
	m_count++;
	m_shown = std::vector<uint16_t>();
	m_same = std::vector<uint8_t>();
	m_layer = Picture();
	m_any = false;
	m_middle = Middle();
	m_ground.clear();
}

size_t SharpView::Kept() const
{
	size_t n = m_layer.px.size() + m_shown.size() * 2 + m_same.size();
	for (const auto &d : m_drawn) n += d.second.px.size();
	for (const Known &k : m_known) n += k.own.size() * 2 + (k.big ? k.big->bits.size() + k.big->mask.size() : 0);
	return n;
}

// the pieces that are not drawn yet: small ones at once, the others by the thread; what it was to do for a screen that is gone is left
void SharpView::Make(const std::vector<Piece> &now)
{
	size_t room = kAtOnceAll;
	std::deque<Job> todo;
	for (const Piece &p : now) {
		Known &k = m_known[(size_t)p.known];
		k.used = m_count;
		const Key key = KeyOf(p);
		const auto it = m_drawn.find(key);
		Learn(p);
		if (it != m_drawn.end()) {
			if (it->second.ahead) { it->second.ahead = false; m_aheadUsed++; }
			it->second.used = m_count;
			continue;
		}
		const size_t cost = k.big ? (size_t)(p.clip.right - p.clip.left) * (size_t)(p.clip.bottom - p.clip.top) * 4 : k.Large();
		if ((k.big || cost <= kAtOnce) && cost <= room) {
			room -= cost;
			Job j = JobOf(p);
			std::shared_ptr<HdUi::Big> big;
			try { Run(j, big, j.out); } catch (const std::exception &) { j.out = Drawn(); }
			k.big = big;
			k.scale = j.scale;
			k.bad = !big;
			j.out.used = m_count;
			j.out.id = ++m_ids;
			m_drawn[key] = std::move(j.out);
			continue;
		}
		todo.push_back(JobOf(p));
	}
	// a text's ground is there: its other places between two pixels too, for the steps to come (at 1080 rows there are five)
	for (const Piece &p : now) {
		const Known &k = m_known[(size_t)p.known];
		const int a = std::max(1, std::gcd(m_H, kH)), n = kH / a;
		if (!p.ground || !k.big || n > kPhases || !DrawnOf(p)) continue;
		for (int i = 0; i < n; i++) {
			Job j = JobOf(p);
			j.key[2] = j.ground = i * a;
			j.idle = true;
			const auto it = m_drawn.find(j.key);
			if (it != m_drawn.end()) it->second.used = m_count;
			else todo.push_back(std::move(j));
		}
		break;
	}
	if (todo.empty() && !m_shared) return;
	Start();
	std::lock_guard<std::mutex> l(m_shared->m);
	for (auto i = todo.begin(); i != todo.end();) {
		Shared::Now *n = m_shared->Of(i->key);
		if (!n) { ++i; continue; }
		if (!i->idle) n->idle = false;                // (what it makes for later is wanted now: it says when it is there)
		i = todo.erase(i);
	}
	for (Job &j : m_shared->todo)                              // (what is for later stays, behind)
		if (j.ahead && std::none_of(todo.begin(), todo.end(), [&](const Job &n) { return n.key == j.key; })) todo.push_back(std::move(j));
	m_shared->todo = std::move(todo);
	if (!m_shared->todo.empty()) m_shared->work.notify_all();
}

void SharpView::Start()
{
	if (!m_shared) {
		m_shared = std::make_shared<Shared>();
		for (int n = std::clamp((int)std::thread::hardware_concurrency() - 1, 1, 3); n > 0; n--) m_shared->threads++, std::thread(Thread, m_shared, m_wake).detach();         // (~SharpView waits for what it is doing)
	}
}

void SharpView::Learn(const Piece &p)
{
	const Known &k = m_known[(size_t)p.known];
	if (m_memory.empty() || p.ground || p.mask || p.look || k.Large() <= kAtOnce) return;
	const int scene = housing::Scene().first;
	int n = 0;
	for (const Learnt &l : m_learnt) {
		if (l.entry == k.entry && l.name == k.name && l.p.x == p.x && l.p.y == p.y && l.p.button == p.button && l.p.flip == p.flip && l.p.zoom == p.zoom
			&& l.p.clip.left == p.clip.left && l.p.clip.top == p.clip.top && l.p.clip.right == p.clip.right && l.p.clip.bottom == p.clip.bottom) return;
		n += l.scene == scene;
	}
	if (n >= 12 || m_learnt.size() >= 80) return;
	Learnt l;
	l.scene = scene;
	l.entry = k.entry;
	l.w = k.w;
	l.h = k.h;
	l.name = k.name;
	l.p = p;
	m_learnt.push_back(std::move(l));
	m_learnNew = true;
}

void SharpView::Remember(const std::string &file)
{
	m_memory = file;
	m_learnt.clear();
	std::ifstream f(std::filesystem::u8path(file));
	std::string line;
	if (!std::getline(f, line) || line != "pb-ahead 1 " + std::to_string(m_hd->Count())) return;   // (of another HD file)
	while (m_learnt.size() < 80 && std::getline(f, line)) {
		std::istringstream s(line);
		Learnt l;
		if (!(s >> l.scene >> l.entry >> l.w >> l.h >> l.p.x >> l.p.y >> l.p.clip.left >> l.p.clip.top >> l.p.clip.right >> l.p.clip.bottom >> l.p.button >> l.p.flip >> l.p.zoom)) continue;
		s >> l.name;
		const Rect &c = l.p.clip;
		if (l.w < 1 || l.h < 1 || l.w > 2048 || l.h > 2048 || c.left < 0 || c.top < 0 || c.right > kW || c.bottom > kH || c.left >= c.right || c.top >= c.bottom || !(l.p.zoom > 0 && l.p.zoom < 16)) continue;
		if (l.entry < 0 ? l.name.empty() || l.name.find_first_of("/\\:") != std::string::npos : l.entry >= (int)m_hd->Count() || m_hd->At(l.entry).w != l.w || m_hd->At(l.entry).h != l.h) continue;
		m_learnt.push_back(std::move(l));
	}
}

bool SharpView::Ahead()
{
	if (m_memory.empty() || m_W < 1) return false;
	if (m_learnNew) {
		m_learnNew = false;
		std::ofstream f(std::filesystem::u8path(m_memory), std::ios::trunc);
		f << "pb-ahead 1 " << m_hd->Count() << "\n";
		for (const Learnt &l : m_learnt)
			f << l.scene << ' ' << l.entry << ' ' << l.w << ' ' << l.h << ' ' << l.p.x << ' ' << l.p.y << ' ' << l.p.clip.left << ' ' << l.p.clip.top << ' ' << l.p.clip.right << ' ' << l.p.clip.bottom
				<< ' ' << l.p.button << ' ' << l.p.flip << ' ' << l.p.zoom << ' ' << l.name << "\n";
	}
	size_t room = kKeep * 3 / 4;
	for (const auto &d : m_drawn) if (d.second.used != m_count) room -= std::min(room, d.second.px.size());
	std::vector<Job> jobs;
	for (Learnt &l : m_learnt) {
		int k = -1;
		if (l.entry >= 0) k = FromPack(l.entry);
		else {
			for (size_t i = 0; i < m_known.size() && k < 0; i++) if (m_known[i].name == l.name) k = (int)i;
			if (k < 0) {
				Known q;
				q.w = l.w;
				q.h = l.h;
				q.name = l.name;
				std::error_code ec;
				q.there = std::filesystem::is_regular_file(std::filesystem::u8path(m_hd->Folder() + "/" + q.name), ec);
				if (!q.there) continue;
				m_known.push_back(std::move(q));
				k = (int)m_known.size() - 1;
			}
		}
		if (m_known[(size_t)k].bad) continue;
		l.p.known = k;
		if (m_drawn.count(KeyOf(l.p))) continue;
		const size_t cost = (size_t)((double)(l.p.clip.right - l.p.clip.left) * m_H / kH * (l.p.clip.bottom - l.p.clip.top) * m_H / kH * 4);
		if (cost > room) break;
		room -= cost;
		Job j = JobOf(l.p);
		j.idle = j.ahead = true;
		jobs.push_back(std::move(j));
	}
	if (jobs.empty()) return false;
	Start();
	std::lock_guard<std::mutex> l(m_shared->m);
	bool any = false;
	for (Job &j : jobs) {
		const auto same = [&](const Job &o) { return o.key == j.key; };
		if (m_shared->Of(j.key) || std::any_of(m_shared->todo.begin(), m_shared->todo.end(), same) || std::any_of(m_shared->done.begin(), m_shared->done.end(), same)) continue;
		m_shared->todo.push_back(std::move(j));
		any = true;
	}
	if (any) m_shared->work.notify_all();
	return any;
}

void SharpView::Throw(const std::vector<Piece> &now)
{
	size_t n = 0;
	for (const auto &d : m_drawn) if (d.second.used != m_count) n += d.second.px.size();
	while (n > kKeep) {
		auto old = m_drawn.end();
		for (auto i = m_drawn.begin(); i != m_drawn.end(); ++i) if (i->second.used != m_count && !i->second.px.empty() && (old == m_drawn.end() || i->second.used < old->second.used)) old = i;
		if (old == m_drawn.end()) break;
		n -= old->second.px.size();
		m_drawn.erase(old);
	}
	for (size_t i = 0; i < m_known.size(); i++) {
		if (m_known[i].used == m_count) continue;
		m_known[i].big.reset();
		bool drawn = false;
		for (const auto &d : m_drawn) drawn |= d.first[0] == (int)i;
		if (!drawn) m_known[i].own = std::vector<uint16_t>();
	}
	(void)now;
}

// where MIDDLE is nothing but the ground of a text, wholly sharp: its pictures, row by row
void SharpView::GroundOf(const Middle &middle)
{
	m_ground.clear();
	if (!middle.Any() || PlantAll) return;
	const double kx = (double)m_W / kW, ky = (double)m_H / kH;
	size_t first = m_pieces.size(), last = 0;
	for (size_t i = 0; i < m_pieces.size(); i++) if (m_pieces[i].ground) { first = std::min(first, i); last = i; }
	for (const auto &q : middle.rows) {
		const Rect all{middle.left, q.first, middle.right, q.second}, o = Middle::Out(all, kx, ky, 0, 0, m_W, m_H);
		int y = o.top;
		for (size_t i = first; i < m_pieces.size(); i++) {
			const Piece &p = m_pieces[i];
			const Rect c = RectIntersect(p.clip, all);
			if (RectEmpty(c)) continue;
			const Drawn *d = m_piecesDrawn[i];
			if (i > last || !p.ground || p.button || p.mask || !d || !d->solid || p.clip.left > all.left || p.clip.right < all.right) { m_ground.clear(); return; }
			int top;
			Between(p.y, m_H, &top);
			const Rect t = Middle::Out(c, kx, ky, 0, 0, m_W, m_H);
			if (t.top != y || t.top < top || t.bottom > top + d->h || o.left < d->x || o.right > d->x + d->w) { m_ground.clear(); return; }
			m_ground.push_back(Tile{d->px.data(), d->id, d->x, top, d->w, d->h, Rect{o.left, t.top, o.right, t.bottom}});
			y = t.bottom;
		}
		if (y != o.bottom) { m_ground.clear(); return; }
	}
}

const std::vector<uint16_t> &SharpView::OldOf(const Known &k) const { return k.entry >= 0 ? m_hd->At(k.entry).old : k.own; }

// no known picture is to be seen in MIDDLE, nor was one till now: nowhere are five by five pixels those of one (less than that Zone eats away)
bool SharpView::Nothing(const Middle &middle, const std::vector<uint16_t> &shown) const
{
	if (!middle.Any() || PlantAll || m_same.size() != shown.size()) return false;
	const int w = middle.right - middle.left;
	std::vector<uint8_t> hit((size_t)w), rows((size_t)w);
	for (const auto &q : middle.rows) {
		for (int y = q.first - 1; y <= q.second; y++) {
			const uint8_t *s = &m_same[(size_t)y * kW + (size_t)middle.left - 1];
			if (std::find(s, s + w + 2, 1) != s + w + 2) return false;
		}
		std::fill(rows.begin(), rows.end(), (uint8_t)0);
		for (int y = q.first; y < q.second; y++) {
			std::fill(hit.begin(), hit.end(), (uint8_t)0);
			for (const Piece &p : m_pieces) {
				if (y < p.clip.top || y >= p.clip.bottom) continue;
				const int a = std::max(p.clip.left, middle.left), b = std::min(p.clip.right, middle.right);
				if (a >= b) continue;
				const uint16_t *v = p.look ? &(*p.look)[(size_t)(y - p.lookAt.top) * (size_t)(p.lookAt.right - p.lookAt.left)] - p.lookAt.left : &OldOf(m_known[(size_t)p.known])[(size_t)(y - p.y) * (size_t)m_known[(size_t)p.known].w] - p.x;
				const uint16_t *f = &shown[(size_t)y * kW];
				for (int x = a; x < b; x++) hit[(size_t)(x - middle.left)] |= v[x] == f[x];
			}
			int run = 0;
			for (int x = 0; x < w; x++) {                           // (ROWS: so many rows in a row have five pixels that end here)
				run = hit[(size_t)x] ? run + 1 : 0;
				rows[(size_t)x] = run >= 5 ? (uint8_t)std::min(5, rows[(size_t)x] + 1) : 0;
				if (rows[(size_t)x] == 5) return false;
			}
		}
	}
	return true;
}

bool SharpView::Update(const std::vector<uint16_t> &shown, const ShownPictures &pictures, int W, int H, Rect &changed)
{
	std::vector<Rect> parts;
	if (!Update(shown, pictures, W, H, parts, Middle())) return false;
	changed = parts[0];
	for (const Rect &r : parts) changed = Rect{std::min(changed.left, r.left), std::min(changed.top, r.top), std::max(changed.right, r.right), std::max(changed.bottom, r.bottom)};
	return true;
}

bool SharpView::Update(const std::vector<uint16_t> &shown, const ShownPictures &pictures, int W, int H, std::vector<Rect> &changed, const Middle &middle)
{
	changed.clear();
	if (!m_hd || shown.size() != (size_t)kW * kH || W < 1 || H < 1 || W > 8192 || H > 8192) return false;
	std::vector<Rect> came;                                     // (places of the frame that look different whatever SHOWN says)
	const bool all = m_shown.size() != shown.size() || W != m_W || H != m_H;
	if (W != m_W || H != m_H) m_drawn.clear();
	m_W = W;
	m_H = H;
	if (m_shared) {                                              // what the thread has made since
		std::deque<Job> done;
		{
			std::lock_guard<std::mutex> l(m_shared->m);
			done.swap(m_shared->done);
			m_shared->arrived = false;
		}
		for (Job &j : done) {
			if (j.key[7] != W || j.key[8] != H || j.known >= (int)m_known.size()) continue;
			Known &k = m_known[(size_t)j.known];
			if (k.entry != j.entry || k.name != j.name) continue;  // (from before Drop)
			if (j.out.px.empty()) k.bad = true;
			k.scale = j.scale;
			k.big = j.big;
			j.out.used = m_count;
			j.out.id = ++m_ids;
			j.out.ahead = j.ahead && j.idle;
			if (m_drawn.count(j.key) && j.idle) continue;
			if (!j.idle) came.push_back(Rect{std::max(0, j.clip.left), std::max(0, j.clip.top), j.clip.right, j.clip.bottom});
			m_drawn[j.key] = std::move(j.out);
		}
	}
	if (!all && came.empty() && middle == m_middle && shown == m_shown) return false;
	m_count++;
	const std::vector<Piece> now = Pieces(shown, pictures, middle);
	Make(now);
	for (int k = 0; k < 2; k++)                                  // a piece that came or went: its whole place
		for (const Piece &p : k ? now : m_pieces) {
			const std::vector<Piece> &o = k ? m_pieces : now;
			if (std::find(o.begin(), o.end(), p) == o.end()) came.push_back(p.clip);
		}
	m_pieces = now;
	m_piecesDrawn.clear();
	for (const Piece &p : m_pieces) m_piecesDrawn.push_back(DrawnOf(p));
	GroundOf(middle);
	if (m_layer.w != W || m_layer.h != H) {
		m_layer.Create(W, H, 0);
		m_same.assign(shown.size(), 0);
	}
	const Middle none = !m_ground.empty() || (!all && Nothing(middle, shown)) ? middle : Middle();
	if (!(none == m_middle)) for (const auto &q : m_middle.rows) came.push_back(Rect{m_middle.left, q.first, m_middle.right, q.second});   // (left as it was till now)
	m_middle = none;
	if (!m_ground.empty())                                      // (it is wholly sharp there: what lies beside it goes over into it)
		for (const auto &q : m_middle.rows)
			for (int y = q.first; y < q.second; y++) std::fill_n(&m_same[(size_t)y * kW + (size_t)m_middle.left], m_middle.right - m_middle.left, (uint8_t)1);
	if (m_middle.Any()) for (Rect &c : came) c = Rect{c.left - 4, c.top - 4, c.right + 4, c.bottom + 4};   // (Zone looks so far beside its place, and what came may end where the Middle begins)
	const std::vector<uint16_t> had = std::move(m_shown);
	m_shown = shown;
	Throw(now);
	for (const Rect &z : m_middle.Beside(kW, kH)) {
		Rect d{kW, kH, 0, 0};
		auto grow = [&](int x0, int y0, int x1, int y1) { if (x0 < x1 && y0 < y1) { d.left = std::min(d.left, x0); d.top = std::min(d.top, y0); d.right = std::max(d.right, x1); d.bottom = std::max(d.bottom, y1); } };
		for (const Rect &c : came) grow(std::max(c.left, z.left), std::max(c.top, z.top), std::min(c.right, z.right), std::min(c.bottom, z.bottom));
		if (all) d = z;
		else
			for (int y = z.top; y < z.bottom; y++) {
				const uint16_t *a = &shown[(size_t)y * kW], *b = &had[(size_t)y * kW];
				if (std::equal(a + z.left, a + z.right, b + z.left)) continue;
				int l = z.left, r = z.right;
				while (a[l] == b[l]) l++;
				while (a[r - 1] == b[r - 1]) r--;
				grow(l, y, r, y + 1);
			}
		if (d.right > d.left) changed.push_back(Zone(d, shown));
	}
	m_any = !m_ground.empty() || std::find(m_same.begin(), m_same.end(), 1) != m_same.end();
	return !changed.empty();
}

// D of the frame, and the little round it that depends on it, made anew; the part of the layer
Rect SharpView::Zone(const Rect &d, const std::vector<uint16_t> &shown)
{
	const int W = m_W, H = m_H;
	// where exactly the known picture is shown (OWNER: which piece, from 1 on); of that only what is at least 5 pixels across, and a pixel less at its edges
	const Rect far{std::max(0, d.left - 6), std::max(0, d.top - 6), std::min(kW, d.right + 6), std::min(kH, d.bottom + 6)};
	const int fw = far.right - far.left, fh = far.bottom - far.top;
	std::vector<uint8_t> m((size_t)fw * (size_t)fh, 0), t(m.size());
	std::vector<uint16_t> owner(m.size(), 0);
	for (size_t i = 0; i < m_pieces.size(); i++) {
		const Piece &p = m_pieces[i];
		const Known &k = m_known[(size_t)p.known];
		const std::vector<uint16_t> &old = OldOf(k);
		const Drawn *q = m_piecesDrawn[i];
		for (int y = std::max(far.top, p.clip.top); y < std::min(far.bottom, p.clip.bottom); y++)
			for (int x = std::max(far.left, p.clip.left); x < std::min(far.right, p.clip.right); x++) {
				const uint16_t v = p.look ? (*p.look)[(size_t)(y - p.lookAt.top) * (size_t)(p.lookAt.right - p.lookAt.left) + (size_t)(x - p.lookAt.left)] : old[(size_t)(y - p.y) * (size_t)k.w + (size_t)(x - p.x)];
				if (v == 0x1f) continue;
				uint16_t &o = owner[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)];
				if (PlantAll || shown[(size_t)y * kW + (size_t)x] == v) o = q ? (uint16_t)(i + 1) : 0;
				else if (!p.mask) o = 0;                          // (through an alpha map what lies under it may be seen)
			}
	}
	for (size_t i = 0; i < m.size(); i++) m[i] = owner[i] != 0;
	auto pass = [&](bool least) {                                // the smallest (else the largest) of nine; beyond the edge the edge itself. All are 0 or 1
		auto three = [least](const uint8_t *a, const uint8_t *b, const uint8_t *c, uint8_t *o, int n) {
			if (least) for (int i = 0; i < n; i++) o[i] = a[i] & b[i] & c[i];
			else for (int i = 0; i < n; i++) o[i] = a[i] | b[i] | c[i];
		};
		for (int y = 0; y < fh; y++) {
			const uint8_t *v = &m[(size_t)y * (size_t)fw];
			uint8_t *o = &t[(size_t)y * (size_t)fw];
			if (fw > 2) three(v, v + 1, v + 2, o + 1, fw - 2);
			for (int x : {0, fw - 1}) { const uint8_t a = v[std::max(0, x - 1)], b = v[x], c = v[std::min(fw - 1, x + 1)]; o[x] = least ? a & b & c : a | b | c; }
		}
		for (int y = 0; y < fh; y++) three(&t[(size_t)std::max(0, y - 1) * (size_t)fw], &t[(size_t)y * (size_t)fw], &t[(size_t)std::min(fh - 1, y + 1) * (size_t)fw], &m[(size_t)y * (size_t)fw], fw);
	};
	pass(true);
	pass(true);
	pass(false);
	const Rect near{std::max(0, d.left - 3), std::max(0, d.top - 3), std::min(kW, d.right + 3), std::min(kH, d.bottom + 3)};
	for (int y = near.top; y < near.bottom; y++)
		for (int x = near.left; x < near.right; x++) m_same[(size_t)y * kW + (size_t)x] = m[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)];
	// the layer; under the pieces the frame itself (at a soft edge without a sharper picture below)
	const double kx = (double)W / kW, ky = (double)H / kH;
	const Rect r{std::max(0, (int)std::floor((near.left - 1) * kx)), std::max(0, (int)std::floor((near.top - 1) * ky)), std::min(W, (int)std::ceil((near.right + 1) * kx)), std::min(H, (int)std::ceil((near.bottom + 1) * ky))};
	std::vector<int> ix((size_t)W), sx((size_t)W);
	std::vector<float> fx((size_t)W);
	for (int x = r.left; x < r.right; x++) {
		const double u = std::min(kW - 1.0, std::max(0.0, (x + .5) / kx - .5));
		ix[(size_t)x] = std::min(kW - 2, (int)u);
		fx[(size_t)x] = (float)(u - ix[(size_t)x]);
		sx[(size_t)x] = std::min(kW - 1, (int)((x + .5) / kx));
	}
	const int rw = r.right - r.left;
	std::vector<uint16_t> over((size_t)rw * (size_t)(r.bottom - r.top), 0);   // the last piece (from 1 on) that covers all: nothing under it need be drawn
	for (size_t i = 0; i < m_pieces.size(); i++) {
		const Piece &p = m_pieces[i];
		const Drawn *q = m_piecesDrawn[i];
		if (!q || p.button || p.mask || !q->solid) continue;
		int qy = q->y;
		if (p.ground) Between(p.y, H, &qy);
		const int from = std::max(r.left, q->x), to = std::min(r.right, q->x + q->w);
		if (from >= to) continue;
		for (int y = std::max(r.top, qy); y < std::min(r.bottom, qy + q->h); y++) {
			const double fy = (y + .5) / ky;
			if (std::min(fy - p.clip.top, p.clip.bottom - fy) < 0) continue;
			const uint8_t *s = &q->px[((size_t)(y - qy) * (size_t)q->w + (size_t)(from - q->x)) * 4] + 3;
			uint16_t *v = &over[(size_t)(y - r.top) * (size_t)rw + (size_t)(from - r.left)];
			for (int x = from; x < to; x++, s += 4, v++) if (*s == 255) *v = (uint16_t)(i + 1);
		}
	}
	for (int y = r.top; y < r.bottom; y++) {
		const uint16_t *a = &shown[(size_t)std::min(kH - 1, (int)((y + .5) / ky)) * kW], *hid = &over[(size_t)(y - r.top) * (size_t)rw];
		uint8_t *o = m_layer.At(r.left, y);
		for (int x = r.left; x < r.right; x++, o += 4) {
			if (*hid++) continue;
			const uint16_t v = a[sx[(size_t)x]];
			for (int z = 0; z < 3; z++) { const int c = v >> (10 - 5 * z) & 31; o[z] = (uint8_t)(c << 3 | c >> 2); }
		}
	}
	for (size_t i = 0; i < m_pieces.size(); i++) {
		const Piece &p = m_pieces[i];
		const Drawn *q = m_piecesDrawn[i];
		if (!q) continue;
		int qy = q->y;
		if (p.ground) Between(p.y, H, &qy);
		const bool plain = !p.button && !p.mask && q->solid;
		auto mine = [&](int x, int y) {
			if (x < far.left || y < far.top || x >= far.right || y >= far.bottom) return 0.f;
			const size_t n = owner[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)];
			if (n == i + 1) return 1.f;
			if (!n || !p.look || !m_pieces[n - 1].look || PlantSeams) return 0.f;
			const Rect &u = m_pieces[n - 1].whole, &w = p.whole;      // (its neighbour in the same picture)
			return u.left == w.left && u.top == w.top && u.right == w.right && u.bottom == w.bottom ? 1.f : 0.f;
		};
		for (int y = std::max(r.top, qy); y < std::min(r.bottom, qy + q->h); y++) {
			const int from = std::max(r.left, q->x), to = std::min(r.right, q->x + q->w);
			const uint8_t *s = &q->px[((size_t)(y - qy) * (size_t)q->w + (size_t)(from - q->x)) * 4];
			uint8_t *o = m_layer.At(from, y);
			const double fy = (y + .5) / ky, ey = std::min(fy - p.clip.top, p.clip.bottom - fy);
			if (ey < 0 || from >= to) continue;
			const uint16_t *hid = &over[(size_t)(y - r.top) * (size_t)rw + (size_t)(from - r.left)];
			const double vy = std::min(kH - 1.0, std::max(0.0, fy - .5));
			const int iy = std::min(kH - 2, (int)vy);
			const float g = (float)(vy - iy);
			for (int x = from; x < to; x++, s += 4, o += 4) {
				if (*hid++ > i + 1) continue;
				if (plain && s[3] == 255) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; continue; }
				const double u = (x + .5) / kx, e = std::min(ey, std::min(u - p.clip.left, p.clip.right - u));
				if (e < 0) continue;
				float a = s[3] / 255.f;
				if (p.button) a *= (float)std::min(1.0, std::min(std::min(fy - p.whole.top, p.whole.bottom - fy), std::min(u - p.whole.left, p.whole.right - u)) / 1.5);       // (soft edges: both show the same there)
				if (p.mask) {
					const int j = ix[(size_t)x];
					const float f = fx[(size_t)x];
					a *= (mine(j, iy) * (1 - f) + mine(j + 1, iy) * f) * (1 - g) + (mine(j, iy + 1) * (1 - f) + mine(j + 1, iy + 1) * f) * g;
				}
				for (int z = 0; z < 3; z++) o[z] = (uint8_t)(o[z] + (s[z] - o[z]) * a + .5f);
			}
		}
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
			if (const int n = a[i] + a[i + 1] + b[i] + b[i + 1]; !(n & 3)) { *o = n ? 255 : 0; continue; }
			*o = (uint8_t)(((a[i] * (1 - f) + a[i + 1] * f) * (1 - g) + (b[i] * (1 - f) + b[i + 1] * f) * g) * 255 + .5f);
		}
	}
	return r;
}

} // namespace housing
} // namespace pb
