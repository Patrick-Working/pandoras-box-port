// image_fetch.cpp -- ISO2 (image_fetch.h, docs/PORT_ISO.md): the download itself, the same on every system
#include "image_fetch.h"
#include "first_start.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

namespace pbapp {
namespace fs = std::filesystem;
namespace {

const uint64_t kSpare = 16u << 20;
const size_t kEnough = 16 * 2352 + 24 + 6;       // so many bytes show whether it is an image of a disc

std::string Page(const FetchKind &k) { return "the server sent a web page and not " + k.thing + ". A URL that opens a page in a browser is often not the URL of the file itself"; }

fs::path PartOf(const fs::path &folder, const FetchKind &k) { return folder / k.part; }
fs::path NoteOf(const fs::path &folder, const FetchKind &k) { return folder / (k.part + ".txt"); }

struct Note { std::string url, same; uint64_t total = 0; };
bool ReadNote(const fs::path &folder, const FetchKind &k, Note &n)
{
	std::ifstream in(NoteOf(folder, k), std::ios::binary);
	std::string total;
	if (!std::getline(in, n.url) || !std::getline(in, n.same) || !std::getline(in, total)) return false;
	n.total = std::strtoull(total.c_str(), nullptr, 10);
	return !n.url.empty();
}
bool WriteNote(const fs::path &folder, const FetchKind &k, const Note &n)
{
	std::ofstream out(NoteOf(folder, k), std::ios::binary | std::ios::trunc);
	out << n.url << "\n" << n.same << "\n" << n.total << "\n";
	out.close();
	return !!out;
}

uint64_t Room(const fs::path &folder, const FetchHooks &h)
{
	if (h.room != ~0ull) return h.room;
	std::error_code ec;
	const fs::space_info s = fs::space(folder, ec);
	return ec ? ~0ull : (uint64_t)s.available;
}

// what a file that is no disc image looks like at its start ("" nothing known, or it may be one)
std::string OtherThing(const std::vector<uint8_t> &b, const FetchKind &k)
{
	size_t i = 0;
	if (b.size() >= 3 && b[0] == 0xef && b[1] == 0xbb && b[2] == 0xbf) i = 3;
	while (i < b.size() && std::strchr(" \t\r\n", b[i]) && b[i]) i++;
	if (i < b.size() && (b[i] == '<' || b[i] == '{')) return Page(k);
	auto is = [&](const char *s, size_t n) { return b.size() >= n && !std::memcmp(b.data(), s, n); };
	if (k.zip) return is("PK\3\4", 4) ? "" : "what came is not " + k.thing;
	if (is("PK\3\4", 4) || is("7z\xbc\xaf", 4) || is("Rar!", 4) || is("\x1f\x8b", 2)) return "a packed file came and not a disc image. The program cannot open packed files";
	return "";
}
bool LooksLikeDisc(const std::vector<uint8_t> &b)   // ISO 9660's mark in sector 16, plain or raw (pb/iso.h)
{
	for (size_t at : {(size_t)16 * 2048, (size_t)16 * 2352 + 16, (size_t)16 * 2352 + 24})
		if (b.size() >= at + 6 && !std::memcmp(&b[at + 1], "CD001", 5)) return true;
	return false;
}

// a name for the file, from the end of the address
std::string NameFrom(const std::string &url, const FetchKind &k)
{
	std::string s = url.substr(0, url.find_first_of("?#"));
	s = s.substr(s.find("://") + 3);
	s = s.find('/') == std::string::npos ? "" : s.substr(s.rfind('/') + 1);
	std::string o;
	for (size_t i = 0; i < s.size(); i++) {
		unsigned char c = (unsigned char)s[i];
		if (c == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
			c = (unsigned char)std::strtoul(s.substr(i + 1, 2).c_str(), nullptr, 16);
			i += 2;
		}
		if (std::isalnum(c) && c < 128) o += (char)c;
		else if (c == '-' || c == '_' || c == ' ' || (c == '.' && !o.empty())) o += (char)c;
		else if (!o.empty() && o.back() != ' ') o += ' ';
	}
	if (o.size() > 80) o = o.substr(o.size() - 80);
	while (!o.empty() && (o.front() == ' ' || o.front() == '.')) o.erase(o.begin());
	std::string end = o.size() > 4 ? o.substr(o.size() - 4) : "";
	for (char &c : end) c = (char)std::tolower((unsigned char)c);
	if (k.zip ? end != ".zip" : end != ".iso" && end != ".bin" && end != ".img") o = (o.empty() ? k.name : o) + (k.zip ? ".zip" : ".iso");
	return "Downloaded " + o;   // (no reserved name of Windows can come out)
}

std::string StatusText(int s)
{
	const std::string n = " (" + std::to_string(s) + ")";
	if (s == 404 || s == 410) return "the server has nothing at this URL" + n;
	if (s == 401 || s == 403) return "the server does not give this file to the program" + n;
	return "the server did not send the file" + n;
}

} // namespace

std::string CleanAddress(const std::string &typed, std::string *why)
{
	auto no = [&](const char *t) { if (why) *why = t; return std::string(); };
	std::string s = typed;
	auto blank = [](char c) { return (unsigned char)c <= ' ' || c == '"' || c == '\''; };
	while (!s.empty() && blank(s.back())) s.pop_back();
	while (!s.empty() && blank(s.front())) s.erase(s.begin());
	std::string head = s.substr(0, 8), o;
	for (char &c : head) c = (char)std::tolower((unsigned char)c);
	const size_t at = head.compare(0, 7, "http://") == 0 ? 7 : head == "https://" ? 8 : 0;
	if (!at) return no("the URL has to begin with http:// or https://");
	for (size_t i = 0; i < s.size(); i++) {
		const unsigned char c = (unsigned char)s[i];
		if (i < at) o += (char)std::tolower(c);
		else if (c < ' ' || c == 127) return no("the URL holds more than one line");
		else if (c == '#') break;                                // (for a browser only)
		else if (c > 126 || c == ' ') { static const char h[] = "0123456789ABCDEF"; o += '%'; o += h[c >> 4]; o += h[c & 15]; }
		else o += (char)c;
	}
	const std::string host = o.substr(at, o.find_first_of("/?", at) - at);
	if (host.empty() || host[0] == ':' || host[0] == '.' || host.find('%') != std::string::npos) return no("the URL names no server");
	if (host.find('@') != std::string::npos) return no("a URL with a name and a password in it cannot be used");
	if (o.size() > 4000) return no("the URL is too long");
	return o;
}

bool FindUnfinished(const fs::path &folder, Unfinished &u, const FetchKind &kind)
{
	Note n;
	std::error_code ec;
	const uint64_t have = fs::file_size(PartOf(folder, kind), ec);
	if (ec || !have || !ReadNote(folder, kind, n) || n.same.empty()) return false;
	u = Unfinished{n.url, have, n.total};
	return true;
}

void DropUnfinished(const fs::path &folder, const FetchKind &kind)
{
	std::error_code ec;
	fs::remove(PartOf(folder, kind), ec);
	fs::remove(NoteOf(folder, kind), ec);
	fs::remove(folder, ec);                                      // (only when nothing else is in it)
}

Fetched FetchImage(const std::string &url, const fs::path &folder, const std::function<bool(const FetchNews &)> &news, fs::path &file, std::string *why, const FetchHooks &hooks,
	const FetchKind &kind)
{
	std::string own;
	std::string &reason = why ? *why : own;
	std::error_code ec;
	fs::create_directories(folder, ec);
	const fs::path part = PartOf(folder, kind);
	Note note, old;
	note.url = url;
	uint64_t have = 0;
	if (ReadNote(folder, kind, old) && old.url == url && !old.same.empty()) {
		have = fs::file_size(part, ec);
		if (ec) have = 0;
		note = old;
	}
	if (!have || (note.total && have > note.total)) {
		have = 0;
		note = Note{url, "", 0};
		fs::remove(part, ec);
		if (!WriteNote(folder, kind, note)) { reason = "nothing can be written into the program's own folder"; return Fetched::CannotWrite; }
	}
	std::vector<uint8_t> first;                                  // the first bytes, looked at as they come
	auto refuse = [&](const std::string &t) {
		if (hooks.plant != 1) DropUnfinished(folder, kind);
		reason = t + (have || !first.empty() ? ". What came was removed" : "");
		return Fetched::Refused;
	};
	auto stop = [&] {
		if (!have) DropUnfinished(folder, kind);
		reason = "stopped";
		return Fetched::Stopped;
	};
	bool seen = false;
	if (have) {
		std::ifstream in(part, std::ios::binary);
		first.resize((size_t)std::min<uint64_t>(have, kEnough));
		in.read((char *)first.data(), (std::streamsize)first.size());
	}
	FetchNews n{have, note.total, false};
	bool stopped = false;
	int empty = 0;                                               // tries that brought nothing
	while (!(note.total && have == note.total)) {
		std::string bad, broken;
		Fetched end = Fetched::Refused;
		bool rest = false;
		std::ofstream out;
		uint64_t before = have, claimed = 0;
		int status = 0;
		HttpCalls c;
		c.stop = [&] { n.have = have; n.total = note.total; if (!news(n)) stopped = true; return stopped; };
		c.head = [&](const HttpHead &h) {
			status = h.status;
			if (h.status == 416 && have) {                       // (the file there is another one now)
				have = before = 0;
				note = Note{url, "", 0};
				first.clear();
				fs::remove(part, ec);
				WriteNote(folder, kind, note);
				rest = true;
				return false;
			}
			if (h.status == 408 || h.status == 429 || h.status >= 500) { broken = StatusText(h.status); return false; }
			const bool page = h.type.compare(0, 9, "text/html") == 0;
			if ((h.status != 200 && h.status != 206) || page) {
				const std::string t = h.status != 200 && h.status != 206 ? StatusText(h.status) : Page(kind);
				// (half of it is here: a sign-in page of the network, a link that has run out. That half is not thrown away for it)
				if (have && hooks.plant != 6) { broken = t; empty = 99; }
				else bad = t;
				return false;
			}
			std::string same = h.tag.compare(0, 2, "W/") ? h.tag : "";
			if (same.empty()) same = h.date;
			for (char &q : same) if ((unsigned char)q < ' ') q = ' ';
			uint64_t total = h.length > 0 ? (uint64_t)h.length : 0;
			bool on = false;
			if (h.status == 206) {                                // "bytes 100-199/200"
				uint64_t from = ~0ull, all = 0;
				const size_t a = h.range.find_first_of("0123456789"), s = h.range.find('/');
				if (a != std::string::npos) from = std::strtoull(h.range.c_str() + a, nullptr, 10);
				if (s != std::string::npos) all = std::strtoull(h.range.c_str() + s + 1, nullptr, 10);
				on = have && from == have && (!all || !note.total || all == note.total);
				if (!on) { broken = "the server sent another part than the one asked for"; have = 0; note = Note{url, "", 0}; fs::remove(part, ec); WriteNote(folder, kind, note); first.clear(); return false; }
				total = all ? all : note.total;
			}
			if (hooks.plant == 2 && have) on = true;
			if (!on) { have = before = 0; first.clear(); }
			if (total > kind.most) { bad = "the file is larger than " + kind.largest; return false; }
			// room for the rest of it, and for its files, which are unpacked beside it
			const uint64_t room = Room(folder, hooks), need = total ? 2 * total - have + kSpare : kSpare;
			if (room < need && hooks.plant != 3) {
				end = Fetched::NoRoom;
				bad = "there is not enough free space: the download and its files need " + std::to_string((need + 999999) / 1000000) + " MB, " + std::to_string(room / 1000000) + " MB are free";
				return false;
			}
			note.same = same;
			note.total = total;
			claimed = total;
			if (!WriteNote(folder, kind, note)) { end = Fetched::CannotWrite; bad = "nothing can be written into the program's own folder"; return false; }
			out.open(part, std::ios::binary | (on ? std::ios::app : std::ios::trunc));
			if (!out) { end = Fetched::CannotWrite; bad = "nothing can be written into the program's own folder"; }
			return !!out;
		};
		c.take = [&](const uint8_t *p, size_t k) {
			if (have + k > kind.most || (claimed && have + k > claimed)) { bad = "the file is larger than the server said"; return false; }
			if (first.size() < kEnough) first.insert(first.end(), p, p + std::min(k, kEnough - first.size()));
			if (!seen && first.size() >= 16) {
				bad = OtherThing(first, kind);
				if (bad.empty() && first.size() >= kEnough) {
					if (!kind.zip && !LooksLikeDisc(first)) bad = "what came is not an image of a disc";
					seen = true;
				}
				if (!bad.empty() && hooks.plant != 4) return false;
				bad.clear();
			}
			if (!out.write((const char *)p, (std::streamsize)k) || !out.flush()) {
				end = Fetched::NoRoom;
				bad = "it cannot be written: the drive is full, or it does not allow it";
				return false;
			}
			have += k;
			n.again = false;
			return true;
		};
		std::string net;
		const Http r = HttpGet(url, have, note.same, c, &net);
		out.close();
		if (stopped || r == Http::Stopped) return stop();
		if (!bad.empty()) {
			if (end == Fetched::Refused) return refuse(bad);
			reason = bad;
			// (a full drive: what came is of no use now and takes the room)
			DropUnfinished(folder, kind);
			return end;
		}
		if (rest) { if (++empty > 3) return refuse(StatusText(status)); continue; }
		if (r == Http::Whole && broken.empty()) {
			if (!note.total) {
				if (!have) return refuse("the file is empty");
				break;                                              // (the server never said how long it is: its end is the end)
			}
			if (have == note.total) break;
			net = "the connection ended too early";
		}
		if (!broken.empty()) net = broken;
		empty = have > before ? 0 : empty + 1;
		if (empty >= 5) {
			if (!have) DropUnfinished(folder, kind);
			reason = net.empty() ? "the connection was lost" : net;
			return Fetched::Broken;
		}
		n.again = true;
		const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds((int)(1000 * (1 << std::min(empty, 3)) / hooks.hurry));
		while (std::chrono::steady_clock::now() < until) {
			if (c.stop()) return stop();
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
	}
	n.have = n.total = have;
	news(n);
	std::string t;
	if (!(kind.holds ? kind.holds(part, &t) : ImageHoldsGame(part, &t)) && hooks.plant != 5) return refuse(t);
	fs::path to = folder / NameFrom(url, kind);
	for (int i = 2; fs::exists(to, ec); i++) to.replace_filename(std::to_string(i) + " " + NameFrom(url, kind));
	fs::rename(part, to, ec);
	if (ec) { reason = "the finished file cannot be given its name"; return Fetched::CannotWrite; }
	fs::remove(NoteOf(folder, kind), ec);
	file = to;
	return Fetched::Done;
}

} // namespace pbapp
