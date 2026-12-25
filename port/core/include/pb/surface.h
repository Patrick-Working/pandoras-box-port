// pb/surface.h -- the game's pixel surface: Surface = CDIBSurface (src_tu/tu046_dibsurface.cpp TU 46, tu047_dibblit.cpp
// TU 47; docs/understanding/SURFACES_AND_BLITTERS.md = SB, SPRITES_AND_REGIONS.md = SR).
//
// A Surface is a handle; copies share the pixels (the original's reference-counted CDIBSurfaceData, copy constructor
// 0x47d7a0 and operator= 0x47d7c0 alias, MakeUnique 0x47d8d0 detaches). The data block holds:
//   width, height, depth (1, 4, 8, 16, 24; 32 only through loaders), pitch (bytes per row, multiple of 4, NEGATIVE =
//   rows stored bottom-up), row0 = the top row (`pRow0 + y * pitch` is row y for either sign), the DIB colour table for
//   depths <= 8, and an optional 1-bit mask surface (bit 1 = transparent).
// 16-bit pixels are X1R5G5B5 (R5 << 10 | G5 << 5 | B5, bit 15 zero; SB 3.1). 24-bit pixels are stored B, G, R.
// Colours given by callers are Win32 COLORREFs 0x00BBGGRR.
//
// PORT: no GDI. The original kept its pixels either in a heap block or in a DIB section selected into pooled memory
// DCs; the pool, HBITMAP, GdiFlush and the DC lock are not needed (SB 2, 5). Operations that the original performed
// through GDI (BitBlt with raster operations or between different depths, FillRect, PatBlt) are done by the software
// GDI of pb/surface_gdi.h, whose rules were measured against the system GDI (tests/m2_emu.py, group "gdi").
// Every member names the address of the original function; deviations are marked "PORT:".
#ifndef PB_SURFACE_H
#define PB_SURFACE_H
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pb {

class Directory;
class File;

using ColorRef = uint32_t;   // Win32 COLORREF: 0x00BBGGRR
constexpr ColorRef Rgb(uint32_t r, uint32_t g, uint32_t b) { return (r & 0xff) | (g & 0xff) << 8 | (b & 0xff) << 16; }
constexpr uint32_t RedOf(ColorRef c) { return c & 0xff; }
constexpr uint32_t GreenOf(ColorRef c) { return (c >> 8) & 0xff; }
constexpr uint32_t BlueOf(ColorRef c) { return (c >> 16) & 0xff; }

struct Rect {                // Win32 RECT
	int32_t left = 0, top = 0, right = 0, bottom = 0;
};

// Win32 raster operation codes the game passes (only the high byte, the ROP3 truth table, is used here).
enum : uint32_t {
	kRopSrcCopy = 0x00CC0020, kRopSrcPaint = 0x00EE0086, kRopSrcAnd = 0x008800C6, kRopSrcInvert = 0x00660046,
	kRopSrcErase = 0x00440328, kRopNotSrcCopy = 0x00330008, kRopDstInvert = 0x00550009, kRopPatCopy = 0x00F00021,
	kRopPatAnd = 0x00A000C9, kRopBlackness = 0x00000042, kRopWhiteness = 0x00FF0062,
};

// A DIB as the original's loaders produced it (CreateDIBSection + GetObject; adopted by Surface::Attach 0x484bf0).
struct DibImage {
	int32_t width = 0;
	int32_t height = 0;             // > 0: rows stored bottom-up (the first row in `bits` is the bottom row)
	int32_t bpp = 0;
	std::vector<uint8_t> bits;      // rows of ((width * bpp + 31) / 32) * 4 bytes
	std::vector<uint32_t> colors;   // colour table (RGBQUAD as B | G << 8 | R << 16), 1 << bpp entries for bpp <= 8
};

class Surface;
struct TextNotes;                           // PORT (TXT1, pb/text_notes.h): the texts that were drawn into it; the WIDE view only

// CDIBSurfaceData (0x38 bytes). PORT: the GDI fields (+0x04 hdc, +0x08 nDCLock, +0x0c bPooledDC, +0x10 hOldBitmap,
// +0x14 hBitmap) are not needed; the palette object (+0x30 CGfxHPalette) is the colour table below (it mirrors the
// DIB colour table in every path of the original).
struct SurfaceData {
	std::unique_ptr<Surface> mask;          // +0x00 pSurface: the 1-bit mask surface (bit 1 = transparent)
	std::vector<uint8_t> store;             // +0x18 pBits: the pixel block (empty = no pixels)
	uint8_t *row0 = nullptr;                // +0x1c the top row
	int32_t width = 0;                      // +0x20
	int32_t height = 0;                     // +0x24 always positive
	int32_t depth = 0;                      // +0x28
	int32_t pitch = 0;                      // +0x2c negative = bottom-up
	std::array<uint32_t, 256> colors{};     // DIB colour table (B | G << 8 | R << 16) for depths 1, 4, 8
	bool hasPalette = false;                // +0x30 / +0x34 a palette object exists (depths 4 and 8; set by ProbePalette)
	bool hasMask = false;                   // +0x35 "bLocked" in the matched sources: the mask surface is in use
	// The pixels were adopted from a DIB section (Attach 0x484bf0: PNG, JPEG, BMP) rather than kept in a heap block
	// (Create, LoadRim, PNG with flags 0). It decides how GDI sees the rows: GetHBitmap 0x481e90 turns a heap block
	// into a TOP-DOWN DIB section by copying the block as it is, so for a heap block with a negative pitch (the 8-bit
	// RIMs) GDI's row y is the block's y-th row from the start, i.e. the picture upside down. Software routines use
	// row0 + y * pitch and are not affected. ORIGINAL BEHAVIOUR kept (checked in tests/m2_emu.py).
	bool dib = false;
	std::shared_ptr<TextNotes> notes;       // PORT (TXT1): null in ORIGINAL and where no text lies
	void SetRow0() { row0 = store.empty() ? nullptr : pitch < 0 ? store.data() - (int64_t)(height - 1) * pitch : store.data(); }
	uint8_t *GdiRow(int y) { return (!dib && pitch < 0) ? store.data() + (int64_t)y * -pitch : row0 + (int64_t)y * pitch; }
};

class Surface {
public:
	Surface();                                                  // 0x47db90
	Surface(int w, int h, int depth);                           // 0x47dd20 (throws std::runtime_error when Create fails)
	Surface(const Surface &) = default;                         // 0x47d7a0 (shares the pixels)
	Surface &operator=(const Surface &) = default;              // 0x47d7c0 (shares the pixels)
	~Surface() = default;                                       // 0x47d6a0

	// ---- lifetime (TU 46)
	bool MakeUnique();                                          // 0x47d8d0 copy on write
	bool Create(int w, int h, int depth);                       // 0x47df70 zeroed pixels; same size and depth: cleared
	void Destroy();                                             // 0x47e1e0 frees pixels, palette and mask
	bool Attach(DibImage &&dib);                                // 0x484bf0 adopt a DIB (loaders)
	bool AdoptBlock(int w, int h, int depth, int pitch, std::vector<uint8_t> &&block);   // the heap-block adoption of LoadRim / PNG
	bool Shared() const { return m_d.use_count() > 1; }

	// ---- access (inline in the original: Lock 0x40c640 = GdiFlush + pRow0, PixOff 0x40c670)
	SurfaceData &Data() const { return *m_d; }
	std::shared_ptr<const SurfaceData> Hold() const { return m_d; }          // PORT (LST2): as long as it is held no other picture can have its place in memory
	bool HasPixels() const { return !m_d->store.empty(); }
	uint8_t *Lock() const { return m_d->row0; }
	int Width() const { return m_d->width; }
	int Height() const { return m_d->height; }
	int Depth() const { return m_d->depth; }
	int Pitch() const { return m_d->pitch; }
	bool HasMask() const { return m_d->hasMask; }               // "IsLocked" of the matched sources
	Surface *Mask() const { return m_d->mask.get(); }
	uint8_t *PixelAddr(int x, int y);                           // 0x47dca0 (ORIGINAL BUG kept: depth / 8 bytes per pixel)
	uint32_t RawPixel(uint32_t x, int y) const;                 // the inline CDIBG::GetPixel of the sources (raw value)

	// ---- colour table (depths 1, 4, 8)
	bool ProbePalette();                                        // 0x47e620
	bool SetPaletteEntries(unsigned first, unsigned count, const uint32_t *rgbq);   // 0x484b80 (+ SetColorTable 0x47e530)
	bool SetGrayPalette();                                      // 0x47e480
	bool SetColorRamps();                                       // the CGfxHPalette::ApplyColorRamps step of SetBitDepth 0x481b30

	// ---- loaders (TU 46; formats SB 3, PORT_REQUIREMENTS 3)
	// Load: the named image through the mount table, else <base>.rim, .png, .jpg, .bmp in that order. `flags` != 0 makes a
	// PNG a DIB with its colour table (the normal case); 0 adopts the bottom-up row block without a table.
	bool Load(const std::string &name, Directory *dir, int a = 0, int b = 0, int flags = 1);   // 0x47e9c0
	bool LoadFile(const std::string &name, const std::string &dir, int cx = 0, int cy = 0);   // 0x47eec0 (by path)
	bool Decode(const uint8_t *data, size_t size, int flags);   // 0x47e7b0 an in-memory BMP / JPEG / PNG
	bool LoadRim(File &f);                                      // 0x47f1f0

	// ---- pixels and fills
	ColorRef GetPixel(uint32_t x, int y) const;                  // 0x47f7f0 as a COLORREF
	void SetPixel(uint32_t x, int y, ColorRef c);               // 0x47fa10 from a COLORREF
	void Clear(ColorRef c);                                     // 0x47fcb0
	bool FillRect(const Rect *r, ColorRef c);                   // 0x47e390
	bool HatchFill(const Rect *r, int style, ColorRef c);       // 0x47e3f0 (ORIGINAL BUG kept: right/bottom used as width/height)
	bool Bevel(const Rect *rc, bool raised);                    // 0x4847a0
	int FloodFill(int x, int y, ColorRef c);                    // 0x481280 (24 bit: FloodFill24)
	int FloodFill24(uint32_t x, int y, uint32_t colour);        // 0x485580

	// ---- blits (TU 46)
	bool BitBlt(int x, int y, int cx, int cy, Surface *src, int xs, int ys, uint32_t rop);   // 0x47cfc0
	bool CopySameDepth(int x, int y, int cx, int cy, Surface *src, int xs, int ys);         // 0x4824e0
	bool MaskCopySameDepth(int x, int y, int cx, int cy, Surface *src, int xs, int ys);     // 0x482830
	bool MaskBltGdi(int x, int y, int cx, int cy, Surface *src, int xs, int ys);            // 0x47fd20
	bool RotBlt(int l, int t, int r, int b, Surface *src, int xs, int ys, int angle);       // 0x47fe00
	bool TransBlt(int l, int t, int r, int b, Surface *src, int xs, int ys, ColorRef key);  // 0x480110

	// ---- masks
	bool BuildMask(ColorRef key);                               // 0x480670
	bool CreateMaskSurface();                                   // 0x480850 ("CreateLocked")
	bool LoadMask(const std::string &name, Directory *dir, int a = 0, int b = 0);          // 0x480b50
	bool LoadMaskFile(const std::string &name, const std::string &dir, int a = 0, int b = 0);   // 0x480e50
	bool DropMask();                                            // 0x481150
	bool Mask1(ColorRef key);                                   // 0x484d40
	bool Mask4(ColorRef key);                                   // 0x484f20
	bool Mask8(ColorRef key);                                   // 0x485120
	bool Mask16(ColorRef key);                                  // 0x4852e0
	bool Mask24(ColorRef key);                                  // 0x485440

	// ---- depth conversions
	bool SetBitDepth(int bits);                                 // 0x481b30
	bool Convert24to16();                                       // 0x4860c0 (dithered)
	bool ConvertToGray();                                       // 0x4863d0

	// ---- colour operations (TU 47; dispatchers TU 46). `mask` 0 = the source's own mask if it has one.
	bool AlphaBlend(int x, int y, int w, int h, Surface *src, Surface *alpha, int sx, int sy, int ax, int ay);   // 0x4816e0
	bool AddColor(int x, int y, int w, int h, Surface *src, int sx, int sy, ColorRef rgb, uint8_t addR, uint8_t addG,
		uint8_t addB, Surface *mask);                           // 0x481780
	bool Grey(int x, int y, int w, int h, Surface *src, int sx, int sy, Surface *mask);   // 0x481820
	bool Tint(int x, int y, int w, int h, Surface *src, int sx, int sy, float r, float g, float b, Surface *mask);   // 0x4818a0
	bool Blend16(uint32_t x, int y, int w, int h, Surface *src, Surface *alpha, uint32_t sx, int sy, uint32_t ax, int ay);   // 0x485a20
	bool Blend24(uint32_t x, uint32_t y, int w, int h, Surface *src, Surface *alpha, uint32_t sx, uint32_t sy, uint32_t ax,
		uint32_t ay);                                           // 0x485d90
	bool Add16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, ColorRef rgb, uint8_t addR, uint8_t addG,
		uint8_t addB, Surface *mask);                           // 0x486640
	bool Shift24(uint32_t x, uint32_t y, int w, int h, Surface *src, uint32_t sx, uint32_t sy, ColorRef rgb, uint8_t addR,
		uint8_t addG, uint8_t addB, Surface *mask);             // 0x486b40
	bool Grey16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, Surface *mask);   // 0x486f90
	bool Tone24(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, Surface *mask);   // 0x487620
	bool Tint16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, float r, float g, float b, Surface *mask);   // 0x487b00
	bool Tint24(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, float r, float g, float b, Surface *mask);   // 0x487fe0

private:
	std::shared_ptr<SurfaceData> m_d;
	bool CopyMaskFrom(const Surface &from);                     // the mask hand-over of SetBitDepth / Convert24to16 / ConvertToGray
};

// ---- free functions of TU 46 / 49
bool ClipSpan(int len, int spos, int slen, int dpos, int dlen, int *sout, int *dout, int *nout);   // 0x482290
// 0x481a50 BltToDC: a surface onto a "DC" (here a surface and an optional clip rectangle): masked = SRCAND mask then
// SRCPAINT colour, else SRCCOPY, always through GDI
bool BltToSurface(Surface &dst, int x, int y, int w, int h, Surface *src, int sx, int sy, const Rect *clip = nullptr);
bool BltMaskedXor(Surface &dst, int x, int y, int w, int h, Surface *s1, Surface *s2, int sx1, int sy1, int sx2, int sy2);   // 0x481990
// 0x4892f0 mode 2 (a memory block): 1 BMP, 2 JPEG (exact JFIF header), 3 PNG, 0 other.
// PORT: `size` bounds the comparison (the original compared 12 bytes whatever the block size).
int ImageType(const uint8_t *data, size_t size);

} // namespace pb
#endif
