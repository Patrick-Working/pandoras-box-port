// hd_image.h -- HDP1 (docs/PORT_HDPHONE.md): the small picture tools the upscaling needs. Each does what the function of the same meaning in
// scipy.ndimage / Pillow does (named beside it), so that the results can be compared with tools/HD1/make_hdui.py.
#ifndef PB_HD_IMAGE_H
#define PB_HD_IMAGE_H
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pb {
namespace hd {

// thrown out of any longer step when the user has stopped the work
struct Stopped {};
struct Stop {
	std::atomic<bool> now{false}, pause{false};     // PAUSE: waits where it is
	std::atomic<double> warm{0};                                 // rests after each step so many times as long as it took: a warm phone
	mutable std::atomic<double> rested{0}, paused{0};            // seconds spent waiting for either; for PAUSE alone
	// THRIFT: processor cores on average, BURST: core seconds that may be saved up for a quick stretch; 0: as much as there is. (A OnePlus 6T ended the
	// work by force after 76 minutes: more than about 11 % of its eight cores over five minutes in the background, the battery at 40 degrees)
	std::atomic<double> thrift{0}, burst{30};
	void (*seen)() = nullptr;                                    // test: called at every look, to measure how long it takes from one to the next
};
void Rest(const Stop &s);                                        // while it is to pause
void Ease(const Stop &s, double worked);                         // after a long step of so many seconds: rests WARM times as long
double CoreSeconds();                                            // of the processor, by this process
void Save(const Stop &s);                                        // rests while more than THRIFT was used
inline void Check(const Stop &s)
{
	if (s.seen) s.seen();
	if (s.thrift.load(std::memory_order_relaxed) > 0) Save(s);
	if (s.pause.load(std::memory_order_relaxed)) Rest(s);
	if (s.now.load(std::memory_order_relaxed)) throw Stopped();
}

struct Rgb8 {                                                    // rows from the top down, R G B
	int w = 0, h = 0;
	std::vector<uint8_t> v;
	void Create(int W, int H) { w = W; h = H; v.assign((size_t)W * (size_t)H * 3, 0); }
	uint8_t *At(int x, int y) { return v.data() + ((size_t)y * (size_t)w + (size_t)x) * 3; }
	const uint8_t *At(int x, int y) const { return v.data() + ((size_t)y * (size_t)w + (size_t)x) * 3; }
};
struct Plane {                                                   // one number a pixel
	int w = 0, h = 0;
	std::vector<float> v;
	Plane() = default;
	Plane(int W, int H, float f = 0) : w(W), h(H), v((size_t)W * (size_t)H, f) {}
	float *Row(int y) { return v.data() + (size_t)y * (size_t)w; }
	const float *Row(int y) const { return v.data() + (size_t)y * (size_t)w; }
	float &At(int x, int y) { return Row(y)[x]; }
	float At(int x, int y) const { return Row(y)[x]; }
};
struct Rgb { Plane c[3]; };
struct Mask {
	int w = 0, h = 0;
	std::vector<uint8_t> v;
	Mask() = default;
	Mask(int W, int H, bool on = false) : w(W), h(H), v((size_t)W * (size_t)H, on ? 1 : 0) {}
	uint8_t &At(int x, int y) { return v[(size_t)y * (size_t)w + (size_t)x]; }
	uint8_t At(int x, int y) const { return v[(size_t)y * (size_t)w + (size_t)x]; }
	bool In(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
	bool Any(bool on) const { for (uint8_t q : v) if ((q != 0) == on) return true; return false; }
};

inline bool Blue(const uint8_t *p) { return p[0] < 9 && p[1] < 9 && p[2] > 246; }
inline double Light(double r, double g, double b) { return r * .3 + g * .6 + b * .1; }

inline uint8_t Round(float v)                                    // to a whole number, half to even, as numpy.round; clipped
{
	if (!(v > 0)) return 0;
	if (v >= 255) return 255;
	const int q = (int)(v + .5f);
	return (uint8_t)(q - ((float)q - v == .5f && (q & 1)));
}
Rgb Floats(const Rgb8 &a);
Rgb8 Bytes(const Rgb &a);                                        // clipped, rounded half to even (numpy.round)
Rgb8 Crop(const Rgb8 &a, int x0, int y0, int x1, int y1);

enum class Edge { Reflect, Constant };
void Gauss(Plane &a, double sigma, const Stop &stop, Edge edge = Edge::Reflect);   // gaussian_filter, 4 sigma wide, both ways
void GaussWrapX(Plane &a, double sigma);                         // gaussian_filter1d along x, mode wrap
float Lookup(const Plane &a, double y, double x, bool nearest);  // map_coordinates order 1; outside: 0, or NEAREST: the edge

// Pillow's Image.resize for floats: bicubic (a = -1/2) and Lanczos (3 lobes), with the filter made wider when it shrinks
enum class Filter { Bicubic, Lanczos };
Plane Resize(const Plane &a, int W, int H, Filter f);
// the same x 4 bicubic, but a row at a time: a picture sixteen times larger never lies in memory as floats
class RowsUp {
public:
	RowsUp(const Plane &a, int z, const Stop &stop);
	void Row(int Y, float *out) const;                           // row Y of the large picture, w * z numbers
private:
	Plane m_wide;
	std::vector<int> m_first;
	std::vector<float> m_k;
	int m_n = 0;
};
Plane ZoomLinear(const Plane &a, int z, const Stop &stop);       // zoom(order 1, mode nearest, grid_mode)

int Label(const Mask &on, bool eight, std::vector<int> &out, std::vector<int> &count);   // connected areas, 1..n; count[0] is the rest
Mask Dilate(const Mask &a);                                      // binary_dilation, the four neighbours
Mask Erode(const Mask &a, int n);                                // binary_erosion with n x n (2 or 3); outside counts as off
void Spread(Rgb &a, const Mask &on, const Stop &stop);           // the colours of ON go on under the rest (nearest one, then six 3 x 3 means)

} // namespace hd
} // namespace pb
#endif
