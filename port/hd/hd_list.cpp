// hd_list.cpp -- HDP1 (hd_list.h)
#include "hd_list.h"
#include "pb/game_files.h"
#include "pb/image_codecs.h"

#include <cstdlib>

namespace pb {
namespace hd {

Disc::Disc(GameFiles &g) : m_g(g) {}
Disc::~Disc() = default;

const std::vector<Pictures> &Disc::All()
{
	static const std::vector<Pictures> all = [] {
		std::vector<Pictures> o;
		auto add = [&o](const std::string &n, Kind k, Pictures::Group group, bool folder, int city = -1) {
			Pictures p;
			p.name = n; p.kind = k; p.group = group; p.folder = folder; p.city = city;
			o.push_back(p);
		};
		auto s = [](int i) { return std::to_string(i); };
		for (int i = 0; i < 36; i++) {
			add(s(1600 + i), Kind::Photo, Pictures::City, true, i);
			if (i) add(s(1600 + i) + "R", Kind::Photo, Pictures::City, true, i);
		}
		add("400", Kind::Photo, Pictures::Map, false);
		for (const char *n : {"1500", "530", "410", "910", "911", "912", "913", "914", "915", "916", "1800", "1801", "1802", "1803", "1804", "1805", "1806", "522", "523", "524", "525", "526", "527", "528", "1721", "1722", "1723", "1724",
			"1725", "1726", "1727"}) add(n, Kind::Photo, Pictures::Scene, true);
		for (int i = 440; i < 447; i++)
			for (const char *q : {"S", "U", "D"}) add(s(i) + q, Kind::Photo, Pictures::Scene, true);
		for (const char *n : {"500", "600"}) add(n, Kind::Screen, Pictures::Pieces, true);
		// the boxes, those seen most first: messages and help, options, saved games, the end of a puzzle, the lists, About
		for (const char *n : {"DIA_TOP", "DIA_BTM"}) add(n, Kind::Photo, Pictures::Boxes, true);
		for (const char *n : {"DIA_LFT", "DIA_RT", "GLDT458"}) add(n, Kind::Wrap, Pictures::Boxes, true);
		for (const char *n : {"700", "701", "740", "720", "721", "722", "SUCCESSDLG", "165", "108", "109", "601", "ABOUT1", "CREDITS1"}) add(n, Kind::Photo, Pictures::Boxes, true);
		for (const char *n : {"1650", "1651", "1652", "1653"}) add(n, Kind::Photo, Pictures::Pieces, true);
		for (int i = 550; i < 562; i++) add(s(i), Kind::Type, Pictures::Pieces, true);
		for (int l = 0; l < 7; l++)
			for (int i = 0; i < 5; i++)
				for (const char *q : {"F", "NF"}) add("150" + s(l) + s(i) + q, Kind::Plain, Pictures::Pieces, true);
		auto ui = [&](Kind k, std::initializer_list<const char *> names) { for (const char *n : names) add(n, k, Pictures::Interface, false); };
		ui(Kind::Nav, {"50B", "52B", "54B"});
		ui(Kind::Watch, {"303B", "304B", "306B", "307B"});
		ui(Kind::Plate, {"704P"});
		ui(Kind::Body, {"FNF\\BLUE", "FNF\\YLLW", "FNF\\RED", "FNF\\GRN", "FNF\\ERASE", "FNF\\FILL"});
		ui(Kind::Key, {"IMG\\SLOW", "IMG\\NORM", "IMG\\FAST", "SLICE\\ANIM", "SLICE\\FLIPP", "SLICE\\REVLF", "SLICE\\REVRT", "SLICE\\ROTATEP", "FPN\\ANIM", "FPN\\GRID", "RTT\\ANIM",
			"RTT\\GRID", "OVER\\ROTATE", "3DSKIN\\REVLF", "3DSKIN\\REVRT", "3DSKIN\\ROTATE", "JES\\ROTATE", "BGL\\ROTATE", "TRIGRAMS\\ROTATE", "TRIGRAMS\\FLIP"});
		ui(Kind::Arrow, {"FNF\\UPARROW", "FNF\\DNARROW", "3DSKIN\\UPARROW", "3DSKIN\\DNARROW", "OVER\\BUTTONS0", "OVER\\BUTTONS1"});
		ui(Kind::Plain, {"103", "105", "106", "169"});
		for (int i = 150; i < 162; i++) add(s(i), Kind::Type, Pictures::Interface, false);
		ui(Kind::Plain, {"CANCEL_", "CONT_", "LOAD_", "OPTION_", "SAVE_", "VIEW_", "60", "61"});
		ui(Kind::Type, {"201", "203"});
		ui(Kind::Plain, {"703B", "704B"});
		ui(Kind::Type, {"901B"});
		ui(Kind::Round, {"741B", "605B"});
		ui(Kind::Screen, {"100", "150_SCREEN", "300"});
		ui(Kind::Photo, {"900"});
		ui(Kind::Screen, {"FPN\\312"});
		return o;
	}();
	return all;
}

bool Disc::Member(bool screens, const std::string &folder, const std::string &name, std::vector<uint8_t> &out)
{
	RofDirectory *rof = screens ? m_g.ScreensRof() : m_g.PandoraRof();
	if (!rof) return false;
	RofEntry e;
	auto &d = m_dirs[(screens ? "S" : "P") + folder];
	if (!d) {
		if (!rof->Lookup(folder, e)) return false;
		d = std::make_unique<RofDirectory>();
		if (!d->Open(folder, rof)) { d.reset(); return false; }
	}
	if (!d->Lookup(name, e)) return false;
	RofFile f;
	if (!f.Open(name, d.get(), true)) return false;
	const uint32_t n = f.Packing() ? f.UnpackedSize() : f.Size();
	if (n < 16 || n > (64u << 20)) return false;
	out.assign(n, 0);
	return f.Read(out.data(), n);
}

bool Disc::Rim(const std::string &name, Rgb8 &out)
{
	std::vector<uint8_t> b;
	if (!Member(true, "SCREENS", name + ".RIM", b)) return false;
	auto num = [&b](size_t at) { return (int32_t)((uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16 | (uint32_t)b[at + 3] << 24); };
	const int32_t w = num(0), h = num(4), p = num(12);
	const size_t row = (size_t)std::llabs((long long)p);
	if (w < 1 || h < 1 || w > 4096 || h > 4096 || row < (size_t)w * 2 || b.size() < 16 + row * (size_t)h) return false;
	out.Create(w, h);
	for (int y = 0; y < h; y++) {
		const uint8_t *s = b.data() + 16 + row * (size_t)(p < 0 ? h - 1 - y : y);
		uint8_t *d = out.At(0, y);
		for (int x = 0; x < w; x++, d += 3) {
			const int v = s[x * 2] | s[x * 2 + 1] << 8;
			d[0] = (uint8_t)(((v >> 10 & 31) * 255 + 15) / 31);
			d[1] = (uint8_t)(((v >> 5 & 31) * 255 + 15) / 31);
			d[2] = (uint8_t)(((v & 31) * 255 + 15) / 31);
		}
	}
	return true;
}

bool Disc::Png(const std::string &name, Rgb8 &out)
{
	const size_t cut = name.find('\\');
	std::vector<uint8_t> b, none;
	DibImage d;
	PngInfo info;
	if (cut == std::string::npos || !Member(false, name.substr(0, cut), name.substr(cut + 1) + ".PNG", b) || !PngLoad(b.data(), b.size(), true, d, none, info)) return false;
	const int w = d.width, h = std::abs(d.height);
	if (d.bpp != 24 || w < 1 || h < 1 || w > 4096 || h > 4096) return false;   // (all of the list are)
	const size_t row = ((size_t)w * 3 + 3) & ~(size_t)3;
	if (d.bits.size() < row * (size_t)h) return false;
	out.Create(w, h);
	for (int y = 0; y < h; y++) {
		const uint8_t *s = d.bits.data() + row * (size_t)(d.height > 0 ? h - 1 - y : y);
		uint8_t *q = out.At(0, y);
		for (int x = 0; x < w; x++, s += 3, q += 3) { q[0] = s[2]; q[1] = s[1]; q[2] = s[0]; }
	}
	return true;
}

bool Disc::Read(const Pictures &p, std::vector<Rgb8> &out)
{
	out.clear();
	const std::string &n = p.name;
	const bool png = n.find('\\') != std::string::npos;
	auto one = [&](const std::string &s) { Rgb8 a; if (!(png ? Png(s, a) : Rim(s, a))) return false; out.push_back(std::move(a)); return true; };
	auto files = [&](std::initializer_list<const char *> ends) { for (const char *e : ends) if (!one(n + e)) return false; return true; };
	auto strip = [&](const std::string &s, int c) {              // the states side by side in one picture
		if (!one(s)) return false;
		const Rgb8 a = std::move(out[0]);
		out.clear();
		const int w = a.w / c;
		if (w < 1) return false;
		for (int i = 0; i < c; i++) out.push_back(Crop(a, i * w, 0, i * w + w, a.h));
		return true;
	};
	auto as = [&](std::initializer_list<int> which) { std::vector<Rgb8> o; for (int i : which) o.push_back(out[(size_t)i]); out.swap(o); return true; };
	switch (p.kind) {
	case Kind::Photo: case Kind::Screen: case Kind::Wrap: return one(n == "150_SCREEN" ? "150" : n);
	case Kind::Nav: case Kind::Watch: case Kind::Round: return strip(n, 4);
	case Kind::Body: case Kind::Key: return files({"_U", "_D", "_UH", "_DH"});
	case Kind::Arrow:
		if (n == "OVER\\BUTTONS0") return strip("OVER\\BUTTONS", 6) && as({0, 4, 2, 4});
		if (n == "OVER\\BUTTONS1") return strip("OVER\\BUTTONS", 6) && as({1, 5, 3, 5});
		return files({"_U", "_D", "_UH", "_DH"});
	case Kind::Plate:                                            // the menu rows of the wide view: the black round the plate is cut away from the edge inwards
		if (!strip("704B", 4)) return false;
		for (Rgb8 &a : out) {
			Mask dark(a.w, a.h);
			for (int y = 0; y < a.h; y++)
				for (int x = 0; x < a.w; x++) { const uint8_t *c = a.At(x, y); dark.At(x, y) = Light(c[0] & 0xf8, c[1] & 0xf8, c[2] & 0xf8) < 24; }
			std::vector<int> l, count;
			std::vector<char> rim((size_t)Label(dark, false, l, count) + 1, 0);
			auto at = [&](int x, int y) -> int { return l[(size_t)y * (size_t)a.w + (size_t)x]; };
			for (int x = 0; x < a.w; x++) rim[(size_t)at(x, 0)] = rim[(size_t)at(x, a.h - 1)] = 1;
			for (int y = 0; y < a.h; y++) rim[(size_t)at(0, y)] = rim[(size_t)at(a.w - 1, y)] = 1;
			rim[0] = 0;
			for (int y = 0; y < a.h; y++)
				for (int x = 0; x < a.w; x++) if (rim[(size_t)at(x, y)]) { a.At(x, y)[0] = a.At(x, y)[1] = 0; a.At(x, y)[2] = 255; }
		}
		return true;
	case Kind::Type: case Kind::Plain:
		if (p.folder) return p.kind == Kind::Type ? one(n) : strip(n, 4);
		if (n == "703B" || n == "704B" || n == "901B") return strip(n, 4);
		if (n.back() == '_' || n == "60" || n == "61" || n == "201" || n == "203") return files({"U", "D"});
		return files({"U", "D", "UH", "DH"});
	}
	return false;
}

} // namespace hd
} // namespace pb
