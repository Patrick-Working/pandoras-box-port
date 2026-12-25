// pb/hdui.h -- HDU1, HDG1 (docs/PORT_HDUI.md), version 2: the optional file "hdui": the game's own UI pictures, upscaled on the player's PC
// from his own disc (tools/HD1/make_hdui.py). A picture is found by its CONTENT: the file holds the old pixels of each (5 bits a colour) beside the
// large one, so nothing here names a file of the disc, and a picture of another edition simply is not found: then the disc's own is used.
// HDG1: beside the file the folder "hdpics": one small file for each large picture (a city, a box), named after its old pixels' size and sums; it is looked
// for when that picture is on the screen, so one that is made later is used from then on.
// Missing, damaged, cut short, of another version: Open gives nothing and the housing looks as it does without the file.
#ifndef PB_HDUI_H
#define PB_HDUI_H
#include "pb/housing_art.h"

#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace housing {

class HdUi {
public:
	static constexpr uint32_t kVersion = 1;                  // of the file
	static constexpr uint32_t kPicVersion = 1;               // of a file in the folder
	static constexpr size_t kMost = 128u << 20;              // bytes; no file larger than that is read
	// FILE: the whole file's bytes. Null: WHY says what is wrong with it
	static std::shared_ptr<HdUi> Open(std::vector<uint8_t> file, std::string &why);

	static std::shared_ptr<HdUi> Nothing() { return std::make_shared<HdUi>(); }   // HDP1: no file yet, only the folder

	struct Entry {
		int w = 0, h = 0, scale = 0;                         // of the old picture; the large one is SCALE times larger
		bool cut = false;                                     // a button cut out of its wood, for the housing; else whole, as the game shows it
		std::vector<uint16_t> old;                            // X1R5G5B5
		size_t jpeg = 0, jpegSize = 0, mask = 0, maskSize = 0;
	};
	// a large picture unpacked: rows from the bottom up, B G R, ROW bytes each; its outline (from the top down, a byte a pixel; empty: solid)
	struct Big { int w = 0, h = 0; size_t row = 0; bool bottomUp = true; std::vector<uint8_t> bits, mask; };
	size_t Count() const { return m_all.size(); }
	size_t Bytes() const { return m_file.size(); }
	const Entry &At(int i) const { return m_all[(size_t)i]; }
	// the entry whose old picture is PX (w x h, X1R5G5B5; the pure blue 0x001f is transparent), or -1. A little noise is allowed (a 24 bit picture the
	// game has brought to 16 bits); EXACT: none
	int Find(int w, int h, const uint16_t *px, bool cut, bool exact = false) const;
	bool Get(int i, Picture &out) const;                      // the large picture, unpacked; false: it cannot be read
	bool Get(int i, Big &out) const;                          // the same as it comes out of the JPEG

	void SetFolder(std::string utf8) { m_folder = std::move(utf8); }
	const std::string &Folder() const { return m_folder; }
	// the name (without the folder) a picture with these old pixels has there
	static std::string NameOf(int w, int h, const uint16_t *px);
	// a file of the folder, for the old picture W x H of this NAME. SCALE: how much larger. False: not there, damaged, cut short, for another picture
	static bool Load(const std::string &path, const std::string &name, int w, int h, Big &out, int &scale);

private:
	std::vector<uint8_t> m_file;
	std::vector<Entry> m_all;
	std::string m_folder;
};

} // namespace housing
} // namespace pb
#endif
