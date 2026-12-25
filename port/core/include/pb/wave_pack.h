// pb/wave_pack.h -- OGG1 (docs/PORT_AUDIO_SPACE.md): the sound files of the port's OWN unpacked copy of the disc, made smaller on the player's device: the
// samples as Ogg Vorbis under the SAME name (X.WAV then begins with "OggS"; DecodeWave of pb/wave.h knows both). Never the player's own disc or DATA folder.
#ifndef PB_WAVE_PACK_H
#define PB_WAVE_PACK_H
#include "pb/wave.h"
#include <atomic>
#include <filesystem>
#include <functional>

namespace pb {
namespace audio {

constexpr float kPackQuality = 0.5f;                 // Vorbis' own scale, -0.1 to 1
constexpr uint64_t kPackLeast = 64 << 10;            // bytes; a smaller file (a click) stays as it is

// W as an Ogg Vorbis file. STOP (may be null): true = given up. False: it could not be made
bool EncodeOgg(const Wave &w, std::vector<uint8_t> &out, const std::atomic<bool> *stop = nullptr);
// is B the same sound as A: as long, the same rate and channels, and close enough
bool SameSound(const Wave &a, const Wave &b);

enum class Pack { Done, Kept, Failed, Stopped };     // Kept: small, packed already, or not worth it. Whatever the answer: FILE is whole, the old or the new one
struct PackHooks { std::function<void(std::vector<uint8_t> &)> damage; bool blind = false; };   // (tests) changes what was packed; BLIND: not looked at again
Pack PackWaveFile(const std::filesystem::path &file, const std::atomic<bool> *stop = nullptr, const PackHooks *hooks = nullptr);

struct PackCount { int done = 0, kept = 0, failed = 0; uint64_t before = 0, after = 0; };
// every *.WAV below FOLDER, the largest first; a file that is in use is left for the next time
PackCount PackFolder(const std::filesystem::path &folder, const std::atomic<bool> &stop);

} // namespace audio
} // namespace pb
#endif
