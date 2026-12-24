// pb/wave.h -- SND1 (docs/PORT_SOUND.md): a whole WAV file decoded to 16-bit samples in memory. Replaces CWavFile / CAcmReader of the
// original's sound library (src_tu/tu032i_wavfile.cpp, tu032j_wavread.cpp, tu032z_acmreader.cpp). PCM 8 / 16 bit and IMA ADPCM, mono / stereo.
#ifndef PB_WAVE_H
#define PB_WAVE_H
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace audio {

struct Wave {
	int rate = 0;
	int channels = 0;              // 1 or 2
	uint32_t frames = 0;
	std::vector<int16_t> pcm;      // frames * channels, interleaved
};
using WavePtr = std::shared_ptr<const Wave>;

// false: not a WAV file this decoder knows, or damaged so far that nothing can be played (`why`). A file cut off in its data gives the
// frames that are there. Never throws on any input but for lack of memory.
bool DecodeWave(const uint8_t *data, size_t size, Wave &out, std::string *why = nullptr);
// the same from a game path (pb/os_files.h; opened for reading only); null when it cannot be read or decoded
WavePtr LoadWave(const std::string &gamePath, std::string *why = nullptr);

} // namespace audio
} // namespace pb
#endif
