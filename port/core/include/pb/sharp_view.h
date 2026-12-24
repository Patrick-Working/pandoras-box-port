// pb/sharp_view.h -- HDU1 (docs/PORT_HDUI.md), version 1, a TRIAL: the sharper pictures of the file hdui inside the game's own
// 800 x 600 picture. The game's picture is only looked at. Where it shows exactly the known original (a screen's background, a frame, a button), pixel
// for pixel, a layer with the sharper picture is made; where anything else lies there (a word, a piece, a box, the pointer's light) the layer is clear and
// today's picture is seen. No SDL.
#ifndef PB_SHARP_VIEW_H
#define PB_SHARP_VIEW_H
#include "pb/hdui.h"
#include "pb/surface.h"

#include <map>
#include <memory>
#include <vector>

namespace pb {
namespace housing {

class SharpView {
public:
	static constexpr int kW = 800, kH = 600;
	explicit SharpView(std::shared_ptr<const HdUi> hd) : m_hd(std::move(hd)) {}
	// SHOWN: the frame's picture as it is shown, kW x kH, X1R5G5B5; BUTTONS: where the game's buttons are; the layer is made W x H pixels large.
	// true: the layer changed, in the part CHANGED
	bool Update(const std::vector<uint16_t> &shown, const std::vector<Rect> &buttons, int W, int H, Rect &changed);
	const Picture &Layer() const { return m_layer; }         // RGBA, alpha 0 = today's picture; empty: nothing known is shown
	bool Any() const { return m_any; }
	void Forget() { m_shown.clear(); }
	bool PlantAll = false;                                   // (tests) the layer also where something else is shown

private:
	struct Piece { int entry = -1, x = 0, y = 0, w = 0, h = 0; bool operator==(const Piece &o) const { return entry == o.entry && x == o.x && y == o.y && w == o.w; } };
	struct Drawn { int x = 0, y = 0, w = 0, h = 0; std::vector<uint8_t> px; };   // a piece at the output's size (R G B), its place there
	std::vector<Piece> Known(const std::vector<uint16_t> &shown, const std::vector<Rect> &buttons) const;
	const Drawn *DrawnOf(const Piece &p);
	std::shared_ptr<const HdUi> m_hd;
	std::vector<uint16_t> m_shown;
	std::vector<uint8_t> m_same;                             // per pixel of the frame: the layer covers it
	std::vector<Piece> m_pieces;
	std::map<std::vector<int>, Drawn> m_drawn;
	Picture m_layer;
	int m_W = 0, m_H = 0;
	bool m_any = false;
};

// the buttons on the screen, in the pixels of the frame (housing_game.cpp)
void ButtonPlaces(std::vector<Rect> &out);

} // namespace housing
} // namespace pb
#endif
