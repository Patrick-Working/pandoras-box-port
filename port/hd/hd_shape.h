// hd_shape.h -- HDP1 (docs/PORT_HDPHONE.md): what is done to a picture before and after the model: the same steps as in tools/HD1/make_hdui.py
// (docs/PORT_HDUI.md, "The steps after the upscaler").
#ifndef PB_HD_SHAPE_H
#define PB_HD_SHAPE_H
#include "hd_list.h"

namespace pb {
namespace hd {

constexpr int kBorder = 8;                                       // old pixels round a picture, so that the model sees no edge of it

struct State {                                                   // one picture to be made
	Rgb8 old;
	Mask on;                                                     // its solid pixels
	Mask cut;                                                    // Watch: the button alone, pressed
	Kind kind = Kind::Plain;
	int i = 0, z = 4;                                            // which state; how much larger
	bool down = false, disc = false;
	double cx = 0, cy = 0, r = 0;                                // the disc
	int move = 0;                                                // pressed = the state before it, moved so many pixels: only what that leaves free is made anew
	bool Both() const { return kind == Kind::Photo || kind == Kind::Wrap; }
	bool Slow() const { return !move && (Both() || kind == Kind::Type || kind == Kind::Round || (kind >= Kind::Nav && kind != Kind::Plate)); }
	bool Fast() const { return move || Both() || !Slow(); }
	bool CutOut() const { return kind >= Kind::Nav; }
};
std::vector<State> States(const Pictures &p, const std::vector<Rgb8> &f);   // (without `move`)
int MovedBy(const State &up, const State &down);                 // 1 or 2 if DOWN is UP moved by so many pixels, else 0
Rgb8 Source(const State &s, const Stop &stop);                                     // what the model gets, with the border
Rgb8 OutlineSource(const State &s);                              // Watch, "down, lit", on dark ground: for the button's shape
Rgb8 Half(const Rgb8 &a);                                        // for the discs' second pass

// F, B: the fast and the slow model's picture of O (all with their borders); the result without them. TRUSTED: the share of the slow model's detail kept
Rgb Blend(const Rgb8 &o, const Rgb8 &f, const Rgb8 &b, const Stop &stop, double *trusted = nullptr);
Rgb NoBorder(const Rgb8 &a, int z);

struct Made { Rgb rgb; Plane alpha; };                            // alpha 0..1; empty: solid
// RAW: out of the model, without border. OUTLINE: the model's picture of OutlineSource
Made Finish(const State &s, Rgb raw, const Rgb8 *outline, const Stop &stop);
// the word on a plate (RANDOM, PLAY): the letters taken off and set again; false: this picture has none, or its letters could not be made
bool SetWord(const Pictures &p, const State &s, const State &unlit, const std::vector<uint8_t> &font, Rgb &big);
double Loss(const State &s, const Rgb8 &big);                    // shrunk back against the old picture: the mean difference in levels, solid pixels only

} // namespace hd
} // namespace pb
#endif
