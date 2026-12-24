// pb/strings.h -- string tables from the resource DLLs and the executable (PORT_REQUIREMENTS 2.3, 2.9).
// The original calls LoadStringA through CStr::LoadString (0x514130) / StrLoadString (0x514360) on four language
// DLLs (WinMain 0x4199f0: langenu, statenu, puzenu, nameenu) and on the executable itself (module NULL: 64 strings).
// The port reads the RT_STRING resources from the owner's files at run time with a small PE reader; nothing is
// copied into the port.
#ifndef PB_STRINGS_H
#define PB_STRINGS_H
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pb {

// RT_STRING table of one PE image (32- or 64-bit). Blocks of 16 strings: id = (block - 1) * 16 + index; each
// string is a u16 length and that many UTF-16LE code units.
class PeStringTable {
public:
	bool LoadImage(const std::vector<uint8_t> &image, std::string *error = nullptr);
	bool LoadFile(const std::string &gamePath, std::string *error = nullptr);   // through DiskFile, read-only
	// LoadStringA on a Windows-1252 system: the string in 1252 bytes; false (and empty) when the id is missing or
	// the string is empty (LoadStringA returns 0 for both). Long strings come back whole, as CStr::LoadString does.
	bool Get(uint32_t id, std::string &out) const;
	bool GetUtf16(uint32_t id, std::u16string &out) const;
	const std::map<uint32_t, std::u16string> &All() const { return m_strings; }
	size_t Count() const { return m_strings.size(); }
	uint16_t Language() const { return m_lang; }
	size_t UnmappableCount() const;   // strings with characters outside Windows-1252
	// RT_MENU (M9): the items of one popup of a menu template (LoadMenuA + GetSubMenu): id, flags (MF_GRAYED 1 ...), text
	struct MenuItem { uint16_t id; uint16_t flags; std::string text; };
	bool GetMenuItems(uint32_t menuId, int popup, std::vector<MenuItem> &out) const;
private:
	std::map<uint32_t, std::u16string> m_strings;   // non-empty strings only
	std::map<uint32_t, std::vector<uint8_t>> m_menus;   // RT_MENU templates by id
	uint16_t m_lang = 0;
};

// The five string modules of the game.
enum class StringModule { Exe, Lang, State, Puz, Name };

class StringTables {
public:
	// Mirrors the start of AppMain 0x4199f0: langenu.dll, statenu.dll, puzenu.dll, nameenu.dll in that order; the
	// first one missing stops the start with its message (strings 0x424-0x427 of LANGENU, or of the executable when
	// LANGENU itself is missing: the module handle is still NULL then). The executable's own table is read first.
	// PORT: each file is looked up in `searchDirs` in order (the original's LoadLibraryA search starts in the
	// executable's directory, the install folder = the port's user root, then the CD's data directory).
	// An empty exeName skips the executable's table (a build whose game executable is not readable).
	bool Load(const std::vector<std::string> &searchDirs, const std::string &exeName = "PANDORA.EUL");
	const std::string &Error() const { return m_error; }
	uint32_t ErrorId() const { return m_errorId; }
	bool Get(StringModule m, uint32_t id, std::string &out) const;
	const PeStringTable &Table(StringModule m) const;
	std::string FoundPath(StringModule m) const;

private:
	PeStringTable m_tables[5];
	std::string m_paths[5];
	std::string m_error;
	uint32_t m_errorId = 0;
};

} // namespace pb
#endif
