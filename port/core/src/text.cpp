// text.cpp -- Windows-1252 helpers (see pb/text.h).
#include "pb/text.h"
#include <cstdint>

namespace pb {

// 0x80..0x9F of Windows-1252. Undefined codes (0x81, 0x8D, 0x8F, 0x90, 0x9D) map to the C1 control of the same
// value, as MultiByteToWideChar does.
static const char16_t kCp1252High[32] = {
	0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
	0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

unsigned char Cp1252Upper(unsigned char c)
{
	if (c >= 'a' && c <= 'z') return (unsigned char)(c - 0x20);
	if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return (unsigned char)(c - 0x20);
	switch (c) {
	case 0x9A: return 0x8A;   // s caron
	case 0x9C: return 0x8C;   // oe
	case 0x9E: return 0x8E;   // z caron
	case 0xFF: return 0x9F;   // y diaeresis
	default: return c;        // includes 0xB5 micro and 0xDF sharp s, which have no 1252 upper case
	}
}

unsigned char Cp1252Lower(unsigned char c)
{
	if (c >= 'A' && c <= 'Z') return (unsigned char)(c + 0x20);
	if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return (unsigned char)(c + 0x20);
	switch (c) {
	case 0x8A: return 0x9A;
	case 0x8C: return 0x9C;
	case 0x8E: return 0x9E;
	case 0x9F: return 0xFF;
	default: return c;
	}
}

std::string UpperCp1252(const std::string &s)
{
	std::string r(s);
	for (char &c : r) c = (char)Cp1252Upper((unsigned char)c);
	return r;
}

std::string LowerCp1252(const std::string &s)
{
	std::string r(s);
	for (char &c : r) c = (char)Cp1252Lower((unsigned char)c);
	return r;
}

int CompareNoCase(const std::string &a, const std::string &b)
{
	size_t n = a.size() < b.size() ? a.size() : b.size();
	for (size_t i = 0; i < n; i++) {
		int x = Cp1252Upper((unsigned char)a[i]), y = Cp1252Upper((unsigned char)b[i]);
		if (x != y) return x < y ? -1 : 1;
	}
	if (a.size() == b.size()) return 0;
	return a.size() < b.size() ? -1 : 1;
}

bool EqualNoCase(const std::string &a, const std::string &b) { return a.size() == b.size() && CompareNoCase(a, b) == 0; }

std::u16string Cp1252ToUtf16(const std::string &s)
{
	std::u16string r;
	r.reserve(s.size());
	for (unsigned char c : s)
		r.push_back(c >= 0x80 && c < 0xA0 ? kCp1252High[c - 0x80] : (char16_t)c);
	return r;
}

std::string Utf16ToCp1252(const std::u16string &s, bool *lossy)
{
	std::string r;
	r.reserve(s.size());
	if (lossy) *lossy = false;
	for (char16_t u : s) {
		if (u < 0x80 || (u >= 0xA0 && u <= 0xFF)) { r.push_back((char)u); continue; }
		int found = -1;
		for (int i = 0; i < 32; i++)
			if (kCp1252High[i] == u) { found = i; break; }
		if (found >= 0) r.push_back((char)(0x80 + found));
		else { r.push_back('?'); if (lossy) *lossy = true; }
	}
	return r;
}

std::string Utf16ToUtf8(const std::u16string &s)
{
	std::string r;
	for (size_t i = 0; i < s.size(); i++) {
		uint32_t cp = s[i];
		if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
			cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
			i++;
		}
		if (cp < 0x80) r.push_back((char)cp);
		else if (cp < 0x800) { r.push_back((char)(0xC0 | (cp >> 6))); r.push_back((char)(0x80 | (cp & 0x3F))); }
		else if (cp < 0x10000) {
			r.push_back((char)(0xE0 | (cp >> 12))); r.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
			r.push_back((char)(0x80 | (cp & 0x3F)));
		} else {
			r.push_back((char)(0xF0 | (cp >> 18))); r.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
			r.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); r.push_back((char)(0x80 | (cp & 0x3F)));
		}
	}
	return r;
}

std::string Cp1252ToUtf8(const std::string &s) { return Utf16ToUtf8(Cp1252ToUtf16(s)); }

std::vector<std::string> SplitGamePath(const std::string &path)
{
	std::vector<std::string> parts;
	std::string cur;
	for (char c : path) {
		if (c == '\\' || c == '/') {
			if (!cur.empty()) parts.push_back(cur);
			cur.clear();
		} else {
			cur.push_back(c);
		}
	}
	if (!cur.empty()) parts.push_back(cur);
	return parts;
}

static bool GlobMatch(const char *p, const char *s)
{
	// iterative '*' / '?' matcher, case-insensitive in Windows-1252
	const char *star = nullptr, *mark = nullptr;
	while (*s) {
		if (*p == '?' || (*p != '*' && *p && Cp1252Upper((unsigned char)*p) == Cp1252Upper((unsigned char)*s))) {
			p++; s++;
		} else if (*p == '*') {
			star = p++; mark = s;
		} else if (star) {
			p = star + 1; s = ++mark;
		} else {
			return false;
		}
	}
	while (*p == '*') p++;
	return *p == 0;
}

bool WildcardMatch(const std::string &pattern, const std::string &name)
{
	if (GlobMatch(pattern.c_str(), name.c_str()))
		return true;
	// Win32: "x.*" also matches "x" (a name without an extension), which makes "*.*" match everything
	if (pattern.size() >= 2 && pattern.compare(pattern.size() - 2, 2, ".*") == 0 && name.find('.') == std::string::npos)
		return GlobMatch(pattern.substr(0, pattern.size() - 2).c_str(), name.c_str());
	return false;
}

} // namespace pb
