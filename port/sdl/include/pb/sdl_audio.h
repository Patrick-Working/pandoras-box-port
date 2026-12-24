// pb/sdl_audio.h -- SND1 (docs/PORT_SOUND.md): the sound device. SDL's audio thread asks for samples, pb::SoundModule makes them; nothing else is
// shared between the threads (sound_module.h says which lock is whose). Without a device the game runs silent, and Check() opens one that appears.
#ifndef PB_SDL_AUDIO_H
#define PB_SDL_AUDIO_H
#include "pb/sound_module.h"

#include <atomic>
#include <cstdint>
#include <vector>

struct SDL_AudioStream;
union SDL_Event;

namespace pbsdl {

class AudioDevice {
public:
	explicit AudioDevice(pb::SoundModule &m);
	~AudioDevice();
	AudioDevice(const AudioDevice &) = delete;
	AudioDevice &operator=(const AudioDevice &) = delete;

	bool Open();                 // the system's default device; false: none (no error for the player)
	void Close();
	bool IsOpen() const { return m_stream != nullptr; }
	void Check();                // the game's thread, once per idle pass: opens the device again after a loss or when the first one appears
	int BufferFrames(int *rate = nullptr) const;   // the device's own buffer
	uint64_t Rendered() const { return m_rendered; }   // frames asked for so far
	uint32_t Id() const { return m_device; }           // SDL's number of the open device

private:
	static void Feed(void *self, SDL_AudioStream *stream, int additional, int total);
	static bool Watch(void *self, SDL_Event *e);
	pb::SoundModule &m_module;
	SDL_AudioStream *m_stream = nullptr;
	uint32_t m_device = 0;
	uint64_t m_silentSince;      // SDL_GetTicks
	bool m_system = false;       // SDL's audio system is started
	std::atomic<bool> m_again{false};
	std::atomic<uint32_t> m_lost{0};
	std::atomic<uint64_t> m_rendered{0};
	std::vector<int16_t> m_buf;  // (the audio thread's)
};

} // namespace pbsdl
#endif
