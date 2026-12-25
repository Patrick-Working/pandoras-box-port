// pb/housing_art.h -- WID1 (docs/PORT_WIDE.md, docs/PORT_WIDE_TOUCH.md): the pictures of the WIDE view's housing, version 1.
// The carved wood left and right of the 4:3 game picture, built when the program starts from the player's own disc (SCREENS.ROF through
// the port's image loaders). The buttons ARE the game's own small ones, enlarged in one step to the output's real size with their own states
// (WID2, the owner 2026-12-24); only where the game has no picture for an action, a copper one is drawn by us; lettering by the port's own font
// code (the game's BKANT.TTF). Nothing of the game's pictures is in this source: only where each piece is cut.
// Output: plain RGBA pictures (8 bits a channel, straight alpha). No SDL, no window, no game state read or changed.
// A missing or damaged picture never stops anything: its place is a plain dark panel.
#ifndef PB_HOUSING_ART_H
#define PB_HOUSING_ART_H
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pb {
class Directory;
class Surface;
namespace housing {

class HdUi;                                              // pb/hdui.h: the optional sharper pictures

struct Picture {
	int w = 0, h = 0;
	std::vector<uint8_t> px;                         // w * h * 4: R, G, B, A
	void Create(int width, int height, uint32_t rgba = 0);   // 0xRRGGBBAA (a size below 1 or absurd: empty)
	bool Empty() const { return px.empty(); }
	uint8_t *At(int x, int y) { return px.data() + ((size_t)y * (size_t)w + (size_t)x) * 4; }
	const uint8_t *At(int x, int y) const { return px.data() + ((size_t)y * (size_t)w + (size_t)x) * 4; }
	void Blend(const Picture &src, int x, int y);    // src over this, clipped
};

// What is engraved on a button
enum class Sign { Cw, Ccw, FlipH, FlipV, Zoom, Back, Menu, Help, Left, Right, Grid, Slow, Normal, Remove, Blue, Yellow, Red, Green, Eraser, Undo, Pause, Hint };   // drawn: where the game's own picture is missing
enum class Look { Normal, Pressed, Lit };                // Lit = the tool in use

constexpr double kUnitsHigh = 600.0;                     // the game's height; all housing measures are in these units
constexpr double kPost = 54.0;                           // the scrollwork post at the outer edge
constexpr double kPlateTop = 124.0;                      // the note plate: 248 units high from here
constexpr double kMaxSide = 800 / 3.0;                   // the side at 20:9; no panel is wider

class Art {
public:
	// bits of Missing()
	enum : unsigned { kWood = 1, kRails = 2, kGold = 4, kNav = 8 };
	Art();
	~Art();
	Art(const Art &) = delete;
	Art &operator=(const Art &) = delete;
	// reads 100.RIM, 300.RIM, 400.RIM, GOLDTILE.RIM and the strips 50B, 52B, 54B, 303B, 304B, 306B, 307B .RIM out of DIR (FW().ScreensDir(); null: everything missing)
	void Load(Directory *dir);
	unsigned Missing() const { return m_missing; }
	// HDU1: the file "hdui" (null: none). Before Load. Whatever it does not hold looks as without it
	void UseSharp(std::shared_ptr<const HdUi> hd) { m_hd = std::move(hd); }
	const std::shared_ptr<const HdUi> &Sharp() const { return m_hd; }
	void ShowSharp(bool on) { m_useSharp = on; }           // false: the disc's own pictures although the file is there (whoever keeps drawn pictures drops them)
	bool SharpShown() const { return m_hd && m_useSharp; }

	// one side of the housing: UNITS wide (0 .. kMaxSide), drawn pxW x pxH; PLATE = with the framed marble note plate (only drawn where the
	// door is wide enough: HasPlate). Empty for a size below 1 pixel.
	// RAILS: what the game's picture has at its edges now, so that the join does not show: 0 the rails of the main menu and the puzzles,
	// 1 those of the map, the city, Puzzles Only and the gallery (other wood at the bottom), 2 none (the book, the movie): a deep shadow
	Picture Panel(bool left, double units, int pxW, int pxH, bool plate, int rails = 0, double postWidth = kPost) const;   // (UIX1: POSTWIDTH 0 .. kPost: only so much of the post at the edge)
	static bool HasPlate(double units) { return units - kPost > 150.0; }
	static double PlateWidth(double units);              // units (0 = no plate); the plate is centred on the door, from kPlateTop down

	Picture Button(int diam, Sign sign, Look look) const;   // the picture is ButtonPad(diam) larger on every side (shadow, side)
	static int ButtonPad(int diam) { return diam / 5; }

	// ---- the game's own button pictures, four states each (up, down, up under the pointer, down under the pointer). KEY: the game's id of the
	// button (0x36 Menu, 0x34 Back, 0x32 Help, 0x12f Pause, 0x130 Restart, 0x132 Free Puzzle, 0x133 Hint come with Load). Transparent: the pure blue; in the strips and the
	// tray arrows also the shadow with the wood in it (Outline); round the six of Find and Fill the wood outside their round-ended body
	bool LoadFaces(int key, Directory *dir, const std::string names[4]);   // once a key; false: a picture is missing or damaged (Has stays false)
	bool HasFaces(int key) const;
	bool Tried(int key) const;
	// ALN1: the menu of the wide view, the game's own large box (900.RIM, 482 x 468: carved top with a round field, wood) drawn pxW x pxH; plain wood
	// when that is missing. Its rows: the game's bare copper plate (704B.RIM), key kPlateKey
	Picture MenuBox(int pxW, int pxH) const;
	static constexpr int kPlateKey = 0x704;
	// the part of the picture that is not transparent, in the game's pixels: its place in the button and its size
	void FaceBox(int key, int &x, int &y, int &w, int &h) const;
	// ALN1: the part of FaceBox the eye takes for the button (its bright body, without the shadow the picture brings along at the lower right):
	// this, not the picture's box, is put in the middle of a column or a row
	void FaceBody(int key, double &x, double &y, double &w, double &h) const;
	// a small picture with its four states from elsewhere (the tray arrows, painted by the puzzles themselves)
	bool PutFaces(int key, const Picture p[4]);
	// FaceBox drawn pxW x pxH, FacePad(pxH) larger on every side for the shadow. MIRROR: the sign the other way round, the light as it was.
	// GREY: half see-through, as the game shows a button that cannot be used
	Picture Face(int key, int state, int pxW, int pxH, bool grey, bool mirror) const;
	// UIX1: the bare copper plate PXW x PXH at any length: enlarged evenly, its middle cut; ENDS: with the two handles
	Picture Bar(int state, int pxW, int pxH, bool grey, bool ends) const;
	static int FacePad(int pxH) { return pxH / 7 + 1; }

	// text in the game's font, SIZE pixels per em, smooth at every size whatever the game's own text look is
	static double TextWidth(const std::string &s, double size);
	static void Text(Picture &dst, double x, double baseline, const std::string &s, double size, uint32_t rgb, bool shadow = true);
	static void TextCentred(Picture &dst, double cx, double cy, const std::string &s, double size, uint32_t rgb, bool shadow = true);
	static std::vector<std::string> Wrap(const std::string &s, double size, double width);

private:
	Picture Draw(int key, int state, int pxW, int pxH, bool grey, bool mirror, int wide, bool ends) const;
	struct Rgb;                                          // a picture in floats (three channels)
	static bool Fetch(Rgb &out, const char *name, Directory *dir, int minW, int minH);
	static Rgb Crop(const Rgb &s, int x0, int y0, int x1, int y1);
	static Rgb Resize(const Rgb &s, int w, int h, bool soft = false);   // Lanczos; SOFT: a B-spline (for outlines)
	struct Faces;
	void Put(int key, const Rgb f[4], bool wood, bool body);
	static void Outline(int key, const Rgb f[4], std::vector<uint8_t> cut[2], std::vector<float> round[2]);
	static Rgb Join(const Rgb &s, int w, int z = 1);     // narrower by cutting the middle, blended over 12 pixels (Z: times larger)
	static void Mirror(Rgb &s);
	static void Paste(Rgb &d, const Rgb &s, int x, int y);
	int SharpOf(const Rgb &s, bool cut) const;           // HDU1: the picture of m_hd for S (as it came from the disc, the pure blue clear), or -1
	static Rgb Piece(const Picture &s, int x0, int y0, int x1, int y1);
	bool SharpParts(int rails) const;                    // the panels' pieces, four times the game's size, and one kind of rails (each once)
	static Rgb Shrink(const Rgb &s, int w, int h);       // as Resize, quicker for large pictures
	bool SharpFace(const Faces &f, int state, int pxW, int pxH, Rgb &colour, Rgb &outline, double &slope) const;
	bool Large(const Rgb &s, int pxW, int pxH, Rgb &out) const;   // a whole picture of the disc drawn pxW x pxH from its sharp one; false: there is none
	std::shared_ptr<const HdUi> m_hd;
	bool m_useSharp = true;
	struct Parts;
	Parts *m;
	unsigned m_missing = ~0u;
};

} // namespace housing
} // namespace pb
#endif
