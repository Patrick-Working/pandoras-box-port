// sdl_audio.cpp -- SND1 (pb/sdl_audio.h, docs/PORT_SOUND.md)
#include "pb/sdl_audio.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace pbsdl {

namespace {
// the device's buffer, in its own frames: about 11 ms at 48000 Hz. SDL keeps two of them at most in front of the listener
const char *const kBufferFrames = "512";
const uint64_t kMaxSkipMs = 60000;   // time without a device that is caught up with (the effects are long over then)
} // namespace

AudioDevice::AudioDevice(pb::SoundModule &m) : m_module(m), m_silentSince(SDL_GetTicks()) { SDL_AddEventWatch(Watch, this); }

AudioDevice::~AudioDevice()
{
	SDL_RemoveEventWatch(Watch, this);
	Close();
	if (m_system) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool AudioDevice::Open()
{
	if (m_stream) return true;
	if (!m_system) {
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, kBufferFrames);
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
		m_system = SDL_InitSubSystem(SDL_INIT_AUDIO);
		if (!m_system) return false;
	}
	// what was started without a device has gone on in silence
	uint64_t ms = std::min(SDL_GetTicks() - m_silentSince, kMaxSkipMs);
	m_module.Skip((int64_t)(ms * pb::audio::kRate / 1000));
	m_silentSince = SDL_GetTicks();
	SDL_AudioSpec want = {SDL_AUDIO_S16, 2, pb::audio::kRate};
	// the DEFAULT device: when the player plugs another one in, SDL moves the stream there by itself
	m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, Feed, this);
	if (!m_stream) return false;
	m_device = SDL_GetAudioStreamDevice(m_stream);
	SDL_ResumeAudioStreamDevice(m_stream);
	return true;
}

void AudioDevice::Close()
{
	if (!m_stream) return;
	SDL_DestroyAudioStream(m_stream);   // closes the device too; Feed is not running any more when this returns
	m_stream = nullptr;
	m_device = 0;
	m_silentSince = SDL_GetTicks();
}

void AudioDevice::Check()
{
	uint32_t lost = m_lost.exchange(0);
	if (lost && lost == m_device) {   // (SDL has given it up for good)
		Close();
		m_again = true;
	}
	if (m_again.exchange(false) && !m_stream) Open();
}

bool AudioDevice::Watch(void *self, SDL_Event *e)   // any thread: only notes it
{
	AudioDevice *d = static_cast<AudioDevice *>(self);
	if (e->type == SDL_EVENT_AUDIO_DEVICE_ADDED && !e->adevice.recording) d->m_again = true;
	if (e->type == SDL_EVENT_AUDIO_DEVICE_REMOVED && !e->adevice.recording) d->m_lost = e->adevice.which;
	return true;
}

void AudioDevice::Feed(void *self, SDL_AudioStream *stream, int additional, int)
{
	AudioDevice *d = static_cast<AudioDevice *>(self);
	for (int left = (additional + 3) / 4; left > 0;) {
		int n = std::min(left, 2048);
		d->m_buf.resize((size_t)n * 2);
		d->m_module.Render(d->m_buf.data(), n);
		SDL_PutAudioStreamData(stream, d->m_buf.data(), n * 4);
		d->m_rendered += (uint64_t)n;
		left -= n;
	}
}

int AudioDevice::BufferFrames(int *rate) const
{
	SDL_AudioSpec s;
	int frames = 0;
	if (!m_stream || !SDL_GetAudioDeviceFormat(m_device, &s, &frames)) return 0;
	if (rate) *rate = s.freq;
	return frames;
}

} // namespace pbsdl
