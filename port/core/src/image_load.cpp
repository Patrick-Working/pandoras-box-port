// image_load.cpp -- the image loaders: CDIBSurface::Load 0x47e9c0 / LoadFile 0x47eec0 / Decode 0x47e7b0 / LoadRim
// 0x47f1f0 (src_tu/tu046_dibsurface.cpp), the signature sniffer 0x4892f0 (tu049), CPngLoader (tu104) and LoadJpeg
// (tu080). File data is read through the M1 file layer; every header field is read with the little-endian readers.
#include "pb/image_codecs.h"
#include "pb/le.h"
#include "pb/multi.h"
#include "pb/os_files.h"
#include "pb/surface.h"
#include "pb/text.h"

#include <csetjmp>
#include <cstdio>
#include <cstring>

extern "C" {
#include "png.h"
#include "jpeglib.h"
#include "jerror.h"
}

namespace pb {

// ------------------------------------------------------------------ 0x4892f0 the signature sniffer

int ImageType(const uint8_t *data, size_t size)
{
	// the table at 0x5ad6f0: {len, signature} for BMP, JPEG (the exact JFIF APP0 header), PNG; result = index + 1
	static const uint8_t kBmp[] = {0x42, 0x4d};
	static const uint8_t kJpeg[] = {0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01};
	static const uint8_t kPng[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
	struct Sig { const uint8_t *s; size_t n; } sigs[] = {{kBmp, sizeof kBmp}, {kJpeg, sizeof kJpeg}, {kPng, sizeof kPng}};
	for (int i = 0; i < 3; i++)
		if (size >= sigs[i].n && std::memcmp(data, sigs[i].s, sigs[i].n) == 0)
			return i + 1;
	return 0;
}

// ------------------------------------------------------------------ PNG (CPngLoader)

namespace {
struct PngCtx {
	const uint8_t *data;
	size_t size;
	size_t pos;
	int warnings;
	char err[160];
	uint8_t *dst;       // the row png_read_row is filling (PbPngWholeRow)
	size_t dstLen;
};
}

extern "C" {
static void PbPngRead(png_structp png, png_bytep out, png_size_t n)   // 0x4e4e60 -> CPngLoader::Read 0x4e4e80
{
	PngCtx *c = (PngCtx *)png_get_io_ptr(png);
	// PORT: the original copied n bytes from its buffer without a bound (a truncated file read past the end)
	if (n > c->size - c->pos) {
		std::memset(out, 0, n);
		png_error(png, "read past the end of the image data");
	}
	std::memcpy(out, c->data + c->pos, n);
	c->pos += n;
}

static void PbPngError(png_structp png, png_const_charp msg)
{
	PngCtx *c = (PngCtx *)png_get_error_ptr(png);
	std::snprintf(c->err, sizeof c->err, "%s", msg ? msg : "");
	png_longjmp(png, 1);   // as png_default_error: back to the setjmp of the driver 0x4e53f0
}

static void PbPngWarning(png_structp png, png_const_charp)
{
	((PngCtx *)png_get_error_ptr(png))->warnings++;
}

// PORT (libpng swap): libpng 1.0.2's png_combine_row copied every byte of the decoded row, so a 1-bit row whose width
// is not a multiple of 8 got the file's own bits after the last pixel. Current libpng keeps those bits of the
// DESTINATION's last byte instead (uninitialised memory in the game's first-row buffer). This user transform (a
// no-op on the pixels, run after png_set_bgr and before the row is combined) copies the whole row first, so the
// trailing bits are the file's again, exactly as 1.0.2 left them.
static void PbPngWholeRow(png_structp png, png_row_infop ri, png_bytep data)
{
	PngCtx *c = (PngCtx *)png_get_io_ptr(png);
	if (c->dst) std::memcpy(c->dst, data, ri->rowbytes < c->dstLen ? ri->rowbytes : c->dstLen);
}
}

// The libpng part runs between setjmp and a possible longjmp: no C++ objects with destructors live in this function.
// `rows` receives a malloc'ed block that the caller frees.
static bool PngDecodeC(PngCtx *ctx, PngInfo *info, uint8_t **rowsOut, png_colorp palOut)
{
	png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, ctx, PbPngError, PbPngWarning);   // Init 0x4e4f80
	if (!png) return false;
	png_infop pinfo = png_create_info_struct(png);
	if (!pinfo) {
		png_destroy_read_struct(&png, nullptr, nullptr);
		return false;
	}
	uint8_t *volatile rows = nullptr;
	uint8_t *volatile row = nullptr;
	// PORT (libpng swap, owner decision): current libpng hides png_struct / png_info; the fields the game read directly
	// (png_ptr->jmpbuf, ->rowbytes, ->height, info_ptr->pixel_depth, ->height) come from the accessors. With no
	// transform but png_set_bgr (which keeps the size) png_ptr->rowbytes = info rowbytes and pixel_depth = bit depth x
	// channels, as in 1.0.2. The rows are the same (docs/PORT_M3.md, emulator comparison against the exe's 1.0.2).
	if (setjmp(png_jmpbuf(png))) {
		std::free(row);
		std::free(rows);
		png_destroy_read_struct(&png, &pinfo, nullptr);
		return false;
	}
	png_set_read_fn(png, ctx, PbPngRead);                                   // Open 0x4e4fc0 (mode 2: the memory block)
	png_read_info(png, pinfo);                                              // ReadInfo 0x4e5090
	png_uint_32 w, h;
	int bd, ct, il, cm, fm;
	png_get_IHDR(png, pinfo, &w, &h, &bd, &ct, &il, &cm, &fm);
	png_set_bgr(png);
	png_set_read_user_transform_fn(png, PbPngWholeRow);
	info->width = w;
	info->height = h;
	info->bitDepth = bd;
	info->colorType = ct;
	info->interlace = il;
	info->channels = png_get_channels(png, pinfo);
	info->pixelDepth = bd * info->channels;
	info->rowBytes = png_get_rowbytes(png, pinfo);
	png_colorp pal = nullptr;
	int npal = 0;
	if (png_get_PLTE(png, pinfo, &pal, &npal) && pal) {
		info->numPalette = npal;
		for (int i = 0; i < npal && i < 256; i++) palOut[i] = pal[i];
	}
	// Decode 0x4e50f0: the first row into a separate buffer, then every row upward from the bottom of the block.
	// ORIGINAL QUIRK kept: an interlaced image is read with png_read_row only (no interlace handling); none ships.
	uint32_t rb = png_get_rowbytes(png, pinfo);
	row = (uint8_t *)std::malloc((rb + 3) & ~3u);
	if (!row) png_longjmp(png, 1);
	ctx->dst = row;
	ctx->dstLen = rb;
	png_read_row(png, row, nullptr);
	uint32_t pitch = (rb + 3) & ~3u;
	rows = (uint8_t *)std::calloc((size_t)h, pitch);
	if (!rows) png_longjmp(png, 1);
	size_t off = (size_t)(h - 1) * pitch;
	std::memcpy(rows + off, row, rb);
	std::free(row);
	row = nullptr;
	for (uint32_t i = 1; i < h; i++) {
		off -= pitch;
		ctx->dst = rows + off;
		png_read_row(png, rows + off, nullptr);
	}
	ctx->dst = nullptr;
	png_read_end(png, pinfo);
	png_destroy_read_struct(&png, &pinfo, nullptr);
	*rowsOut = rows;
	return true;
}

bool PngLoad(const uint8_t *data, size_t size, bool makeDib, DibImage &dib, std::vector<uint8_t> &block, PngInfo &info,
	std::string *err)
{
	PngCtx ctx{data, size, 0, 0, {0}, nullptr, 0};
	png_color pal[256];
	std::memset(pal, 0, sizeof pal);
	uint8_t *rows = nullptr;
	bool ok = PngDecodeC(&ctx, &info, &rows, pal);
	info.warnings = ctx.warnings;
	if (!ok) {
		if (err) *err = ctx.err;
		return false;
	}
	uint32_t pitch = (info.rowBytes + 3) & ~3u;
	std::vector<uint8_t> bits(rows, rows + (size_t)pitch * info.height);
	std::free(rows);
	if (!makeDib) {
		block = std::move(bits);
		return true;
	}
	// a bottom-up DIB of pixel_depth bits; the colour table from PLTE (num_palette entries, the rest zero as GDI's
	// table) or, for a grey image, a 256-entry grey ramp; none for true colour
	dib.width = (int32_t)info.width;
	dib.height = (int32_t)info.height;
	dib.bpp = info.pixelDepth;
	dib.bits = std::move(bits);
	dib.colors.clear();
	if (info.colorType == 3) {
		dib.colors.assign(256, 0);
		for (int j = 0; j < info.numPalette && j < 256; j++)
			dib.colors[j] = (uint32_t)pal[j].blue | (uint32_t)pal[j].green << 8 | (uint32_t)pal[j].red << 16;
	} else if (info.colorType == 0) {
		dib.colors.assign(256, 0);
		for (uint32_t j = 0; j < 256; j++) dib.colors[j] = j | j << 8 | j << 16;
	}
	return true;
}

// ------------------------------------------------------------------ JPEG (LoadJpeg 0x4b8940)

namespace {
struct JpegErr {
	jpeg_error_mgr pub;
	jmp_buf jb;
};
struct JpegSrc {                      // the game's memory source (0x4b8e30, 0x28 bytes)
	jpeg_source_mgr pub;
	const JOCTET *buf;                // +0x1c
	size_t len;                       // +0x20
	JOCTET eoi[2];
	bool underrun;
};
}

extern "C" {
static void PbJpegErrorExit(j_common_ptr ci)
{
	// PORT: jpeg_std_error's error_exit ended the process (exit(EXIT_FAILURE)); the loader fails instead
	longjmp(((JpegErr *)ci->err)->jb, 1);
}
static void PbJpegOutput(j_common_ptr) {}
static void PbJpegInitSource(j_decompress_ptr ci)   // 0x4b8e90
{
	JpegSrc *s = (JpegSrc *)ci->src;
	s->pub.next_input_byte = s->buf;
	s->pub.bytes_in_buffer = s->len;
}
static boolean PbJpegFill(j_decompress_ptr ci)      // 0x4b8eb0
{
	JpegSrc *s = (JpegSrc *)ci->src;
	if (s->pub.bytes_in_buffer == 0) {
		WARNMS(ci, JWRN_JPEG_EOF);
		// PORT: the original wrote FF D9 over the first two bytes of the CALLER's buffer and, given size 0 by
		// Decode, treated the buffer as 0x7fffffff bytes long; here the real size bounds the source and the end
		// marker comes from the source's own two bytes
		s->eoi[0] = 0xFF;
		s->eoi[1] = JPEG_EOI;
		s->pub.next_input_byte = s->eoi;
		s->pub.bytes_in_buffer = 2;
		s->underrun = true;
	}
	return TRUE;
}
static void PbJpegSkip(j_decompress_ptr ci, long n)  // 0x4b8ef0
{
	jpeg_source_mgr *s = ci->src;
	if (n > 0) {
		if (n > (long)s->bytes_in_buffer) n = (long)s->bytes_in_buffer;
		s->next_input_byte += n;
		s->bytes_in_buffer -= (size_t)n;
	}
}
static void PbJpegTerm(j_decompress_ptr) {}
}

// The libjpeg part between setjmp and longjmp: no C++ objects with destructors.
static bool JpegDecodeC(const uint8_t *data, size_t size, JpegInfo *info, uint8_t **bitsOut, uint32_t *strideOut)
{
	JpegErr jerr;
	jpeg_decompress_struct cinfo;
	JpegSrc src;
	uint8_t *volatile bits = nullptr;
	JSAMPROW *volatile rows = nullptr;
	cinfo.err = jpeg_std_error(&jerr.pub);
	jerr.pub.error_exit = PbJpegErrorExit;
	jerr.pub.output_message = PbJpegOutput;
	if (setjmp(jerr.jb)) {
		std::free(rows);
		std::free(bits);
		jpeg_destroy_decompress(&cinfo);
		return false;
	}
	jpeg_create_decompress(&cinfo);
	std::memset(&src, 0, sizeof src);                      // JpegSetMemorySource 0x4b8e30
	src.buf = data;
	src.len = size;
	src.pub.next_input_byte = data;
	src.pub.bytes_in_buffer = size;
	src.pub.init_source = PbJpegInitSource;
	src.pub.fill_input_buffer = PbJpegFill;
	src.pub.skip_input_data = PbJpegSkip;
	src.pub.resync_to_restart = jpeg_resync_to_restart;
	src.pub.term_source = PbJpegTerm;
	cinfo.src = &src.pub;
	jpeg_read_header(&cinfo, TRUE);
	cinfo.dct_method = JDCT_FLOAT;
	cinfo.out_color_space = JCS_RGB;                       // BGR order in memory: the library's RGB_RED is 2
	info->width = cinfo.image_width;
	info->height = cinfo.image_height;
	info->components = cinfo.num_components;
	// JpegCreateDibOut 0x4b8bf0: a 24-bit bottom-up DIB; the row table points at the top row first
	uint32_t stride = ((cinfo.image_width * 24 + 31) / 32) * 4;
	stride = (stride + 3) & ~3u;
	bits = (uint8_t *)std::calloc((size_t)cinfo.image_height ? cinfo.image_height : 1, stride ? stride : 4);
	rows = (JSAMPROW *)std::malloc(sizeof(JSAMPROW) * (cinfo.image_height ? cinfo.image_height : 1));
	if (!bits || !rows) ERREXIT1(&cinfo, JERR_OUT_OF_MEMORY, 0);
	for (uint32_t k = 0; k < cinfo.image_height; k++)
		rows[k] = bits + (size_t)(cinfo.image_height - 1 - k) * stride;
	jpeg_start_decompress(&cinfo);
	JSAMPROW *rp = rows;
	while (cinfo.output_scanline < cinfo.output_height) {
		JDIMENSION n = jpeg_read_scanlines(&cinfo, rp, cinfo.output_height - cinfo.output_scanline);
		rp += n;   // (the grey branch of 0x4b8940 never runs: the output space is forced to RGB)
	}
	jpeg_finish_decompress(&cinfo);
	info->warnings = (int)jerr.pub.num_warnings;
	info->underrun = src.underrun;
	jpeg_destroy_decompress(&cinfo);
	std::free(rows);
	*bitsOut = bits;
	*strideOut = stride;
	return true;
}

bool JpegLoad(const uint8_t *data, size_t size, DibImage &dib, JpegInfo &info, std::string *err)
{
	uint8_t *bits = nullptr;
	uint32_t stride = 0;
	if (!JpegDecodeC(data, size, &info, &bits, &stride)) {
		if (err) *err = "libjpeg error";
		return false;
	}
	dib.width = (int32_t)info.width;
	dib.height = (int32_t)info.height;
	dib.bpp = 24;
	dib.bits.assign(bits, bits + (size_t)stride * info.height);
	dib.colors.clear();
	std::free(bits);
	return true;
}

// ------------------------------------------------------------------ BMP (Decode 0x47e7b0 case 1)

bool BmpLoad(const uint8_t *data, size_t size, DibImage &dib, BmpInfo &info)
{
	if (size < 14 + 40 || LeU16(data) != 0x4d42) return false;
	uint32_t offBits = LeU32(data + 10);
	const uint8_t *bi = data + 14;
	uint32_t biSize = LeU32(bi);
	int32_t w = LeI32(bi + 4), h = LeI32(bi + 8);
	int bpp = LeU16(bi + 14);
	uint32_t comp = LeU32(bi + 16);
	uint32_t clrUsed = LeU32(bi + 32);
	info.width = w;
	info.height = h;
	info.bpp = bpp;
	info.compression = comp;
	// CreateDIBSection accepts BITMAPINFOHEADER (or later) headers with uncompressed rows; anything else failed there
	if (biSize < 40 || w <= 0 || h == 0 || comp != 0) return false;
	if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return false;
	uint32_t ah = (uint32_t)(h < 0 ? -h : h);
	uint32_t stride = ((uint32_t)w * bpp + 31) / 32 * 4;
	dib.width = w;
	dib.height = h;
	dib.bpp = bpp;
	dib.colors.clear();
	if (bpp <= 8) {
		uint32_t n = clrUsed ? clrUsed : (1u << bpp);
		dib.colors.assign(256, 0);
		const uint8_t *tab = bi + biSize;
		for (uint32_t i = 0; i < n && i < 256 && (size_t)(tab + 4 * i + 4 - data) <= size; i++)
			dib.colors[i] = LeU32(tab + 4 * i) & 0xffffff;
	}
	// SetDIBits(hdc, hbm, 0, biHeight, data + bfOffBits, bi): the rows in their stored order
	dib.bits.assign((size_t)stride * ah, 0);
	size_t want = (size_t)stride * ah;
	size_t have = offBits < size ? size - offBits : 0;
	if (have < want) info.shortData = true;   // PORT: zero-filled (the original read past the end of the buffer)
	if (have) std::memcpy(dib.bits.data(), data + offBits, have < want ? have : want);
	return true;
}

// ------------------------------------------------------------------ CDIBSurface loaders

bool Surface::Decode(const uint8_t *data, size_t size, int flags)   // 0x47e7b0
{
	DibImage dib;
	switch (ImageType(data, size)) {
	case 3: {
		PngInfo info;
		std::vector<uint8_t> block;
		if ((char)flags != 0) {
			if (!PngLoad(data, size, true, dib, block, info))
				return Attach(DibImage());
			return Attach(std::move(dib));
		}
		// flags 0: the bottom-up row block is adopted as it is, without a colour table or palette object.
		// ORIGINAL QUIRK kept: the result is true even when the PNG could not be decoded (the surface has no pixels).
		PngLoad(data, size, false, dib, block, info);
		int pitch = -(int)((info.rowBytes + 3) & ~3u);
		AdoptBlock((int)info.width, (int)info.height, info.pixelDepth, pitch, std::move(block));
		return true;
	}
	case 2: {
		JpegInfo info;
		if (!JpegLoad(data, size, dib, info))
			return Attach(DibImage());
		return Attach(std::move(dib));
	}
	case 1: {
		BmpInfo info;
		if (!BmpLoad(data, size, dib, info))
			return Attach(DibImage());
		return Attach(std::move(dib));
	}
	}
	return Attach(DibImage());   // type 0: Attach(NULL) = Destroy, false
}

bool Surface::LoadRim(File &f)   // 0x47f1f0
{
	uint8_t hdr[16];
	SurfaceData &d = *m_d;
	for (int i = 0; i < 4; i++) {
		if (!f.Read(hdr + 4 * i, 4)) return false;
		int32_t v = LeI32(hdr + 4 * i);
		switch (i) {
		case 0: d.width = v; break;
		case 1: d.height = v; break;
		case 2: d.depth = v; break;
		case 3: d.pitch = v; break;
		}
	}
	int64_t n = (int64_t)d.pitch * d.height;
	if (n < 0) n = -n;
	// PORT: an absurd header made operator new fail in the original; refused here before allocating
	if (n > (int64_t)0x40000000) return false;
	std::vector<uint8_t> block((size_t)n);
	if (!f.Read(block.data(), (uint32_t)n)) return false;
	d.store = std::move(block);
	d.SetRow0();
	return true;
}

static std::string Base(const std::string &name, std::string &extUpper)
{
	size_t dot = name.rfind('.');
	// CStr::ReverseFind = -1 without a dot: Right(len) is the whole name, Left(-1) is empty
	if (dot == std::string::npos) {
		extUpper = UpperCp1252(name);
		return std::string();
	}
	extUpper = UpperCp1252(name.substr(dot + 1));
	return name.substr(0, dot);
}

bool Surface::Load(const std::string &name, Directory *hDir, int, int, int flags)   // 0x47e9c0
{
	std::string ext;
	std::string base = Base(name, ext);
	MultiFile f;
	bool isRim = false;
	if (!f.Open(name, hDir, false)) {
		static const char *kExt[] = {".rim", ".png", ".jpg", ".bmp"};
		int i = 0;
		for (; i < 4; i++)
			if (f.Open(base + kExt[i], hDir, false)) break;
		if (i == 4) return false;
		isRim = (i == 0);
	}
	Destroy();
	if (isRim || ext == "RIM")
		return LoadRim(f);
	uint32_t n = f.Size();
	std::vector<uint8_t> buf(n);
	if (!f.Read(buf.data(), n))
		return false;
	if (!Decode(buf.data(), buf.size(), flags))
		return false;
	f.Close();
	return true;
}

static bool ReadWholeFile(const std::string &path, std::vector<uint8_t> &out)
{
	os::OsFile f;
	if (!f.Open(path, os::OpenMode::ReadOnly)) return false;
	int64_t size = f.Seek(0, 2);
	if (size < 0 || f.Seek(0, 0) < 0) return false;
	out.resize((size_t)size);
	return f.Read(out.data(), out.size()) == out.size();
}

// LoadFile's three readers by type (LoadImageA for a .bmp, LoadJpeg with flag 0x10, CPngLoader mode 1 with flags 1)
static bool LoadFileByType(const std::string &path, int type, DibImage &dib)
{
	std::vector<uint8_t> data;
	if (!ReadWholeFile(path, data)) return false;
	if (type == 1) {
		JpegInfo info;
		return JpegLoad(data.data(), data.size(), dib, info);
	}
	if (type == 2) {
		PngInfo info;
		std::vector<uint8_t> block;
		return PngLoad(data.data(), data.size(), true, dib, block, info);
	}
	// PORT: LoadImageA(LR_LOADFROMFILE | LR_CREATEDIBSECTION) with cx = cy = 0 (every caller): the file's own DIB.
	// A requested size other than 0 made LoadImageA stretch; not reproduced.
	BmpInfo info;
	return BmpLoad(data.data(), data.size(), dib, info);
}

bool Surface::LoadFile(const std::string &name, const std::string &dir, int, int)   // 0x47eec0
{
	std::string e4 = name.size() >= 4 ? LowerCp1252(name.substr(name.size() - 4)) : LowerCp1252(name);
	std::string e5 = name.size() >= 5 ? LowerCp1252(name.substr(name.size() - 5)) : LowerCp1252(name);
	int type = 0;
	if (e4 == ".jpg" || e5 == ".jpeg" || e5 == ".jfif") type = 1;
	else if (e4 == ".png") type = 2;
	DibImage dib;
	if (!LoadFileByType(name, type, dib)) {
		dib = DibImage();
		if (!LoadFileByType(dir + "\\" + name, type, dib))
			return false;
	}
	return Attach(std::move(dib));
}

} // namespace pb
