// hd_jpeg.h -- HDP1: a JPEG writer (libjpeg 6a's own compressor, 4:4:4)
#ifndef PB_HD_JPEG_H
#define PB_HD_JPEG_H
#include "hd_image.h"
namespace pb { namespace hd {
bool JpegWrite(const Rgb8 &a, int quality, std::vector<uint8_t> &out, const Stop &stop);
} }
#endif
