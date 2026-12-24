// pb/cursors.h -- APP1: the game's own cursor pictures (RT_GROUP_CURSOR 12 / RT_CURSOR 1 of the module LANGENU's place, the file
// PANDORA.EUL of the data folder: 33 cursors, 32 x 32, two of them in 16 colours, the rest black and white). Portable: the picture as
// RGBA with its hot spot; the platform layer makes the system's cursor of it.
#ifndef PB_CURSORS_H
#define PB_CURSORS_H
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pb {

struct CursorImage {
	int w = 0, h = 0, hotX = 0, hotY = 0;
	std::vector<uint32_t> argb;   // w * h, top row first, 0xAARRGGBB, not premultiplied; transparent = 0
	bool Valid() const { return w > 0 && h > 0 && argb.size() == (size_t)w * h; }
};

class CursorSet {
public:
	bool LoadImage(const std::vector<uint8_t> &pe, std::string *error = nullptr);   // a PE file's bytes
	bool LoadFile(const std::string &gamePath, std::string *error = nullptr);       // through DiskFile, read-only
	const CursorImage *Get(int id) const;                                           // null: not one of the game's
	const std::map<int, CursorImage> &All() const { return m_cursors; }
private:
	std::map<int, CursorImage> m_cursors;
};

// the picture at `scale` (0.5 to 8): whole factors by repeated pixels, others by linear mixing with the alpha weighted in
CursorImage ScaleCursor(const CursorImage &c, double scale);

} // namespace pb
#endif
