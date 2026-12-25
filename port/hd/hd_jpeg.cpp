// hd_jpeg.cpp -- HDP1 (hd_jpeg.h)
#include "hd_jpeg.h"

#include <csetjmp>
#include <cstdio>
#define JPEG_INTERNAL_OPTIONS                                    // (for RGB_RED ...)
extern "C" {
#include "jpeglib.h"
#include "jerror.h"
}

namespace pb {
namespace hd {
namespace {
struct Out { jpeg_destination_mgr m; std::vector<uint8_t> *v; uint8_t buf[16384]; };
struct Err { jpeg_error_mgr m; std::jmp_buf back; };
void Start(j_compress_ptr c) { Out *o = (Out *)c->dest; o->m.next_output_byte = o->buf; o->m.free_in_buffer = sizeof o->buf; }
boolean More(j_compress_ptr c) { Out *o = (Out *)c->dest; o->v->insert(o->v->end(), o->buf, o->buf + sizeof o->buf); Start(c); return TRUE; }
void End(j_compress_ptr c) { Out *o = (Out *)c->dest; o->v->insert(o->v->end(), o->buf, o->buf + (sizeof o->buf - o->m.free_in_buffer)); }
void Fail(j_common_ptr c) { std::longjmp(((Err *)c->err)->back, 1); }
void Quiet(j_common_ptr) {}

// everything that may jump out; it owns nothing
bool Work(jpeg_compress_struct &c, Err &e, Out &o, const Rgb8 &a, int quality, uint8_t *row, const Stop &stop)
{
	if (setjmp(e.back)) { jpeg_destroy_compress(&c); return false; }
	jpeg_create_compress(&c);
	c.dest = &o.m;
	c.image_width = (JDIMENSION)a.w;
	c.image_height = (JDIMENSION)a.h;
	c.input_components = 3;
	c.in_color_space = JCS_RGB;                                  // (this library's order is B G R: jmorecfg.h, the game's)
	jpeg_set_defaults(&c);
	jpeg_set_quality(&c, quality, TRUE);
	c.dct_method = JDCT_FLOAT;                                   // (the only one the game's configuration has)
	for (int i = 0; i < 3; i++) c.comp_info[i].h_samp_factor = c.comp_info[i].v_samp_factor = 1;
	jpeg_start_compress(&c, TRUE);
	while (c.next_scanline < c.image_height) {
		if (!(c.next_scanline & 127)) {
			if (stop.seen) stop.seen();
			if (stop.now) { jpeg_destroy_compress(&c); return false; }
		}
		const uint8_t *s = a.At(0, (int)c.next_scanline);
		for (size_t x = 0; x < (size_t)a.w * 3; x += 3) { row[x + RGB_RED] = s[x]; row[x + RGB_GREEN] = s[x + 1]; row[x + RGB_BLUE] = s[x + 2]; }
		JSAMPROW r = row;
		jpeg_write_scanlines(&c, &r, 1);
	}
	jpeg_finish_compress(&c);
	jpeg_destroy_compress(&c);
	return true;
}
} // namespace

bool JpegWrite(const Rgb8 &a, int quality, std::vector<uint8_t> &out, const Stop &stop)
{
	jpeg_compress_struct c{};
	Err e;
	Out o;
	std::vector<uint8_t> row((size_t)a.w * 3);
	out.clear();
	c.err = jpeg_std_error(&e.m);
	e.m.error_exit = Fail;
	e.m.output_message = Quiet;
	o.m.init_destination = Start;
	o.m.empty_output_buffer = More;
	o.m.term_destination = End;
	o.v = &out;
	const bool ok = Work(c, e, o, a, quality, row.data(), stop);
	Check(stop);
	return ok;
}

} // namespace hd
} // namespace pb
