// pb/image_codecs.h -- the game's image decoders (glue over libpng 1.0.2 and libjpeg 6a; SB 4.5).
//   PNG:  CPngLoader (src_tu/tu104_pngloader.cpp, vtable 0x58b798): driver Load 0x4e53f0 = Init 0x4e4f80, Open 0x4e4fc0,
//         ReadInfo 0x4e5090 (png_set_bgr), Decode 0x4e50f0 (rows stored bottom-up, 4-aligned), io callback 0x4e4e80
//   JPEG: LoadJpeg 0x4b8940 (src_tu/tu080_jpegload.cpp): float IDCT, BGR output, 24-bit bottom-up DIB (0x4b8bf0)
//   BMP:  the case 1 of CDIBSurface::Decode 0x47e7b0 (CreateDIBSection + SetDIBits of the file's own header)
// All three produce a DibImage as CreateDIBSection did; Surface::Attach 0x484bf0 adopts it.
#ifndef PB_IMAGE_CODECS_H
#define PB_IMAGE_CODECS_H
#include "pb/surface.h"

#include <string>

namespace pb {

struct PngInfo {
	uint32_t width = 0, height = 0;
	int bitDepth = 0, colorType = 0, channels = 0, pixelDepth = 0, interlace = 0, numPalette = 0;
	uint32_t rowBytes = 0;
	int warnings = 0;
};

// makeDib true: `dib` gets a DIB (colour table from PLTE, a grey ramp for grey images); false: `block` gets the
// bottom-up rows with stride (rowBytes + 3) & ~3 and no table (CDIBSurface::Decode with flags 0).
bool PngLoad(const uint8_t *data, size_t size, bool makeDib, DibImage &dib, std::vector<uint8_t> &block, PngInfo &info,
	std::string *err = nullptr);

struct JpegInfo {
	uint32_t width = 0, height = 0;
	int components = 0;
	int warnings = 0;
	bool underrun = false;   // the source ran out of data (the original then read past the end of its buffer)
};
bool JpegLoad(const uint8_t *data, size_t size, DibImage &dib, JpegInfo &info, std::string *err = nullptr);

struct BmpInfo {
	int32_t width = 0, height = 0;
	int bpp = 0;
	uint32_t compression = 0;
	bool shortData = false;  // fewer pixel bytes than the header promises (zero-filled; the original read past the end)
};
bool BmpLoad(const uint8_t *data, size_t size, DibImage &dib, BmpInfo &info);

} // namespace pb
#endif
