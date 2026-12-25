// sharp_view.cpp -- HDU1, HDG1 (pb/sharp_view.h), version 2.
#include "pb/sharp_view.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>

namespace pb {
namespace housing {

namespace {
constexpr double kPi = 3.14159265358979323846;
using Clock = std::chrono::steady_clock;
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
	double aside = 0;
	Drawn out;
};

struct SharpView::Shared {
	std::mutex m;
	std::condition_variable work, idle;
	std::deque<Job> todo, done;
	Key now;                                                  // the one in work (empty: none)
	bool stop = false;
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

SharpView::Key SharpView::KeyOf(const Piece &p) const { return {p.known, p.x, p.y, p.clip.left, p.clip.top, p.clip.right, p.clip.bottom, m_W, m_H}; }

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
int SharpView::Lookup(const Surface &s, const pbwin::RECT &src)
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
		const int e = m_hd->Find(w, h, px.data(), false, true);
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
std::vector<SharpView::Piece> SharpView::Pieces(const std::vector<uint16_t> &shown, const ShownPictures &pictures)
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
	bool first = true;
	for (const ShownPicture &q : pictures) {
		if (!q.s || !q.s->HasPixels()) continue;
		Piece p;
		p.clip = Rect{std::max(0, (int)q.clip.left), std::max(0, (int)q.clip.top), std::min(kW, (int)q.clip.right), std::min(kH, (int)q.clip.bottom)};
		if (p.clip.right > p.clip.left && p.clip.bottom > p.clip.top) {
			p.known = Lookup(*q.s, q.src);
			p.x = q.x;
			p.y = q.y;
			p.button = q.button;
			p.mask = q.mask;
			if (p.known >= 0) o.push_back(p);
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
	if (d.w < 1 || d.h < 1) return;
	Part(*big, (d.x / kx - j.x + j.aside) * j.scale, (d.y / ky - j.y) * j.scale, j.scale / kx, j.scale / ky, d.w, d.h, d.px);
}

void SharpView::Thread(std::shared_ptr<Shared> s, std::function<void()> wake)
{
	for (;;) {
		Job j;
		{
			std::unique_lock<std::mutex> l(s->m);
			s->work.wait(l, [&] { return s->stop || !s->todo.empty(); });
			if (s->stop) return;
			j = std::move(s->todo.front());
			s->todo.pop_front();
			s->now = j.key;
		}
		std::shared_ptr<HdUi::Big> big;
		try { Run(j, big, j.out); } catch (const std::exception &) { j.out = Drawn(); }   // (no memory: today's)
		j.big = j.keep ? big : nullptr;
		big.reset();
		j.hd.reset();
		{
			std::lock_guard<std::mutex> l(s->m);
			s->done.push_back(std::move(j));
			s->arrived = true;
		}
		if (wake) wake();
		std::lock_guard<std::mutex> l(s->m);
		s->now.clear();
		s->idle.notify_all();
		if (s->stop) return;
	}
}

bool SharpView::Arrived() const { return m_shared && m_shared->arrived; }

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
	m_count++;
	m_shown = std::vector<uint16_t>();
	m_same = std::vector<uint8_t>();
	m_layer = Picture();
	m_any = false;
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
		if (it != m_drawn.end()) { it->second.used = m_count; continue; }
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
			m_drawn[key] = std::move(j.out);
			continue;
		}
		todo.push_back(JobOf(p));
	}
	if (todo.empty() && !m_shared) return;
	if (!m_shared) {
		m_shared = std::make_shared<Shared>();
		std::thread(Thread, m_shared, m_wake).detach();         // (~SharpView waits for what it is doing)
	}
	std::lock_guard<std::mutex> l(m_shared->m);
	for (auto i = todo.begin(); i != todo.end();) i = i->key == m_shared->now ? todo.erase(i) : i + 1;
	m_shared->todo = std::move(todo);
	if (!m_shared->todo.empty()) m_shared->work.notify_all();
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

bool SharpView::Update(const std::vector<uint16_t> &shown, const ShownPictures &pictures, int W, int H, Rect &changed)
{
	if (!m_hd || shown.size() != (size_t)kW * kH || W < 1 || H < 1 || W > 8192 || H > 8192) return false;
	Rect d{kW, kH, 0, 0};
	auto grow = [&](int x0, int y0, int x1, int y1) { d.left = std::min(d.left, x0); d.top = std::min(d.top, y0); d.right = std::max(d.right, x1); d.bottom = std::max(d.bottom, y1); };
	const bool all = m_shown.size() != shown.size() || W != m_W || H != m_H;
	if (W != m_W || H != m_H) m_drawn.clear();
	m_W = W;
	m_H = H;
	if (m_shared && m_shared->arrived) {                         // what the thread has made since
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
			m_drawn[j.key] = std::move(j.out);
			grow(std::max(0, j.clip.left), std::max(0, j.clip.top), j.clip.right, j.clip.bottom);
		}
	}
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
	m_count++;
	const std::vector<Piece> now = Pieces(shown, pictures);
	Make(now);
	for (int k = 0; k < 2; k++)                                  // a piece that came or went: its whole place
		for (const Piece &p : k ? now : m_pieces) {
			const std::vector<Piece> &o = k ? m_pieces : now;
			if (std::find(o.begin(), o.end(), p) == o.end()) grow(p.clip.left, p.clip.top, p.clip.right, p.clip.bottom);
		}
	m_pieces = now;
	m_shown = shown;
	Throw(now);
	if (m_layer.w != W || m_layer.h != H) m_layer.Create(W, H, 0);
	m_same.resize(shown.size());
	// where exactly the known picture is shown (OWNER: which piece, from 1 on); of that only what is at least 5 pixels across, and a pixel less at its edges
	const Rect far{std::max(0, d.left - 6), std::max(0, d.top - 6), std::min(kW, d.right + 6), std::min(kH, d.bottom + 6)};
	const int fw = far.right - far.left, fh = far.bottom - far.top;
	std::vector<uint8_t> m((size_t)fw * (size_t)fh, 0), t(m.size());
	std::vector<uint16_t> owner(m.size(), 0);
	for (size_t i = 0; i < m_pieces.size(); i++) {
		const Piece &p = m_pieces[i];
		const Known &k = m_known[(size_t)p.known];
		const std::vector<uint16_t> &old = k.entry >= 0 ? m_hd->At(k.entry).old : k.own;
		const Drawn *q = DrawnOf(p);
		for (int y = std::max(far.top, p.clip.top); y < std::min(far.bottom, p.clip.bottom); y++)
			for (int x = std::max(far.left, p.clip.left); x < std::min(far.right, p.clip.right); x++) {
				const uint16_t v = old[(size_t)(y - p.y) * (size_t)k.w + (size_t)(x - p.x)];
				if (v == 0x1f) continue;
				uint16_t &o = owner[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)];
				if (PlantAll || shown[(size_t)y * kW + (size_t)x] == v) o = q ? (uint16_t)(i + 1) : 0;
				else if (!p.mask) o = 0;                          // (through an alpha map what lies under it may be seen)
			}
	}
	for (size_t i = 0; i < m.size(); i++) m[i] = owner[i] != 0;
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
	// the layer; under the pieces the frame itself (at a soft edge without a sharper picture below)
	const double kx = (double)W / kW, ky = (double)H / kH;
	const Rect r{std::max(0, (int)std::floor((near.left - 1) * kx)), std::max(0, (int)std::floor((near.top - 1) * ky)), std::min(W, (int)std::ceil((near.right + 1) * kx)), std::min(H, (int)std::ceil((near.bottom + 1) * ky))};
	std::vector<int> ix((size_t)W);
	std::vector<float> fx((size_t)W);
	for (int x = r.left; x < r.right; x++) {
		const double u = std::min(kW - 1.0, std::max(0.0, (x + .5) / kx - .5));
		ix[(size_t)x] = std::min(kW - 2, (int)u);
		fx[(size_t)x] = (float)(u - ix[(size_t)x]);
	}
	for (int y = r.top; y < r.bottom; y++) {
		const uint16_t *a = &shown[(size_t)std::min(kH - 1, (int)((y + .5) / ky)) * kW];
		uint8_t *o = m_layer.At(r.left, y);
		for (int x = r.left; x < r.right; x++, o += 4) {
			const uint16_t v = a[std::min(kW - 1, (int)((x + .5) / kx))];
			for (int z = 0; z < 3; z++) { const int c = v >> (10 - 5 * z) & 31; o[z] = (uint8_t)(c << 3 | c >> 2); }
			o[3] = 0;
		}
	}
	for (size_t i = 0; i < m_pieces.size(); i++) {
		const Piece &p = m_pieces[i];
		const Drawn *q = DrawnOf(p);
		if (!q) continue;
		const Known &k = m_known[(size_t)p.known];
		const bool plain = !p.button && !p.mask && (k.big ? k.big->mask.empty() : k.entry >= 0 && !m_hd->At(k.entry).maskSize && k.w == kW);
		auto mine = [&](int x, int y) { return x >= far.left && y >= far.top && x < far.right && y < far.bottom && owner[(size_t)(y - far.top) * (size_t)fw + (size_t)(x - far.left)] == i + 1 ? 1.f : 0.f; };
		for (int y = std::max(r.top, q->y); y < std::min(r.bottom, q->y + q->h); y++) {
			const int from = std::max(r.left, q->x), to = std::min(r.right, q->x + q->w);
			const uint8_t *s = &q->px[((size_t)(y - q->y) * (size_t)q->w + (size_t)(from - q->x)) * 4];
			uint8_t *o = m_layer.At(from, y);
			const double fy = (y + .5) / ky, ey = std::min(fy - p.clip.top, p.clip.bottom - fy);
			if (ey < 0) continue;
			const double vy = std::min(kH - 1.0, std::max(0.0, fy - .5));
			const int iy = std::min(kH - 2, (int)vy);
			const float g = (float)(vy - iy);
			for (int x = from; x < to; x++, s += 4, o += 4) {
				if (plain && s[3] == 255) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; continue; }
				const double u = (x + .5) / kx, e = std::min(ey, std::min(u - p.clip.left, p.clip.right - u));
				if (e < 0) continue;
				float a = s[3] / 255.f;
				if (p.button) a *= (float)std::min(1.0, e / 1.5);       // (soft edges: both show the same there)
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
			*o = (uint8_t)(((a[i] * (1 - f) + a[i + 1] * f) * (1 - g) + (b[i] * (1 - f) + b[i + 1] * f) * g) * 255 + .5f);
		}
	}
	changed = r;
	return true;
}

} // namespace housing
} // namespace pb
