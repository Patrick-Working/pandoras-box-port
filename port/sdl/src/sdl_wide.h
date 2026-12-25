// sdl_wide.h -- WID2 (docs/PORT_WIDE.md): what the SDL back end holds for the WIDE view. Only for sdl_backend.cpp and sdl_wide.cpp.
#ifndef PB_SDL_WIDE_H
#define PB_SDL_WIDE_H
#include "pb/housing.h"
#include "pb/list_swipe.h"
#include "pb/sharp_view.h"
#include "pb/step_cost.h"
#include "pb/touch_zones.h"
#include "pb/text_view.h"
#include "pb/text_strip.h"

#include <functional>
#include <memory>
#include <vector>

#include <SDL3/SDL_render.h>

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
	pb::zones::Hold zone;                            // ZON1: a finger that landed beside a small thing and counts for it
	pbwin::POINT zoneTo{0, 0};                       // the place it pressed there
	pb::ListSwipe swipe;                             // LST1: the list or text a finger swipes, or that runs on
	int64_t swipeFinger = 0;                         // (while SWIPE is held)
	double swipeAt = 0, swipeFrom = 0;               // the finger's height now; how far to the right it landed; units
	int swipeX = 0, swipeY = 0;                      // where the press counts, from where the finger is (it may have landed beside the row)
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
	// PAN1: the part of the frame that is enlarged; the finger is over it (its columns); a press of a finger began over the puzzle; the piece on the pointer
	// while something is enlarged: ON: it is out of the frame's texture and drawn on its own, with the field's scale as soon as the pointer is there
	pb::housing::Field field;
	bool inField = false, pressIn = false;
	double slideX = 0, slideY = 0;                    // the pixel of the frame that the sliding finger landed on
	struct Apart { bool on = false; pb::housing::Carried c; SDL_Texture *t = nullptr; } apart;
	pb::housing::TextView::Canvas fieldLetters;
	SDL_Texture *fieldTexture = nullptr;
	// TCH2: the magnifier as it is drawn: the point of the frame in its middle
	bool plain = false;                                       // (SNP2: LOUPE shows the place as large as it is)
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
	// TXT1 (docs/PORT_TEXT.md): the texts of the game, smooth: SHOWN without them (what the frame's texture has: INTEXTURE), over it the letters, in the
	// picture's place and once more for the magnifier
	pb::housing::TextView text;
	std::vector<uint16_t> inTexture;
	bool textLook = true;
	pb::housing::TextView::Canvas letters, loupeLetters;
	SDL_Texture *lettersTexture = nullptr, *loupeTexture = nullptr;
	// LST2 (pb/text_strip.h): a long text that has been scrolled: its lines' letters (one texture, line below line, each painted once), its ground
	pb::housing::TextStrip strip;
	pb::housing::Middle middle;                      // of the frame, shown by the strip; not Any: there is none
	pb::housing::TextView::Eye stripEye;
	bool strips = false, stripWhole = false;         // the text in front has moved since it was opened; (tests) all of it by the old way for a moment
	const void *stripText = nullptr;                 // which one, and where it stood
	int stripAt = 0;
	SDL_Texture *lines = nullptr;
	uint32_t linesOf = 0;                            // TextStrip::Made
	int linesNext = 0;                               // the row where the next one goes
	struct LineAt { size_t line; int y, h; };
	std::vector<LineAt> linesAt;
	struct GroundTexture { uint64_t id = 0, used = 0; SDL_Texture *t = nullptr; };
	std::vector<GroundTexture> grounds;
	uint64_t groundCount = 0;
};

// the only ways to a texture, counted (pb/step_cost.h)
SDL_Texture *NewTexture(SDL_Renderer *renderer, SDL_PixelFormat format, SDL_TextureAccess access, int w, int h);
bool PutTexture(SDL_Texture *t, const SDL_Rect *r, const void *px, int pitch);

} // namespace pbsdl
#endif
