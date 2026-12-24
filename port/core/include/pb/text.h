// pb/text.h -- byte strings of the game and their code page.
// Game strings (file names, CStr) are byte strings in the ANSI code page of the language build: Windows-1252 for the
// US and French releases. The port keeps them as std::string of those bytes and converts only at the edges
// (operating-system file names, UTF-8 for a future renderer).
#ifndef PB_TEXT_H
#define PB_TEXT_H
#include <string>
#include <vector>

namespace pb {

// CharUpperA / CharLowerA of a Windows-1252 system (used by CStr::MakeUpper 0x513290 -> ROF lookup 0x491a30).
unsigned char Cp1252Upper(unsigned char c);
unsigned char Cp1252Lower(unsigned char c);
std::string UpperCp1252(const std::string &s);
std::string LowerCp1252(const std::string &s);
// _stricmp-style comparison after upper-casing both sides (0 = equal).
int CompareNoCase(const std::string &a, const std::string &b);
bool EqualNoCase(const std::string &a, const std::string &b);

// Windows-1252 <-> UTF-16 / UTF-8. Characters without a 1252 code become '?' (WideCharToMultiByte's default char);
// `lossy` (optional) is set when that happened.
std::u16string Cp1252ToUtf16(const std::string &s);
std::string Utf16ToCp1252(const std::u16string &s, bool *lossy = nullptr);
std::string Utf16ToUtf8(const std::u16string &s);
std::string Cp1252ToUtf8(const std::string &s);

// Game paths use backslashes ("LEVEL.01.MAUI\CITY.06.CAIRO\..."). Split on '\' and '/' (empty parts dropped).
std::vector<std::string> SplitGamePath(const std::string &path);

// FindFirstFile-style wildcard match ('*', '?', case-insensitive; a trailing ".*" also matches a name without a dot,
// so "*.*" matches every name). 8.3 short-name matching of Win32 is not emulated.
bool WildcardMatch(const std::string &pattern, const std::string &name);

} // namespace pb
#endif
