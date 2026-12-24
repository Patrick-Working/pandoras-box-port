// pb/sound_module.h -- SND1 (docs/PORT_SOUND.md): the sound of the game behind pb/media.h's SoundSink: the table of effects (0x43c2f0 .. 0x43c7b0) and
// the music graph, on one Mixer. No SDL and no thread of its own: whoever owns the device calls Render() from its thread; a test calls it as
// its clock says.
//
// Threads. The game's calls (SoundSink) hold m_game for their whole length, also while a file is read. Render() never waits for that lock: it asks
// for it (try_lock) where a fade step, a start or an end is due, and when the game holds it, it mixes on and does the step a little later. The mixer
// has its own lock, held for arithmetic only. Order: m_game, then the mixer's.
#ifndef PB_SOUND_MODULE_H
#define PB_SOUND_MODULE_H
#include "pb/media.h"
#include "pb/music_graph.h"

#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace pb {

class SoundModule : public SoundSink {
public:
	explicit SoundModule(uint32_t seed = 1);

	// Music_Init 0x43bb70: `folder` holds "music\Pandora.htm" and ends with a backslash. False: no music (the effects work)
	bool StartMusic(const std::string &folder, std::string *why = nullptr);
	bool HasMusic() const { return m_hasMusic; }
	// how Finish() lets time pass: sleeps that many ms; false = no device plays, do not wait
	void SetWait(std::function<bool(uint32_t ms)> wait) { m_wait = std::move(wait); }

	// SoundSink (the game's thread)
	bool Load(int id, const std::string &path) override;
	void Free(int id) override;
	void Play(int id) override;
	void Stop(int id) override;
	bool IsPlaying(int id) override;
	void Finish(int id, uint32_t maxMs) override;
	void SetLocation(int id) override;
	void SetProperty(uint32_t setter, int value) override;
	void SetStory(int piece, int story) override;
	void SetMusicOn(bool on) override;
	void SetEffectsOn(bool on) override;
	void Pause(bool on) override;

	// the device's thread: the next `frames` of 22050 Hz, 16 bit, stereo, interleaved
	void Render(int16_t *out, int frames);
	// time that passed without a device: rendered and thrown away
	void Skip(int64_t frames);

	audio::Mixer &Mix() { return m_mixer; }                                  // (tests)
	bool SetInput(const std::string &name, const audio::GraphValue &v);      // (tests; the setters above use it)
	std::string Input(const std::string &name);
	void HoldForTest(int ms);                                                // (the stress test: a game that reads a slow disc)
	audio::MusicGraph::Counts GraphSize() const { return m_graph.Size(); }

private:
	struct Effect { audio::WavePtr wave; int voice = 0; std::string label; };
	audio::WavePtr Read(const std::string &path);

	mutable std::mutex m_game;
	audio::Mixer m_mixer;
	audio::MusicGraph m_graph;
	std::map<int, Effect> m_effects;
	std::map<std::string, std::weak_ptr<const audio::Wave>> m_files;         // a file in use is not read twice
	bool m_hasMusic = false, m_effectsOn = true, m_paused = false;
	std::function<bool(uint32_t)> m_wait;
	std::vector<int> m_due;                                                  // voices that ended while the game held the lock
};

} // namespace pb
#endif
