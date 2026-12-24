// pb/movie.h -- VID1 (docs/PORT_VIDEO.md): the movie player behind pb/media.h's VideoSink (the original: a DirectShow filter graph, Movie::Play
// 0x42e260). It keeps the time, takes the pictures from a decoder and hands them to the platform. No SDL, no thread, no codec here: the program
// gives it all four (port/app/game_app.cpp), a test gives its own.
//
// The clock. The sound leads: the movie's sound is one voice of the mixer, and the place in the movie is what the mixer has rendered of it. The
// picture that belongs to that place is shown; pictures that come too late are decoded (the next ones need them) but not shown. Without a
// sound device, or when the device does not ask for samples any more, the clock on the wall takes over from the same place.
#ifndef PB_MOVIE_H
#define PB_MOVIE_H
#include "pb/avi.h"
#include "pb/media.h"
#include "pb/mixer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pb {

struct MoviePicture {   // 8-bit Y, U, V in the video range; U and V one sample for 4 x 4 pixels
	int w = 0, h = 0;
	const uint8_t *plane[3] = {};
	int stride[3] = {};
};

class MovieDecoder {
public:
	virtual ~MovieDecoder() = default;
	virtual int Decode(const uint8_t *data, size_t size, MoviePicture &out) = 0;   // 1 a new picture, 0 the last one stays, -1 damaged
};
using DecoderFactory = std::function<std::unique_ptr<MovieDecoder>(uint32_t fourcc, int w, int h)>;

// where the pictures go: over the 800 x 600 frame, below the game's dialogs
class MovieView {
public:
	virtual ~MovieView() = default;
	virtual void ShowMovie(const std::vector<uint32_t> &xrgb, int w, int h, const Rect &place) = 0;   // `place` in the frame
	virtual void HideMovie() = 0;
};

// ITU-R BT.601, video range, to 0x00RRGGBB; the colour samples are interpolated between their places (each in the middle of its 4 x 4 pixels)
void MovieToRgb(const MoviePicture &p, std::vector<uint32_t> &out);

class MoviePlayer : public VideoSink {
public:
	struct Env {
		DecoderFactory open;
		MovieView *view = nullptr;
		audio::Mixer *mixer = nullptr;              // null: never any sound
		std::function<bool()> soundRuns;            // is there a device that asks the mixer for samples
		std::function<uint64_t()> nowMs;            // the clock on the wall
		std::function<void()> ended;                // the movie has ended by itself (not after Stop)
	};
	explicit MoviePlayer(Env env);
	~MoviePlayer() override;
	void SetDecoder(DecoderFactory f) { m_env.open = std::move(f); }

	// VideoSink. The rectangle is x, y, WIDTH, HEIGHT, as the original's (IVideoWindow::SetWindowPosition)
	bool Play(const std::string &gamePath, const Rect &xywh) override;
	void Stop() override;
	void Pause(bool on) override;
	bool Playing() const override { return m_on; }

	void Tick();   // the game's thread, on every idle pass: shows the picture whose time has come, ends the movie

	struct Count { int decoded = 0, shown = 0, held = 0, late = 0, damaged = 0; };   // (late: decoded, but a newer one was due already)
	const Count &Counts() const { return m_count; }      // of the running or the last movie
	int64_t Position() const { return m_pos; }           // in 1/22050 s
	int64_t Length() const { return m_length; }
	int Frame() const { return m_next - 1; }             // the last frame of the file that was read
	bool SoundLeads() const { return m_sound; }

private:
	void Advance();
	void StartSound();
	void StopSound();
	int DecodeNext(MoviePicture &p);
	void Keep(const MoviePicture &p);
	void Close();

	Env m_env;
	bool m_on = false, m_paused = false;
	AviFile m_avi;
	std::unique_ptr<MovieDecoder> m_decoder;
	Rect m_place{};
	std::vector<uint32_t> m_rgb;
	std::vector<uint8_t> m_planes;
	MoviePicture m_picture;           // the newest picture, in m_planes
	bool m_fresh = false;             // it was not shown yet
	int m_next = 0, m_badRun = 0;
	int64_t m_pos = 0, m_length = 0;
	bool m_sound = false;             // the mixer's clock leads
	bool m_stalled = false;           // the device is there but asks for nothing
	int m_voice = 0;
	int64_t m_mixBase = 0;            // place in the movie = m_mixBase + Mixer::Now()
	int64_t m_mixLast = 0;
	uint64_t m_mixMoved = 0;          // when the mixer's clock moved last
	uint64_t m_wallAt = 0;
	int64_t m_wallPos = 0;
	Count m_count;
};

} // namespace pb
#endif
