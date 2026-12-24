// pb/media.h -- APP1: the two places where sound and video attach to the core. Both are empty until an engineer fills them: with no
// sink set the game is silent and a movie counts as ended at once (what the port did before). pb_core calls them on the UI thread, at the
// addresses named here; the implementations live outside pb_core (the platform layer) and are set by the program (port/app).
#ifndef PB_MEDIA_H
#define PB_MEDIA_H
#include "pb/surface.h"

#include <cstdint>
#include <string>

namespace pb {

// SoundSink::SetProperty: the music engine's setters by their addresses in the original
enum : uint32_t {
	kSoundTrickster = 0x43bf10,    // value 0 .. 6: the sting of a trickster
	kSoundStopStory = 0x43c070, kSoundInPuzzle = 0x43c090,
	kSoundTransition = 0x43c0b0,   // SND1: a puzzle is about to open: the music fades out
	kSoundSuccess = 0x43c0d0,      // SND1: a story puzzle is solved
	kSoundChallenge = 0x43c0f0,    // SND1: a puzzle against the clock
};

// The sound module of the game (TU 24, docs/understanding/AUDIO.md). Ids are the game's keys of its sound map: one voice per key.
class SoundSink {
public:
	virtual ~SoundSink() = default;
	virtual bool Load(int id, const std::string &path) = 0;    // 0x43c2f0: the file's game path (pb/os_files.h)
	virtual void Free(int id) = 0;                             // 0x43c5c0
	virtual void Play(int id) = 0;                             // 0x43c6b0
	virtual void Stop(int id) = 0;                             // 0x43c750
	virtual bool IsPlaying(int id) = 0;                        // 0x43c7b0
	virtual void Finish(int id, uint32_t maxMs) = 0;           // the Sleep(2000) of the quit path: returns when the effect has ended or after maxMs
	virtual void SetLocation(int id) = 0;                      // 0x43be10: the music engine's place (100 menu, 400 map, 500 + city ...)
	virtual void SetProperty(uint32_t setter, int value) = 0;  // the enum above
	virtual void SetStory(int piece, int story) = 0;           // 0x43c000
	virtual void SetMusicOn(bool on) = 0;                      // 0x43bfe0 (the property Mute = !on): the option Music
	virtual void SetEffectsOn(bool on) = 0;                    // the option Sound
	virtual void Pause(bool on) = 0;                           // 0x43c210: focus lost / got back, the game's pause button, a movie
};
SoundSink *GetSoundSink();
void SetSoundSink(SoundSink *s);   // not owned; null = silent. Set before App::Init (the screens load their sounds there).

// The movie player (TU 19; pb/movie.h). Play returning true means the movie runs: the player then posts PB_WM_VIDEO_EVENT (pb/story.h) to
// TheApp().mainWnd ONCE, when the movie has ended by itself. After Stop it posts nothing: the core goes on at once, as 0x42e660 did.
// False = not played: the caller goes on as after the movie's end. `xywh` = x, y, WIDTH, HEIGHT (IVideoWindow::SetWindowPosition).
class VideoSink {
public:
	virtual ~VideoSink() = default;
	virtual bool Play(const std::string &gamePath, const Rect &xywh) = 0;    // 0x42e260: a file path and its place in the 800 x 600 frame
	virtual void Stop() = 0;                                                 // 0x42e660: a click, Enter, Esc or Space; not playing: nothing
	virtual void Pause(bool on) = 0;                                         // 0x42e440 / 0x42e450: focus lost / got back
	virtual bool Playing() const = 0;                                        // g_005bab98
};
VideoSink *GetVideoSink();
void SetVideoSink(VideoSink *v);   // not owned; null = movies are skipped

} // namespace pb
#endif
