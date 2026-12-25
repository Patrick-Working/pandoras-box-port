// hd_list.h -- HDP1 (docs/PORT_HDPHONE.md): the game's pictures that are made larger, read out of the player's own files; the same list as
// tools/HD1/make_hdui.py (the_pics, the_list).
#ifndef PB_HD_LIST_H
#define PB_HD_LIST_H
#include "hd_image.h"

#include <map>
#include <memory>
#include <string>

namespace pb {
class GameFiles;
class RofDirectory;
namespace hd {

// how a picture is made. Photo: both models, blended; Wrap: a tile, repeated downwards, blended too; Nav .. Plate: cut out of its wood for the housing
enum class Kind { Photo, Screen, Wrap, Type, Plain, Round, Nav, Watch, Arrow, Body, Key, Plate };

struct Pictures {                                                // one entry of the list: up, down, up lit, down lit; or one picture
	std::string name;
	Kind kind = Kind::Plain;
	bool folder = false;                                         // a file of the folder "hdpics"; else a part of the file "hdui"
	enum Group { Interface, Pieces, Boxes, City, Map, Scene };  // INTERFACE: in the file "hdui" (with MAP); PIECES: small or quick ones; SCENE: tricksters, story pictures, titles of the levels
	Group group = City;
	bool Gui() const { return group <= Boxes; }   // what "Interface Only" makes
	int city = -1;                                               // City: 0..35 (0: the box the others are shown in)
};

class Disc {
public:
	explicit Disc(GameFiles &g);
	~Disc();
	static const std::vector<Pictures> &All();
	// the states of an entry, blue where the game draws nothing; false: this edition of the game has no such picture
	bool Read(const Pictures &p, std::vector<Rgb8> &out);
private:
	bool Rim(const std::string &name, Rgb8 &out);
	bool Png(const std::string &name, Rgb8 &out);
	bool Member(bool screens, const std::string &folder, const std::string &name, std::vector<uint8_t> &out);
	GameFiles &m_g;
	std::map<std::string, std::unique_ptr<RofDirectory>> m_dirs;
};

} // namespace hd
} // namespace pb
#endif
