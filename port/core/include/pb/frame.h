// pb/frame.h -- the 800 x 600 logical frame on a window of any size (milestone M4, docs/PORT_M4.md).
//
// The original ran 800 x 600 in a DirectDraw full-screen mode (APP_REMAINDER 5); every position of the game is
// absolute in that frame (PORT_REQUIREMENTS 5.3 item 5). The port draws the frame into a 16-bit surface and the
// platform scales it into the window. These functions are the maths both directions use (presentation and input),
// kept free of any platform so they can be tested exactly.
//
// Scaling rule (owner decision, PORT_REQUIREMENTS 5.3 item 5 / 6.3; DEFAULT = Fit):
//   Fit      the largest size with the frame's aspect ratio that fits the window, centred (letterbox / pillarbox
//            bars); any factor.
//   Integer  the largest whole factor (1x, 2x, ...) that fits, centred; falls back to Fit when the window is smaller
//            than the frame. Sharp pixels, wider bars.
//   Stretch  the whole window (aspect ratio not kept).
#ifndef PB_FRAME_H
#define PB_FRAME_H

namespace pb {

enum class ScaleMode { Fit, Integer, Stretch };

// The frame's place in the window, in output pixels: x, y = top-left, w, h = size (>= 1 when the window is not empty).
struct Viewport {
	int x = 0, y = 0, w = 0, h = 0;
	bool integer = false;   // w and h are a whole multiple of the frame size (sampling can be nearest-neighbour)
};

Viewport ComputeViewport(int windowW, int windowH, int frameW, int frameH, ScaleMode mode);

// Window pixel -> frame pixel (floor of the scaled position). `clamp` true: points outside the viewport (bars,
// outside the window during a capture) are clamped to the frame edge, as the cursor of the original's full-screen
// mode never left the screen. Returns whether the point was inside the viewport.
bool WindowToFrame(const Viewport &v, int frameW, int frameH, double wx, double wy, int *fx, int *fy, bool clamp);

// Frame pixel -> the window pixel at the centre of its scaled area.
void FrameToWindow(const Viewport &v, int frameW, int frameH, int fx, int fy, double *wx, double *wy);

// X1R5G5B5 -> 8-bit channels by bit replication ((v << 3) | (v >> 2)); a reference for tests and software paths.
inline void Expand555(unsigned short p, unsigned char *r, unsigned char *g, unsigned char *b)
{
	unsigned r5 = (p >> 10) & 31, g5 = (p >> 5) & 31, b5 = p & 31;
	*r = (unsigned char)((r5 << 3) | (r5 >> 2));
	*g = (unsigned char)((g5 << 3) | (g5 >> 2));
	*b = (unsigned char)((b5 << 3) | (b5 >> 2));
}

} // namespace pb
#endif
