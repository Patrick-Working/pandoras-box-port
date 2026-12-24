// frame.cpp -- viewport maths of the logical frame (pb/frame.h; milestone M4).
#include "pb/frame.h"

#include <cmath>

namespace pb {

static Viewport Fit(int ww, int wh, int fw, int fh)
{
	Viewport v;
	// width-limited when ww / fw <= wh / fh (integer cross-multiplication, no rounding drift)
	if ((long long)ww * fh <= (long long)wh * fw) {
		v.w = ww;
		v.h = (int)(((long long)ww * fh * 2 + fw) / (2LL * fw));   // rounded
	} else {
		v.h = wh;
		v.w = (int)(((long long)wh * fw * 2 + fh) / (2LL * fh));
	}
	if (v.w < 1) v.w = 1;
	if (v.h < 1) v.h = 1;
	v.x = (ww - v.w) / 2;
	v.y = (wh - v.h) / 2;
	v.integer = v.w % fw == 0 && v.h % fh == 0 && v.w / fw == v.h / fh;
	return v;
}

Viewport ComputeViewport(int ww, int wh, int fw, int fh, ScaleMode mode)
{
	Viewport v;
	if (ww <= 0 || wh <= 0 || fw <= 0 || fh <= 0) return v;
	switch (mode) {
	case ScaleMode::Stretch:
		v.w = ww;
		v.h = wh;
		v.integer = ww % fw == 0 && wh % fh == 0 && ww / fw == wh / fh;
		return v;
	case ScaleMode::Integer: {
		int k = ww / fw < wh / fh ? ww / fw : wh / fh;
		if (k < 1) return Fit(ww, wh, fw, fh);
		v.w = fw * k;
		v.h = fh * k;
		v.x = (ww - v.w) / 2;
		v.y = (wh - v.h) / 2;
		v.integer = true;
		return v;
	}
	case ScaleMode::Fit:
	default:
		return Fit(ww, wh, fw, fh);
	}
}

bool WindowToFrame(const Viewport &v, int fw, int fh, double wx, double wy, int *fx, int *fy, bool clamp)
{
	if (v.w <= 0 || v.h <= 0) {
		*fx = *fy = 0;
		return false;
	}
	double x = std::floor((wx - v.x) * fw / v.w);
	double y = std::floor((wy - v.y) * fh / v.h);
	bool inside = x >= 0 && y >= 0 && x < fw && y < fh;
	if (clamp) {
		if (x < 0) x = 0;
		if (y < 0) y = 0;
		if (x > fw - 1) x = fw - 1;
		if (y > fh - 1) y = fh - 1;
	}
	// keep the values in int range for wild inputs
	if (x < -1e9) x = -1e9;
	if (y < -1e9) y = -1e9;
	if (x > 1e9) x = 1e9;
	if (y > 1e9) y = 1e9;
	*fx = (int)x;
	*fy = (int)y;
	return inside;
}

void FrameToWindow(const Viewport &v, int fw, int fh, int fx, int fy, double *wx, double *wy)
{
	*wx = v.x + (fx + 0.5) * v.w / fw;
	*wy = v.y + (fy + 0.5) * v.h / fh;
}

} // namespace pb
