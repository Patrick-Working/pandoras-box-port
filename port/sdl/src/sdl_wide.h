// sdl_wide.h -- WID2 (docs/PORT_WIDE.md): what the SDL back end holds for the WIDE view. Only for sdl_backend.cpp and sdl_wide.cpp.
#ifndef PB_SDL_WIDE_H
#define PB_SDL_WIDE_H
#include "pb/housing.h"
#include "pb/sharp_view.h"

#include <functional>
#include <memory>
#include <vector>

struct SDL_Texture;

namespace pbsdl {

struct Wide {
	pb::housing::Housing h;
	std::function<void(bool)> labelsChanged, hdChanged;
	std::function<void()> packPages;                 // PACK1
	bool hd = false;                                 // as told to hdChanged last
	bool labels = false;                             // as told to labelsChanged last
	SDL_Texture *side[2] = {nullptr, nullptr};       // left, right: at the output's own size
	pb::housing::Picture painted[2];
	uint32_t drawn[2] = {0, 0};                      // the Revision the pictures show
	bool stale[2] = {true, true};
	// ALN1: the menu's box over the picture; the game's small drop-down under it: the frame as it was before it opened is shown in its place
	SDL_Texture *menu = nullptr;
	pb::housing::Picture menuPainted;
	uint32_t menuDrawn = 0;
	bool menuStale = true, menuOpen = false;
	std::vector<pb::housing::Cover> covers;          // in the frame's texture now
	uint64_t last = 0, asked = 0;                    // (ASKED: HDP1, the work at the pictures)
	// ALN1: the tray arrows as they are drawn over the picture, and their textures by key, state and size
	std::vector<pb::housing::Arrow> arrows;
	struct ArrowTexture { int key = 0, state = 0, w = 0, h = 0; SDL_Texture *t = nullptr; };
	std::vector<ArrowTexture> arrowTextures;
	bool arrowPress = false;                         // a finger went down on one: it stays there until it leaves the arrow's room
	// the mouse: buttons (bits) the game holds, buttons whose press was not the game's; the housing's own press; over a panel or a covered place
	unsigned game = 0, kept = 0;
	bool press = false, over = false;
	bool leave = false, parked = false;        // the housing's own click has left the game's pointer on a covered button; it has been taken away since
	int64_t finger = 0;                              // the finger on the housing (kNone: none), others that began there
	bool fingerOn = false;
	uint64_t fingerMs = 0;                           // since when it is there
	// where it landed, output pixels; MOVED: it has been away from there; NEVER: it was one of two that enlarged the picture, it comes to nothing more
	struct Kept { int64_t id; double x, y; bool moved = false, never = false; };
	std::vector<Kept> keptFingers;
	// (TCH3) two fingers in the picture: they enlarge it and move it, and press nothing. All fingers' last places, output pixels
	std::vector<Kept> fingers;
	struct Pinch { bool on = false, moved = false; int64_t a = 0, b = 0; double ax = 0, ay = 0, bx = 0, by = 0, apart = 1, zoom = 1, x = 0, y = 0; uint64_t ms = 0; } pinch;
	bool zoomDraw = false;                           // the picture stands elsewhere than it is drawn
	const void *zoomIn = nullptr;                    // the puzzle it was enlarged in
	// TCH2: the magnifier as it is drawn: the point of the frame in its middle
	bool loupe = false;
	bool mark = false;                                          // (TCH3) the gold frame round the stack whose top piece Rotate turns
	pb::housing::Housing::Box markAt;
	int loupeX = 0, loupeY = 0;
	bool unheard = false;                            // the game was paused (the app left) before it had read the release of a drag: told again at the return
	int unheardX = 0, unheardY = 0;
	// HDU1: the sharper layer over the game's picture (only with the file hdui): the pixels of the frame's texture, whether they changed, the layer
	std::unique_ptr<pb::housing::SharpView> sharp;
	std::vector<uint16_t> shown;
	bool look = true;
	SDL_Texture *layer = nullptr;
};

} // namespace pbsdl
#endif
