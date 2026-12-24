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
	uint64_t last = 0;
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
	std::vector<int64_t> keptFingers;
	// TCH2: the magnifier as it is drawn: the point of the frame in its middle
	bool loupe = false;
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
