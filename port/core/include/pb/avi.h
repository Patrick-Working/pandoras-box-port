// pb/avi.h -- VID1 (docs/PORT_VIDEO.md): reads the game's movies (AVI files). The original gave the path to DirectShow (Movie::Play 0x42e260,
// src_tu/tu019_video.cpp), whose AVI splitter did this. No decoding here: the picture's bytes go to a MovieDecoder (pb/movie.h).
#ifndef PB_AVI_H
#define PB_AVI_H
#include "pb/wave.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pb {

struct AviFile {
	struct Span { uint32_t at, size; };   // in `bytes`; size 0: a frame without data (the last picture stays)
	std::vector<uint8_t> bytes;
	int width = 0, height = 0;
	uint32_t fourcc = 0;                  // the picture's codec, first letter lowest
	uint32_t rate = 0, scale = 0;         // rate / scale pictures per second
	std::vector<Span> frames;             // of the first picture stream, in the file's order
	audio::WavePtr sound;                 // the first sound stream, whole (PCM); null: none, or a format not known
};

// false: not a movie, or damaged so far that no picture is left (`why`). A file that is cut off gives what is there. Any bytes are safe: every
// length in the file is checked against the file.
bool ParseAvi(std::vector<uint8_t> bytes, AviFile &out, std::string *why = nullptr);

} // namespace pb
#endif
