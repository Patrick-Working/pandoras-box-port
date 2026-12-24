// pb/mixer.h -- SND1 (docs/PORT_SOUND.md): the voices of the game's sound, mixed into one stream of 22050 Hz, 16 bit, stereo (the format the
// original set for the whole device: Music_Init 0x43bb70). Replaces CDSStream / CDSoundDevice and the DirectSound buffers under them. No
// thread, no clock, no SDL: Render() is the only thing that makes time pass, and the same calls give the same samples every time.
#ifndef PB_MIXER_H
#define PB_MIXER_H
#include "pb/wave.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace pb {
namespace audio {

constexpr int kRate = 22050;                       // frames per second of the output
constexpr int64_t kNever = INT64_MAX;
constexpr int kTail = 110;                         // PORT: 5 ms. The original cut a sound off in one sample, which clicks
constexpr int kSilentMb = -10000;                  // DirectSound's volume unit is 1/100 dB; at -100 dB a buffer is silent

// the laws of AUDIO.md 5.2 (DsdsLinearToDb, DsdsPanToDb): a linear volume 0..1 and a pan -1..1 in 1/100 dB; `scale` is 100, or 50 during a
// cross-fade. Pan > 0 lowers the left side, < 0 the right one
int VolumeToMb(float volume, float scale = 100.0f);
int PanToMb(float pan);
int32_t MbToGain(int mb);                          // 65536 = as it is; kSilentMb and below = 0

struct VoiceSpec {
	WavePtr wave;
	int64_t plays = 1;                             // how often the file is played; kNever = without end
	int tracks = 2;                                // 1: a stereo file is mixed down first (the graph's Tracks:1)
	bool linear = false;                           // a file of another rate: interpolated (music) or the nearest sample (effects, InitFlags 0x20)
	int volumeMb = 0, panMb = 0;
	bool mute = false;
};

// (tests) what happened to the voices and when, in output frames since the mixer was made
struct SoundEvent {
	int64_t frame;
	std::string what;   // "start", "end" (played to its end), "stop", "vol", and the notes of the layers above
	int voice;          // 0: a note
	int64_t value;      // start: the plays (-1 without end); vol: 1/100 dB
	std::string text;
};

class Mixer {
public:
	int Start(const VoiceSpec &v, const std::string &label);   // the voice's number (never 0); 0 without a wave
	void Stop(int voice);                                      // a voice that has ended or never was: nothing
	void Restart(int voice);                                   // from its first frame
	void SetVolume(int voice, int mb);
	void SetMute(int voice, bool on);
	bool Playing(int voice) const;
	int64_t Now() const;                                       // frames rendered so far
	int64_t NextEnd() const;                                   // when the first voice will have played its last frame; kNever
	void TakeEnded(std::vector<int> &out);                     // the voices that ended by themselves since the last call
	void Render(int16_t *out, int frames);                     // stereo, interleaved; overwrites `out`

	void KeepEvents(bool on);
	void Note(const std::string &what, const std::string &text, int64_t value = 0);
	std::vector<SoundEvent> TakeEvents();

private:
	struct Voice {
		int id;
		VoiceSpec spec;
		int64_t start;                             // the frame of its first sample
		int64_t length;                            // output frames of one play
		std::string label;
	};
	struct Tail {                                  // PORT: a voice cut off while it sounded, faded out in kTail frames
		Voice v;
		int64_t from;                              // the frame of the cut
	};
	void Cut(const Voice &v);
	static int64_t EndOf(const Voice &v);
	static void Mix(const Voice &v, int64_t now, int32_t *sum, int frames);
	Voice *Find(int voice);
	void Log(const char *what, const Voice &v, int64_t value);

	mutable std::mutex m_lock;                     // held only for the arithmetic: never while a file is read
	std::vector<Voice> m_voices;
	std::vector<Tail> m_tails;
	std::vector<int32_t> m_tailSum;
	std::vector<int> m_ended;
	std::vector<int32_t> m_sum;
	std::vector<SoundEvent> m_events;
	bool m_keep = false;
	int64_t m_now = 0;
	int m_next = 1;
};

} // namespace audio
} // namespace pb
#endif
