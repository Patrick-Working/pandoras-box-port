// rtf.cpp -- PUN1 (pb/rtf.h, docs/PORT_PUNCH.md 3)
#include "pb/rtf.h"

#include <algorithm>
#include <cstring>

namespace pb {

std::string RtfPara::Text() const
{
	std::string s;
	for (const RtfRun &r : runs) s += r.text;
	return s;
}

namespace {

struct State {
	bool bold = false, italic = false, underline = false, caps = false, skip = false;
	int uc = 1;   // the characters that stand in for one \u
	RtfPara para;   // (its layout only)
};

// groups whose text is no part of the document's body
bool IsHidden(const std::string &w)
{
	static const char *const k[] = {"fonttbl", "colortbl", "stylesheet", "info", "pict", "object", "header", "headerl", "headerr", "headerf", "footer",
		"footerl", "footerr", "footerf", "footnote", "fldinst", "listtable", "listoverridetable", "revtbl", "rsidtbl", "generator", "private", "bkmkstart",
		"bkmkend", "nonesttables", "template", "ftnsep", "ftnsepc", "ftncn", "aftnsep", "aftnsepc", "aftncn"};
	return std::find(std::begin(k), std::end(k), w) != std::end(k);
}

int Cp1252(int u)   // a Unicode value as Windows-1252; -1: it has none
{
	static const uint16_t k[32] = {0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
		0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178};
	if (u < 0) u += 65536;
	if (u < 0x80 || (u >= 0xa0 && u < 0x100)) return u;
	for (int i = 0; i < 32; i++)
		if (k[i] && k[i] == u) return 0x80 + i;
	return -1;
}

int Upper1252(int c)
{
	if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) return c - 32;
	return c == 0x9a || c == 0x9c || c == 0x9e ? c - 16 : c == 0xff ? 0x9f : c;
}

} // namespace

bool ParseRtf(const uint8_t *d, size_t size, std::vector<RtfPara> &out)
{
	out.clear();
	if (size < 6 || std::memcmp(d, "{\\rtf", 5) != 0) return false;
	std::vector<State> stack;
	State s;
	RtfPara cur;
	int skipChars = 0;   // stand-ins after a \u still to come
	auto put = [&](int c) {
		if (s.skip) return;
		if (s.caps) c = Upper1252(c);
		if (cur.runs.empty() || cur.runs.back().bold != s.bold || cur.runs.back().italic != s.italic || cur.runs.back().underline != s.underline)
			cur.runs.push_back(RtfRun{"", s.bold, s.italic, s.underline});
		cur.runs.back().text += (char)c;
	};
	auto endPara = [&] {
		if (s.skip) return;
		RtfPara p = s.para;
		p.runs = std::move(cur.runs);
		cur.runs.clear();
		out.push_back(std::move(p));
	};
	size_t i = 0;
	while (i < size) {
		const uint8_t c = d[i++];
		if (c == '{') {
			if (stack.size() > 1000) return false;
			stack.push_back(s);
			skipChars = 0;
			// a group that opens with \* is one a reader may leave out; none of them holds text of the body
			if (i + 1 < size && d[i] == '\\' && d[i + 1] == '*') s.skip = true;
		} else if (c == '}') {
			if (stack.empty()) return false;
			s = stack.back();
			stack.pop_back();
			skipChars = 0;
			if (stack.empty()) {
				if (!cur.runs.empty()) endPara();
				return true;
			}
		} else if (c == '\\') {
			if (i >= size) break;
			const uint8_t e = d[i];
			if ((e >= 'a' && e <= 'z') || (e >= 'A' && e <= 'Z')) {
				std::string w;
				while (i < size && ((d[i] >= 'a' && d[i] <= 'z') || (d[i] >= 'A' && d[i] <= 'Z'))) w += (char)d[i++];
				bool has = false, minus = false;
				int64_t n = 0;
				if (i + 1 < size && d[i] == '-' && d[i + 1] >= '0' && d[i + 1] <= '9') { minus = true; i++; }
				while (i < size && d[i] >= '0' && d[i] <= '9') {
					has = true;
					n = std::min<int64_t>(n * 10 + (d[i++] - '0'), 100000000);
				}
				if (minus) n = -n;
				if (i < size && d[i] == ' ') i++;
				const bool on = !has || n != 0;
				const int v = (int)n;
				if (w == "bin") i += (size_t)std::min<int64_t>(std::max<int64_t>(n, 0), (int64_t)(size - i));
				else if (IsHidden(w)) s.skip = true;
				else if (w == "par" || w == "sect" || w == "row") endPara();
				else if (w == "line" || w == "page") put('\n');
				else if (w == "tab" || w == "cell") put('\t');
				else if (w == "b") s.bold = on;
				else if (w == "i") s.italic = on;
				else if (w == "ul") s.underline = on;
				else if (w == "ulnone") s.underline = false;
				else if (w == "caps") s.caps = on;
				else if (w == "plain") s.bold = s.italic = s.underline = s.caps = false;
				else if (w == "pard") s.para = RtfPara();
				else if (w == "ql" || w == "qj") s.para.align = 0;
				else if (w == "qr") s.para.align = 1;
				else if (w == "qc") s.para.align = 2;
				else if (w == "li") s.para.left = v;
				else if (w == "fi") s.para.first = v;
				else if (w == "ri") s.para.right = v;
				else if (w == "sb") s.para.before = v;
				else if (w == "sa") s.para.after = v;
				else if (w == "uc") s.uc = std::max(0, v);
				else if (w == "u") {
					const int t = Cp1252(v);
					put(t < 0 ? '?' : t);
					skipChars = s.uc;
				}
				else if (w == "lquote") put(0x91);
				else if (w == "rquote") put(0x92);
				else if (w == "ldblquote") put(0x93);
				else if (w == "rdblquote") put(0x94);
				else if (w == "bullet") put(0x95);
				else if (w == "endash") put(0x96);
				else if (w == "emdash") put(0x97);
			} else {
				i++;
				if (e == '\'') {
					auto hex = [](uint8_t h) { return h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1; };
					if (i + 1 >= size) break;
					const int a = hex(d[i]), b = hex(d[i + 1]);
					i += 2;
					if (skipChars > 0) skipChars--;
					else if (a >= 0 && b >= 0 && a * 16 + b >= 32) put(a * 16 + b);
				} else if (e == '\\' || e == '{' || e == '}') {
					if (skipChars > 0) skipChars--;
					else put(e);
				} else if (e == '~') put(0xa0);
				else if (e == '_') put('-');
				else if (e == '\r' || e == '\n') endPara();   // (an escaped line end is \par)
			}
		} else if (c == '\t') put('\t');
		else if (c >= 32) {
			if (skipChars > 0) skipChars--;
			else put(c);
		}
	}
	if (!cur.runs.empty()) endPara();
	return false;
}

} // namespace pb
