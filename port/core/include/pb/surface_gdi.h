// pb/surface_gdi.h -- the few GDI drawing calls the surface code made, done in software on pb::Surface.
//
// The original drew through GDI into DIB sections (SB 4.3, 5): BitBlt with a raster operation or between different
// depths, the masked composition SRCAND (mask) + SRCPAINT (colour), FillRect with a solid brush, PatBlt with a hatch
// brush. The rules below were measured on the system GDI with DIB sections (tests/m2_emu.py, group "gdi"; Windows 10):
//   * a source pixel is turned into a colour: 16 bit X1R5G5B5 channel v -> (v << 3) | (v >> 2); 24 bit B, G, R;
//     depths 1 / 4 / 8 through the source's own DIB colour table (also for 1-bit sources: NOT the text / background
//     colours of the DC);
//   * a colour is turned into a destination pixel: 16 bit by truncation (c >> 3 per channel); 24 bit exact; depths
//     1 / 4 / 8 by the nearest colour-table entry (squared RGB distance, first minimum);
//   * equal depths with equal colour tables copy the raw values;
//   * the raster operation (ROP3 truth table) is applied to raw destination-format values;
//   * the rectangle is clipped to the destination AND to the source surface: destination pixels whose source would lie
//     outside the source surface are left unchanged.
// Known difference (PORT): GDI's colour matching when converting INTO 8-bit surfaces is not a plain nearest-entry
// search (it agreed with it for 453 of 512 random colours) and solid brushes on 4-bit surfaces are dithered. The game
// converts only into 16 bit (every SetBitDepth call passes 16), so these cases are not reproduced.
#ifndef PB_SURFACE_GDI_H
#define PB_SURFACE_GDI_H
#include "pb/surface.h"

#include <functional>

namespace pb {
namespace gdi {

uint32_t ReadPixel(const Surface &s, int x, int y);              // raw value (24 bit: B | G << 8 | R << 16)
void WritePixel(Surface &s, int x, int y, uint32_t v);
ColorRef PixelToColor(const Surface &s, uint32_t v);
uint32_t ColorToPixel(const Surface &s, ColorRef c);

// BitBlt between two surfaces (DIB sections in the original). `brush` is the pattern colour for the pattern rops;
// `clip` (optional) is the clip rectangle of the destination DC (sprite layers paint under a dirty-rectangle clip).
bool BitBlt(Surface &dst, int x, int y, int w, int h, const Surface *src, int sx, int sy, uint32_t rop, ColorRef brush = 0,
	const Rect *clip = nullptr);
// FillRect with a solid brush.
bool FillRect(Surface &dst, const Rect &r, ColorRef c);
// M5: Windows 98's dithered solid brushes on 16-bit surfaces (off by default; pbwin::SetWin98TextRules switches it).
// BrushPixel: the brush's pixel at (x, y) of the surface; `display` = drawn by the display driver (exact colours stay).
void SetWin98Brushes(bool on);
bool Win98Brushes();
uint32_t BrushPixel(const Surface &s, int x, int y, ColorRef c, bool display);
// PatBlt with a hatch brush (styles 0..5 = HS_HORIZONTAL .. HS_DIAGCROSS), background colour `bk` (DC default white,
// background mode OPAQUE), brush origin (0, 0).
bool PatBltHatch(Surface &dst, int x, int y, int w, int h, int style, ColorRef fg, ColorRef bk, uint32_t rop);

// GDI1 (docs/GDI_M1.md): WINDOWS 98'S RASTER RULES, MEASURED on the exe's pictures (not readable: the system's GDI), each ONCE here;
// pbwin (win_gdi.cpp) and the types' drawing call them. Coordinates as the caller gives them (no clip here: the callbacks clip).
// tests/gdi98.py holds the same rules in Python for the emulator scripts: keep the two in step.
struct IPoint { int x = 0, y = 0; };
using SpanFn = std::function<void(int x0, int x1, int y)>;   // the pixels [x0, x1) of row y
using PixelFn = std::function<void(int x, int y)>;
// Rule 3, THE SCAN CONVERSION of a convex polygon with integer corners (CreatePolygonRgn / PtInRegion / GetRgnBox, a brush's fill of
// Polygon, the wide pen's sweep): rows y in [top, bottom); per row the crossings of the edges at the integer y (an edge counts when
// ymin <= y < ymax), the span [round(xl), round(xr)) with round(v) = floor(v + 1/2) (ties UP).
bool ConvexSpan(const IPoint *p, int n, int y, int &x0, int &x1);   // false: nothing in row y
void ScanConvex(const IPoint *p, int n, const SpanFn &f);
// Rule 1, A PEN OF WIDTH w >= 2 from a to b: the segment swept by the axis-aligned square [-w/2, w/2] x [-w/2, w/2] (w / 2 in integers;
// the convex hull of the squares at the two ends), scan-converted by rule 3. Both ends covered (a point gives the square).
void WideSegment(int x0, int y0, int x1, int y1, int width, const SpanFn &f);
// Rule 2, A PEN OF WIDTH 1 from a to b (LineTo, Polyline, a Polygon's outline), the end point b left out: surface_gdi.cpp.
void ThinSegment(int x0, int y0, int x1, int y1, const PixelFn &plot);

} // namespace gdi
} // namespace pb
#endif
