// hd_maker.cpp -- HDP1 (hd_maker.h). The files are those the port reads (pb/hdui.h):
//  hdpics/WxH_CRC32ADLER32.hdp  "PBHDPIC\n", nine numbers (version, width, height, scale, CRC-32 and Adler-32 of the old pixels, the lengths of the two
//                               parts, the CRC-32 of the parts), the JPEG, the outline (zlib)
//  hdui                         "PBHDUI\r\n", version, count, length and CRC-32 of the rest; a row of seven numbers for each picture; their parts
//  hdparts/NAME.part            this file's own: one picture of "hdui" until it is packed: "PBHDPRT\n", CRC-32 of the rest, its row, its parts
#include "hd_maker.h"
#include "hd_jpeg.h"
#include "pb/game_files.h"
#include "pb/hdui.h"
#include "pb/os_files.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace pb {
namespace hd {

namespace fs = std::filesystem;
using Bytes8 = std::vector<uint8_t>;

namespace {
constexpr size_t kPicHead = 44, kPackHead = 24, kRow = 28, kPartHead = 12;
constexpr uint32_t kPicVersion = 1;                             // of a file of the folder
constexpr size_t kPackEvery = 40;                                // pictures of the interface between two writings of "hdui"

uint32_t Get(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
void Put(Bytes8 &v, uint32_t q) { for (int i = 0; i < 4; i++) v.push_back((uint8_t)(q >> (8 * i))); }
void Text(Bytes8 &v, const char *s) { v.insert(v.end(), s, s + std::strlen(s)); }
uint32_t Crc(const uint8_t *p, size_t n) { return (uint32_t)crc32(crc32(0, nullptr, 0), p, (uInt)n); }

Bytes8 Old16(const Rgb8 &a)                                      // X1R5G5B5
{
	Bytes8 o;
	o.reserve(a.v.size() / 3 * 2);
	for (size_t i = 0; i < a.v.size(); i += 3) {
		const int v = (a.v[i] >> 3) << 10 | (a.v[i + 1] >> 3) << 5 | a.v[i + 2] >> 3;
		o.push_back((uint8_t)v);
		o.push_back((uint8_t)(v >> 8));
	}
	return o;
}

std::string NameOf(int w, int h, const Bytes8 &old)
{
	char s[64];
	std::snprintf(s, sizeof s, "%dx%d_%08lx%08lx", w, h, (unsigned long)Crc(old.data(), old.size()), (unsigned long)adler32(adler32(0, nullptr, 0), old.data(), (uInt)old.size()));
	return s;
}

Bytes8 Zipped(const Bytes8 &a, const Stop &stop)
{
	Bytes8 o(compressBound((uLong)a.size()));
	z_stream z{};
	if (deflateInit(&z, 9) != Z_OK) throw std::bad_alloc();
	z.next_out = o.data();
	z.avail_out = (uInt)o.size();
	for (size_t at = 0; at < a.size() && !stop.now; at += z.total_in - at) {   // (a piece at a time: a large outline takes a while)
		if (stop.seen) stop.seen();
		z.next_in = const_cast<Bytef *>(a.data() + at);
		z.avail_in = (uInt)std::min<size_t>(1 << 20, a.size() - at);
		deflate(&z, at + z.avail_in == a.size() ? Z_FINISH : Z_NO_FLUSH);
	}
	o.resize(z.total_out);
	deflateEnd(&z);
	Check(stop);
	return o;
}

bool ReadAll(const fs::path &p, Bytes8 &v)
{
	std::ifstream f(p, std::ios::binary | std::ios::ate);
	const std::streamoff n = f ? (std::streamoff)f.tellg() : -1;
	if (n < 0 || n > (std::streamoff)(256 << 20)) return false;
	v.assign((size_t)n, 0);
	f.seekg(0);
	return n == 0 || (bool)f.read((char *)v.data(), n);
}
double Since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

struct NoRoomLeft {};
struct Broken { std::string why; };

// can this be the picture the model was given? The mean difference after shrinking back. A processor's bad driver gives black, noise, or another's lines
double Apart(const Rgb8 &in, const Rgb8 &out)
{
	double sum = 0;
	for (int y = 0; y < in.h; y++)
		for (int x = 0; x < in.w; x++)
			for (int c = 0; c < 3; c++) {
				int q = 0;
				for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) q += out.At(x * 4 + i, y * 4 + j)[c];
				sum += std::fabs(q / 16.0 - in.At(x, y)[c]);
			}
	return sum / std::max<size_t>(1, in.v.size());
}
double Mean(const Rgb8 &a) { double s = 0; for (uint8_t q : a.v) s += q; return s / (double)std::max<size_t>(1, a.v.size()); }
} // namespace

Maker::Maker(GameFiles &g, Model &m, MakeOptions o) : m_g(g), m_model(m), m_o(std::move(o)), m_disc(g)
{
	m_pics = m_o.out / "hdpics";
	m_parts = m_o.out / "hdparts";
	m_file = m_o.out / "hdui";
}
Maker::~Maker() = default;

bool Maker::WholePic(const fs::path &p, const std::string &name) const
{
	Bytes8 v;
	if (!ReadAll(p, v) || v.size() < kPicHead || std::memcmp(v.data(), "PBHDPIC\n", 8) != 0 || Get(&v[8]) != kPicVersion) return false;
	char s[64];
	std::snprintf(s, sizeof s, "%lux%lu_%08lx%08lx", (unsigned long)Get(&v[12]), (unsigned long)Get(&v[16]), (unsigned long)Get(&v[24]), (unsigned long)Get(&v[28]));
	const size_t rest = v.size() - kPicHead;
	return name == s && Get(&v[32]) <= rest && Get(&v[36]) == rest - Get(&v[32]) && Crc(v.data() + kPicHead, rest) == Get(&v[40]);
}

bool Maker::WholePart(const fs::path &p) const
{
	Bytes8 v;
	return ReadAll(p, v) && v.size() > kPartHead + kRow && !std::memcmp(v.data(), "PBHDPRT\n", 8) && Crc(v.data() + kPartHead, v.size() - kPartHead) == Get(&v[8])
		&& (uint64_t)Get(&v[28]) + Get(&v[32]) + Get(&v[36]) == v.size() - kPartHead - kRow;
}

bool Maker::Plan(std::string &why)
{
	if (!m_g.ScreensRof() || !m_g.PandoraRof()) { why = "the game's files cannot be read"; return false; }
	std::error_code ec;
	fs::create_directories(m_pics, ec);
	fs::create_directories(m_parts, ec);
	for (const fs::path &d : {m_pics, m_parts})                  // half written when the program was ended
		for (const auto &e : fs::directory_iterator(d, ec)) if (e.path().extension() == ".new") fs::remove(e.path(), ec);
	fs::remove(fs::path(m_file) += ".new", ec);
	// what the file "hdui" holds already
	std::set<std::string> packed;
	{
		Bytes8 v;
		std::string bad;
		if (ReadAll(m_file, v)) {
			const auto h = housing::HdUi::Open(std::move(v), bad);
			if (!h) { m_damaged++; fs::remove(m_file, ec); if (log) log("the file hdui is " + bad + ": made again"); }
			for (size_t i = 0; h && i < h->Count(); i++) {
				const auto &e = h->At((int)i);
				Bytes8 o;
				for (uint16_t q : e.old) { o.push_back((uint8_t)q); o.push_back((uint8_t)(q >> 8)); }
				packed.insert(NameOf(e.w, e.h, o) + (e.cut ? "c" : "w"));
			}
		}
	}
	m_tasks.clear();
	m_order.clear();
	std::set<std::string> seen;                                  // (the same picture in two puzzles)
	const auto &all = Disc::All();
	int missing = 0;
	for (size_t n = 0; n < all.size(); n++) {
		const Pictures &p = all[n];
		std::vector<Rgb8> f;
		if (!m_disc.Read(p, f)) { missing++; if (log) log("not on this disc: " + p.name); continue; }
		std::vector<State> st = States(p, f);
		std::vector<int> task(st.size(), -1);
		for (size_t i = 0; i < st.size(); i++) {
			State &s = st[i];
			const Bytes8 &raw = s.old.v;
			const std::string file = NameOf(s.old.w, s.old.h, Old16(s.old)) + (p.folder ? "" : s.CutOut() ? "c" : "w");
			const bool whole = p.kind == Kind::Plain || p.kind == Kind::Type || p.kind == Kind::Round;
			if (!seen.insert(std::to_string(s.old.w) + "x" + std::to_string(Crc(raw.data(), raw.size())) + (whole ? "w" : "") + (p.folder ? "f" : "")).second) continue;
			if (!p.folder) m_order.push_back(file);
			bool there = false;
			const fs::path path = p.folder ? m_pics / (file + ".hdp") : m_parts / (file + ".part");
			if (!p.folder && packed.count(file)) there = true;
			else if (fs::exists(path, ec)) {
				there = p.folder ? WholePic(path, file) : WholePart(path);
				if (!there) { m_damaged++; fs::remove(path, ec); if (log) log(p.name + ": its file is damaged: made again"); }
			}
			s.move = i && task[i - 1] >= 0 ? MovedBy(st[i - 1], s) : 0;
			const double sent = (double)(s.old.w + 2 * kBorder) * (s.old.h + 2 * kBorder);
			const int up = s.move ? task[i - 1] : -1;
			Task fresh;
			Task &t = up >= 0 ? m_tasks[(size_t)up] : fresh;
			if (up >= 0) { t.state[1] = (int)i; t.file[1] = file; t.done = t.done && there; }
			else { t.entry = (int)n; t.state[0] = (int)i; t.file[0] = file; t.done = there; }
			t.old += (double)s.old.w * s.old.h;
			t.rest += (double)s.old.w * s.old.h * s.z * s.z;
			if (s.Fast()) t.fast += sent;
			if (s.Slow()) t.slow += sent * (s.z == 8 ? 5 : 1);
			if (s.kind == Kind::Watch && !i) t.slow += sent;     // (once more, for the button's shape)
			if (up < 0) { task[i] = (int)m_tasks.size(); m_tasks.push_back(fresh); }
		}
	}
	if (m_tasks.empty()) { why = "none of the pictures is on this disc"; return false; }
	if (missing && log) log(std::to_string(missing) + " pictures of the list are not on this disc");
	if (m_o.gui) m_tasks.erase(std::remove_if(m_tasks.begin(), m_tasks.end(), [&](const Task &t) { return !all[(size_t)t.entry].Gui(); }), m_tasks.end());
	// the order (the owner, 2026-12-24): the interface, its small pieces, the boxes, Pandora's Box (1600), the next city, the map and what stands on it, the other cities
	auto rank = [&](const Task &t) {
		const Pictures &p = all[(size_t)t.entry];
		switch (p.group) {
		case Pictures::Interface: return 0;
		case Pictures::Pieces: return 1;
		case Pictures::Boxes: return 2;
		case Pictures::Map: return 5;
		case Pictures::Scene: return 6;
		default: break;
		}
		if (!p.city) return 3;
		const auto i = std::find(m_o.first.begin(), m_o.first.end(), p.city);
		return i == m_o.first.begin() && i != m_o.first.end() ? 4 : i != m_o.first.end() ? 10 + (int)(i - m_o.first.begin()) : 100 + p.city;
	};
	std::stable_sort(m_tasks.begin(), m_tasks.end(), [&](const Task &a, const Task &b) { return rank(a) < rank(b); });
	if (!m_o.only.empty())
		m_tasks.erase(std::remove_if(m_tasks.begin(), m_tasks.end(), [&](const Task &t) { return std::find(m_o.only.begin(), m_o.only.end(), all[(size_t)t.entry].name) == m_o.only.end(); }), m_tasks.end());
	ReadSpeed();
	m_fixed = m_speed;
	m_now = MakeProgress();
	Count(nullptr, 0);
	return true;
}

void Maker::Sent(double &slow, double &fast, double &rest) const
{
	slow = fast = rest = 0;
	for (const Task &t : m_tasks) { slow += t.slow; fast += t.fast; rest += t.rest; }
}

uint64_t Maker::BytesNeeded() const
{
	double px = 0;
	for (const Task &t : m_tasks) if (!t.done) px += t.old;
	return px ? (uint64_t)(px * 7) + (48u << 20) : 0;            // (measured: 3.8 bytes an old pixel in the folder, 5.6 in "hdui", which lies there twice while it is packed)
}

void Maker::ReadSpeed()
{
	std::ifstream f(m_pics / "speed");
	double a, b, c, d;
	if (f >> a >> b >> c && a > 1e-9 && b > 1e-9 && c > 1e-10 && a < .1 && b < .1 && c < .01) { m_speed.slow = a; m_speed.fast = b; m_speed.rest = c; m_known = true; if (f >> d && d >= 1 && d < 5) m_stretch = d; }
}

void Maker::SaveSpeed()
{
	std::ofstream f(m_pics / "speed", std::ios::trunc);
	f << m_speed.slow << ' ' << m_speed.fast << ' ' << m_speed.rest << ' ' << m_stretch << '\n';
}

// EXTRA: seconds' worth (m_fixed) of the picture T that are done
void Maker::Count(const Task *t, double extra)
{
	double all = 0, done = 0, left = 0;
	m_now.done = m_now.all = 0;
	for (const Task &q : m_tasks) {
		const double c = Cost(q, m_fixed);
		const int n = q.state[1] >= 0 ? 2 : 1;
		all += c;
		m_now.all += n;
		if (q.done) { done += c; m_now.done += n; }
		else left += Cost(q, m_speed) * (&q == t && c > 0 ? 1 - std::min(1.0, extra / c) : 1);
	}
	if (t) done += std::min(extra, Cost(*t, m_fixed));
	m_now.share = std::max(m_now.share, all > 0 ? done / all : 1);
	m_now.left = left * m_stretch;
}

Rgb8 Maker::Large(bool slow, const Rgb8 &in, const Stop &stop)
{
	const double px = (double)in.w * in.h;
	const double before = m_sent[0] * m_fixed.fast + m_sent[1] * m_fixed.slow, whole = px * (slow ? m_fixed.slow : m_fixed.fast);
	for (int again = 0;; again++) {                              // (seen once in a run with another program at the graphics processor: a black picture,
		std::string why;                                         //  right when it was made again; so once more in the same way first)
		Rgb8 out;
		const auto t = std::chrono::steady_clock::now();
		const double rested = stop.rested;
		if (m_model.Run(slow, in, out, stop, [&](double q) { Count(m_at, before + q * whole); if (m_tell) m_tell(m_now); }, why) && out.w == in.w * 4 && out.h == in.h * 4) {
			Check(stop);
			const double d = Apart(in, out);
			Check(stop);
			if (d <= std::min(16.0, 2 + .5 * Mean(in))) {          // (measured on all 717: at most .58 of this; black is 1.23 times it and more)
				m_took[slow] += Since(t) - (stop.rested - rested);
				m_sent[slow] += px;
				return out;
			}
			char s[80];
			std::snprintf(s, sizeof s, "the model's picture is not the one it was given (%.0f levels away)", d);
			why = s;
		}
		if (why.empty()) why = "the model gave a picture of a wrong size";
		if (log) log(why + "; " + m_model.What());
		Check(stop);
		if (!(again & 1)) continue;
		if (!m_model.Careful()) throw Broken{why};
	}
}

bool Maker::Save(const fs::path &p, const Bytes8 &v)
{
	std::error_code ec;
	const auto s = fs::space(p.parent_path(), ec);
	if ((!ec && s.available < v.size() + (8u << 20)) || (m_o.roomTest && m_o.roomTest < v.size() + (8u << 20))) throw NoRoomLeft();
	const fs::path q = fs::path(p) += ".new";
#ifdef _WIN32
	FILE *f = _wfopen(q.c_str(), L"wb");
#else
	FILE *f = std::fopen(q.c_str(), "wb");
#endif
	if (!f) throw Broken{"the folder for the pictures cannot be written"};
	bool ok = std::fwrite(v.data(), 1, v.size(), f) == v.size() && !std::fflush(f);
#ifdef _WIN32
	ok = ok && !_commit(_fileno(f));
#else
	ok = ok && !fsync(fileno(f));                                // (before the renaming: an empty battery must not leave an empty file under the good name)
#endif
	ok = !std::fclose(f) && ok;
	if (ok) fs::rename(q, p, ec);
	if (!ok || ec) { fs::remove(q, ec); throw NoRoomLeft(); }
	return true;
}

void Maker::One(Task &t, const Stop &stop)
{
	const Pictures &p = Disc::All()[(size_t)t.entry];
	std::vector<Rgb8> f;
	if (!m_disc.Read(p, f)) throw Broken{"the game's files cannot be read any more"};
	std::vector<State> st = States(p, f);
	const Bytes8 font = [&] { Bytes8 v; if (p.name == "105" || p.name == "169") os::ReadWhole("data:\\BKANT.TTF", v); return v; }();
	const auto began = std::chrono::steady_clock::now();
	const double rested = stop.rested, paused = stop.paused;
	m_at = &t;
	m_now.name = p.name;
	m_took[0] = m_took[1] = m_sent[0] = m_sent[1] = 0;
	Rgb before;                                                  // the unpressed one, as the model gave it
	for (int k = 0; k < 2 && t.state[k] >= 0; k++) {
		State &s = st[(size_t)t.state[k]];
		if (k) s.move = MovedBy(st[(size_t)t.state[0]], s);
		const Rgb8 in = Source(s, stop);
		Rgb raw;
				if (s.Both()) {
			const Rgb8 q = Large(false, in, stop), b = Large(true, in, stop);
			raw = Blend(in, q, b, stop);
		} else {
			Rgb8 b = Large(s.Slow(), in, stop);
			if (s.z == 8) b = Large(s.Slow(), Half(b), stop);
			raw = NoBorder(b, s.z);
		}
		if (s.kind == Kind::Watch && m_outline != p.name) {   // (one shape for all four states, from the picture "down, lit")
			m_outlinePic = Large(true, OutlineSource(st[3]), stop);
			m_outline = p.name;
		}
		if (s.move) {
			const int m = s.move * s.z;
			for (int c = 0; c < 3; c++)
				for (int y = m; y < raw.c[c].h; y++) std::copy(before.c[c].Row(y - m), before.c[c].Row(y - m) + raw.c[c].w - m, raw.c[c].Row(y) + m);
		}
		if (t.state[1] >= 0 && !k) before = raw;
		Made made = Finish(s, std::move(raw), s.kind == Kind::Watch ? &m_outlinePic : nullptr, stop);
		SetWord(p, s, st[(size_t)(s.i & 1)], font, made.rgb);
		Check(stop);
		const Rgb8 big = Bytes(made.rgb);
		Check(stop);
		Bytes8 mask;
		for (float q : made.alpha.v) mask.push_back(Round(q * 255));
		made = Made();
		if (!m_o.dump.empty()) {
			std::string n = p.name;
			std::replace(n.begin(), n.end(), '\\', '_');
			std::ofstream d(m_o.dump / (n + "_" + std::to_string(s.i) + ".raw"), std::ios::binary);
			const int32_t head[4] = {big.w, big.h, mask.empty() ? 3 : 4, 0};
			d.write((const char *)head, sizeof head);
			d.write((const char *)big.v.data(), (std::streamsize)big.v.size());
			d.write((const char *)mask.data(), (std::streamsize)mask.size());
		}
		Bytes8 jpeg, zip = mask.empty() ? Bytes8() : Zipped(mask, stop), old = Old16(s.old), v, rest;
		if (!JpegWrite(big, p.folder ? 90 : 95, jpeg, stop)) throw Broken{"the picture could not be packed"};
		Check(stop);
		if (p.folder) {
			rest = jpeg;
			rest.insert(rest.end(), zip.begin(), zip.end());
			Text(v, "PBHDPIC\n");
			for (uint32_t q : {kPicVersion, (uint32_t)s.old.w, (uint32_t)s.old.h, (uint32_t)s.z, Crc(old.data(), old.size()),
				(uint32_t)adler32(adler32(0, nullptr, 0), old.data(), (uInt)old.size()), (uint32_t)jpeg.size(), (uint32_t)zip.size(), Crc(rest.data(), rest.size())}) Put(v, q);
			v.insert(v.end(), rest.begin(), rest.end());
			Save(m_pics / (t.file[k] + ".hdp"), v);
		} else {
			old = Zipped(old, stop);
			for (uint32_t q : {(uint32_t)s.old.w, (uint32_t)s.old.h, (uint32_t)s.z, (uint32_t)s.CutOut(), (uint32_t)old.size(), (uint32_t)jpeg.size(), (uint32_t)zip.size()}) Put(rest, q);
			for (const Bytes8 *q : {&old, &jpeg, &zip}) rest.insert(rest.end(), q->begin(), q->end());
			Text(v, "PBHDPRT\n");
			Put(v, Crc(rest.data(), rest.size()));
			v.insert(v.end(), rest.begin(), rest.end());
			Save(m_parts / (t.file[k] + ".part"), v);
		}
	}
	// the speed of this device: the first measurement counts whole, then a third of each (a warm phone gets slower)
	const double total = Since(began) - (stop.rested - rested), slept = stop.rested - rested - (stop.paused - paused);
	if (total > .01) m_stretch += (std::min(5.0, 1 + slept / total) - m_stretch) * std::min(1.0, (total + slept) / 600);
	auto learn = [&](double &s, double sec, double px, double least) { if (px >= least) s = m_known ? s * 2 / 3 + sec / px / 3 : sec / px; };
	learn(m_speed.fast, m_took[0], m_sent[0], 20000);
	learn(m_speed.slow, m_took[1], m_sent[1], 2000);
	learn(m_speed.rest, std::max(0.0, total - m_took[0] - m_took[1]), t.rest, 100000);
	if (t.slow > 0) m_known = true;
	t.done = true;
	m_at = nullptr;
}

// all pictures of "hdui" there are: those in the old file and the parts; then the parts are not needed any more
bool Maker::Pack()
{
	Bytes8 oldFile;
	std::map<std::string, std::pair<const uint8_t *, size_t>> have;   // the row and what belongs to it, one after the other
	std::map<std::string, Bytes8> keep;
	std::string bad;
	if (ReadAll(m_file, oldFile) && housing::HdUi::Open(oldFile, bad)) {
		const uint8_t *p = oldFile.data();
		size_t at = kPackHead + Get(p + 12) * kRow;
		for (size_t i = 0; i < Get(p + 12); i++) {
			const uint8_t *r = p + kPackHead + i * kRow;
			const size_t n = (size_t)Get(r + 16) + Get(r + 20) + Get(r + 24), w = Get(r), h = Get(r + 4);
			Bytes8 o(w * h * 2);
			uLongf got = (uLongf)o.size();
			if (uncompress(o.data(), &got, p + at, Get(r + 16)) == Z_OK) {
				Bytes8 &k = keep[NameOf((int)w, (int)h, o) + (Get(r + 12) ? "c" : "w")];
				k.assign(r, r + kRow);
				k.insert(k.end(), p + at, p + at + n);
			}
			at += n;
		}
	}
	size_t parts = 0;
	for (const std::string &n : m_order) {
		Bytes8 v;
		const fs::path f = m_parts / (n + ".part");
		if (WholePart(f) && ReadAll(f, v)) { keep[n] = Bytes8(v.begin() + (std::ptrdiff_t)kPartHead, v.end()); parts++; }
	}
	if (!parts) return true;
	Bytes8 rows, body, v;
	uint32_t count = 0;
	std::set<std::string> done;
	std::vector<std::string> names = m_order;                    // then what a pack had besides (PACK1): nothing the file has is ever lost
	for (const auto &k : keep) names.push_back(k.first);
	for (const std::string &n : names) {
		const auto i = keep.find(n);
		if (i == keep.end() || !done.insert(n).second) continue;
		rows.insert(rows.end(), i->second.begin(), i->second.begin() + (std::ptrdiff_t)kRow);
		body.insert(body.end(), i->second.begin() + (std::ptrdiff_t)kRow, i->second.end());
		count++;
	}
	rows.insert(rows.end(), body.begin(), body.end());
	Text(v, "PBHDUI\r\n");
	for (uint32_t q : {(uint32_t)housing::HdUi::kVersion, count, (uint32_t)rows.size(), Crc(rows.data(), rows.size())}) Put(v, q);
	v.insert(v.end(), rows.begin(), rows.end());
	Save(m_file, v);
	if (!ReadAll(m_file, v) || !housing::HdUi::Open(std::move(v), bad)) throw Broken{"the file hdui is " + bad};
	std::error_code ec;
	for (const std::string &n : m_order) fs::remove(m_parts / (n + ".part"), ec);
	if (log) log("hdui: " + std::to_string(count) + " pictures");
	return true;
}

MakeEnd Maker::Run(const Stop &stop, const std::function<void(const MakeProgress &)> &tell, std::string &why)
{
	m_tell = tell;
	try {
		std::error_code ec;
		const uint64_t need = BytesNeeded();
		const uint64_t room = m_o.roomTest ? m_o.roomTest : (uint64_t)fs::space(m_pics, ec).available;
		if (!ec && room < need) {
			why = "not enough room: " + std::to_string(need >> 20) + " MB are needed, " + std::to_string(room >> 20) + " MB are free";
			return MakeEnd::NoRoom;
		}
		size_t unpacked = 0;                                     // parts, also those of an earlier run
		for (const auto &e : fs::directory_iterator(m_parts, ec)) unpacked += e.path().extension() == ".part";
		int group = -1;
		for (Task &t : m_tasks) {
			const Pictures &p = Disc::All()[(size_t)t.entry];
			if (group >= 0 && p.group != group && unpacked) { Pack(); unpacked = 0; }   // (the whole interface, or the map, can be used now)
			group = p.group;
			if (t.done) continue;
			Check(stop);
			One(t, stop);
			Count(nullptr, 0);
			if (tell) tell(m_now);
			SaveSpeed();
			if (!p.folder && (unpacked += t.state[1] >= 0 ? 2 : 1) >= kPackEvery) { Pack(); unpacked = 0; }
		}
		Pack();
		m_now.share = 1;
		m_now.left = 0;
		if (tell) tell(m_now);
		return MakeEnd::Done;
	} catch (const Stopped &) { why = "stopped"; return MakeEnd::Stopped; }
	catch (const NoRoomLeft &) { why = "there is no room left for the pictures"; return MakeEnd::NoRoom; }
	catch (const Broken &b) { why = b.why; return MakeEnd::Failed; }
	catch (const std::bad_alloc &) { why = "not enough memory"; return MakeEnd::Failed; }
	catch (const std::exception &e) { why = e.what(); return MakeEnd::Failed; }
}

MakeEnd LookAt(GameFiles &g, const fs::path &out, bool &gui, MakeProgress &now, std::string &why)
{
	struct None : Model {
		std::string What() const override { return "none"; }
		bool Run(bool, const Rgb8 &, Rgb8 &, const Stop &, const std::function<void(double)> &, std::string &) override { return false; }
	} none;
	for (bool part : {true, false}) {
		MakeOptions o;
		o.out = out;
		o.gui = gui = part;
		Maker k(g, none, o);
		if (!k.Plan(why)) return MakeEnd::Failed;
		now = k.Now();
		if (now.done < now.all) return MakeEnd::Stopped;
	}
	return MakeEnd::Done;
}

} // namespace hd
} // namespace pb
