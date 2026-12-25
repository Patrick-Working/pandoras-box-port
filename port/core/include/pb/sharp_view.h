// pb/sharp_view.h -- HDU1, HDG1 (docs/PORT_HDUI.md), version 2: the sharper pictures of the file hdui and of the folder hdpics inside the game's own
// 800 x 600 picture. The game's picture is only looked at. Which picture of the disc lies where is told by the game's own objects (ShownPicture, pb/ui.h);
// where the frame shows exactly that picture, pixel for pixel, a layer with the sharper one is made; where anything else lies there (a word, a piece, the
// pointer's light, a moving figure) the layer is clear and today's picture is seen. No SDL.
//
// Large pictures are read, unpacked and brought to the output's size by a thread of its own, one at a time; until one is ready today's picture is seen
// there. Kept are only those on the screen and a few seen last (kKeep).
#ifndef PB_SHARP_VIEW_H
#define PB_SHARP_VIEW_H
#include "pb/hdui.h"
#include "pb/surface.h"
#include "pb/ui.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace pb {
namespace housing {

class SharpView {
public:
	static constexpr int kW = 800, kH = 600;
	static constexpr size_t kKeep = 24u << 20;               // bytes of drawn pictures that are not on the screen
	static constexpr size_t kAtOnce = 400000;                // large pixels: a smaller picture (a button) is unpacked at once, up to kAtOnceAll in one frame
	static constexpr size_t kAtOnceAll = 1000000;
	static constexpr size_t kBig = 2200000;                  // up to this size a picture on the screen is kept unpacked too (a help text's ground is scrolled)
	// WAKE: called by the thread when a picture is ready (Arrived is true then)
	explicit SharpView(std::shared_ptr<const HdUi> hd, std::function<void()> wake = nullptr);
	~SharpView();
	SharpView(const SharpView &) = delete;
	SharpView &operator=(const SharpView &) = delete;
	// SHOWN: the frame's picture as it is shown, kW x kH, X1R5G5B5; PICTURES: what the game says lies there, the lowest first; the layer is made W x H
	// pixels large. true: the layer changed, in the part CHANGED
	bool Update(const std::vector<uint16_t> &shown, const ShownPictures &pictures, int W, int H, Rect &changed);
	const Picture &Layer() const { return m_layer; }         // RGBA, alpha 0 = today's picture; empty: nothing known is shown
	bool Any() const { return m_any; }
	void Forget() { m_shown.clear(); }                       // the next Update makes the whole layer anew
	void Drop();                                             // everything that is kept (the pictures were switched off)
	bool Arrived() const;                                    // a picture has become ready: Update has something to do
	bool Busy() const;                                       // one is still being made
	void Settle();                                           // (tests) waits until none is
	size_t Kept() const;                                     // bytes held now: drawn, unpacked, old pixels, the layer
	bool PlantAll = false;                                   // (tests) the layer also where something else is shown
	bool PlantAside = false;                                 // (tests) the pictures are drawn a little beside their places

private:
	struct Known;                                            // a picture of the disc that has a sharper one
	struct Piece { int known = -1, x = 0, y = 0; Rect clip{0, 0, 0, 0}; bool button = false, mask = false;
		bool operator==(const Piece &o) const { return known == o.known && x == o.x && y == o.y && clip.left == o.clip.left && clip.top == o.clip.top && clip.right == o.clip.right && clip.bottom == o.clip.bottom; } };
	struct Drawn { int x = 0, y = 0, w = 0, h = 0; uint64_t used = 0; std::vector<uint8_t> px; };   // a piece at the output's size (R G B A), its place there
	using Key = std::vector<int>;
	struct Job;
	struct Shared;                                           // what the thread and this side both use
	Key KeyOf(const Piece &p) const;
	int Lookup(const Surface &s, const pbwin::RECT &src);
	int FromPack(int entry);
	std::vector<Piece> Pieces(const std::vector<uint16_t> &shown, const ShownPictures &pictures);
	Job JobOf(const Piece &p) const;
	const Drawn *DrawnOf(const Piece &p) const;
	void Make(const std::vector<Piece> &now);
	void Throw(const std::vector<Piece> &now);
	static void Run(Job &j, std::shared_ptr<HdUi::Big> &big, Drawn &d);
	static void Thread(std::shared_ptr<Shared> s, std::function<void()> wake);

	std::shared_ptr<const HdUi> m_hd;
	std::function<void()> m_wake;
	std::vector<Known> m_known;
	std::unordered_map<uint64_t, int> m_seen;                // a surface's pixels (some of them) -> its picture in m_known
	std::shared_ptr<Shared> m_shared;
	std::vector<uint16_t> m_shown;
	std::vector<uint8_t> m_same;                             // per pixel of the frame: the layer covers it
	std::vector<Piece> m_pieces;
	std::map<Key, Drawn> m_drawn;
	Picture m_layer;
	int m_W = 0, m_H = 0;
	uint64_t m_count = 0;
	bool m_any = false;
};

// what lies where in the frame now, the lowest first: the screen's pictures, then those of the open boxes (housing_game.cpp)
void PicturesShown(ShownPictures &out);

} // namespace housing
} // namespace pb
#endif
