// movie.cpp -- VID1 (pb/movie.h, docs/PORT_VIDEO.md)
#include "pb/movie.h"

#include "pb/os_files.h"

#include <algorithm>
#include <exception>

namespace pb {
namespace {

const uint64_t kStallMs = 500;   // a device that asked for no samples this long does not lead any more
const int kMaxBadRun = 15;       // this many damaged frames in a row (a second): the movie is over

inline int Clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// for every pixel of a row or column: the colour sample before it and the weight (of 8) of the next one
struct Site { int at, next, weight; };
std::vector<Site> Sites(int pixels)
{
	int n = (pixels + 3) / 4;
	std::vector<Site> s((size_t)pixels);
	for (int x = 0; x < pixels; x++) {
		int e = x * 2 - 3 + 8;   // (sample i lies at pixel 4 i + 1.5; in eighths of the distance of two samples, one sample added)
		int i = e / 8 - 1;
		s[(size_t)x] = {std::clamp(i, 0, n - 1), std::clamp(i + 1, 0, n - 1), e % 8};
	}
	return s;
}

} // namespace

void MovieToRgb(const MoviePicture &p, std::vector<uint32_t> &out)
{
	out.resize((size_t)p.w * p.h);
	const std::vector<Site> sx = Sites(p.w), sy = Sites(p.h);
	const int cw = (p.w + 3) / 4;
	std::vector<int> u((size_t)cw), v((size_t)cw);   // the row's colour samples, times 8
	for (int y = 0; y < p.h; y++) {
		const Site &r = sy[(size_t)y];
		const uint8_t *u0 = p.plane[1] + (ptrdiff_t)r.at * p.stride[1], *u1 = p.plane[1] + (ptrdiff_t)r.next * p.stride[1];
		const uint8_t *v0 = p.plane[2] + (ptrdiff_t)r.at * p.stride[2], *v1 = p.plane[2] + (ptrdiff_t)r.next * p.stride[2];
		for (int i = 0; i < cw; i++) {
			u[(size_t)i] = u0[i] * (8 - r.weight) + u1[i] * r.weight;
			v[(size_t)i] = v0[i] * (8 - r.weight) + v1[i] * r.weight;
		}
		const uint8_t *yy = p.plane[0] + (ptrdiff_t)y * p.stride[0];
		uint32_t *o = out.data() + (size_t)y * p.w;
		for (int x = 0; x < p.w; x++) {
			const Site &c = sx[(size_t)x];
			// times 64; the factors times 65536: 255 / 219, and 255 / 224 with the weights of BT.601
			int64_t cu = u[(size_t)c.at] * (8 - c.weight) + u[(size_t)c.next] * c.weight - 128 * 64;
			int64_t cv = v[(size_t)c.at] * (8 - c.weight) + v[(size_t)c.next] * c.weight - 128 * 64;
			int64_t l = (int64_t)76309 * (yy[x] - 16) * 64, half = 1 << 21;
			int red = Clip((int)((l + 104597 * cv + half) >> 22));
			int green = Clip((int)((l - 25675 * cu - 53279 * cv + half) >> 22));
			int blue = Clip((int)((l + 132201 * cu + half) >> 22));
			o[x] = (uint32_t)red << 16 | (uint32_t)green << 8 | (uint32_t)blue;
		}
	}
}

MoviePlayer::MoviePlayer(Env env) : m_env(std::move(env)) {}
MoviePlayer::~MoviePlayer() { Close(); }

bool MoviePlayer::Play(const std::string &gamePath, const Rect &r)   // 0x42e260
{
	Close();
	m_count = Count();
	m_pos = m_length = 0;
	m_next = m_badRun = 0;
	m_paused = m_stalled = m_fresh = false;
	try {
		std::vector<uint8_t> bytes;
		if (!os::ReadWhole(gamePath, bytes) || !ParseAvi(std::move(bytes), m_avi)) return false;
		m_decoder = m_env.open ? m_env.open(m_avi.fourcc, m_avi.width, m_avi.height) : nullptr;
		if (!m_decoder) return false;
		m_place = Rect{r.left, r.top, r.left + r.right, r.top + r.bottom};
		m_length = ((int64_t)m_avi.frames.size() * m_avi.scale * audio::kRate + m_avi.rate - 1) / m_avi.rate;
		if (m_avi.sound) m_length = std::max(m_length, ((int64_t)m_avi.sound->frames * audio::kRate + m_avi.sound->rate - 1) / m_avi.sound->rate);
		MoviePicture p;   // the first picture now: a file whose first frame is damaged is not played at all
		int got = DecodeNext(p);
		if (got < 0) {
			Close();
			return false;
		}
		if (got > 0) Keep(p);
		m_on = true;
		m_wallAt = m_env.nowMs();
		m_wallPos = 0;
		Advance();   // (the sound starts here)
	} catch (const std::exception &) {   // (no memory: the game goes on without the movie)
		Close();
		return false;
	}
	return true;
}

void MoviePlayer::Close()
{
	StopSound();
	if (m_on && m_env.view) m_env.view->HideMovie();
	m_on = false;
	m_decoder.reset();
	m_avi = AviFile();
}

void MoviePlayer::Stop() { Close(); }   // 0x42e660: no event comes any more; what follows is the caller's

void MoviePlayer::Pause(bool on)   // 0x42e440 / 0x42e450
{
	if (!m_on || m_paused == on) return;
	if (on) {
		Advance();
		StopSound();
	} else {
		m_wallAt = m_env.nowMs();
		m_wallPos = m_pos;
	}
	m_paused = on;
	if (!on) Advance();
}

// ---------------------------------------------------------------- the clock
void MoviePlayer::StartSound()   // from m_pos on
{
	const audio::Wave &all = *m_avi.sound;
	size_t from = (size_t)std::min<int64_t>(m_pos * all.rate / audio::kRate, all.frames);
	m_voice = 0;
	if (from < all.frames) {
		audio::VoiceSpec v;
		if (from) {
			auto rest = std::make_shared<audio::Wave>();
			rest->rate = all.rate;
			rest->channels = all.channels;
			rest->frames = all.frames - (uint32_t)from;
			rest->pcm.assign(all.pcm.begin() + (ptrdiff_t)(from * (size_t)all.channels), all.pcm.end());
			v.wave = std::move(rest);
		} else {
			v.wave = m_avi.sound;
		}
		v.linear = true;
		m_voice = m_env.mixer->Start(v, "movie");
	}
	m_mixLast = m_env.mixer->Now();
	m_mixBase = m_pos - m_mixLast;
	m_mixMoved = m_env.nowMs();
	m_sound = true;
}

void MoviePlayer::StopSound()
{
	if (m_voice) m_env.mixer->Stop(m_voice);
	m_voice = 0;
	m_sound = false;
}

void MoviePlayer::Advance()
{
	if (m_paused) return;
	const uint64_t now = m_env.nowMs();
	bool can = m_env.mixer && m_avi.sound && m_env.soundRuns && m_env.soundRuns();
	if (can && m_stalled) {
		if (m_env.mixer->Now() == m_mixLast) can = false;
		else m_stalled = false;
	}
	if (m_sound && can) {
		int64_t mix = m_env.mixer->Now();
		if (mix != m_mixLast) {
			m_mixLast = mix;
			m_mixMoved = now;
		} else if (now - m_mixMoved > kStallMs) {
			m_stalled = true;
			can = false;
		}
		m_pos = std::max(m_pos, m_mixBase + mix);
	}
	if (m_sound && !can) {   // the device is gone: the wall clock goes on from here
		StopSound();
		m_wallAt = now;
		m_wallPos = m_pos;
		return;
	}
	if (!m_sound) {
		m_pos = std::max(m_pos, m_wallPos + (int64_t)(now - m_wallAt) * audio::kRate / 1000);
		if (can) StartSound();   // a device is there (again)
	}
}

// ---------------------------------------------------------------- the pictures
int MoviePlayer::DecodeNext(MoviePicture &p)
{
	const AviFile::Span s = m_avi.frames[(size_t)m_next++];
	int got = s.size ? m_decoder->Decode(m_avi.bytes.data() + s.at, s.size, p) : 0;
	if (got > 0 && (p.w != m_avi.width || p.h != m_avi.height)) got = -1;
	if (got > 0) m_count.decoded++;
	else if (got == 0) m_count.held++;
	else m_count.damaged++;
	m_badRun = got < 0 ? m_badRun + 1 : 0;
	return got;
}

void MoviePlayer::Keep(const MoviePicture &p)   // (a copy: the decoder's own picture lives until its next call only)
{
	if (m_fresh) m_count.late++;
	m_picture = p;
	const int w[3] = {p.w, (p.w + 3) / 4, (p.w + 3) / 4}, h[3] = {p.h, (p.h + 3) / 4, (p.h + 3) / 4};
	m_planes.resize((size_t)w[0] * h[0] + 2 * (size_t)w[1] * h[1]);
	uint8_t *to = m_planes.data();
	for (int i = 0; i < 3; i++) {
		m_picture.plane[i] = to;
		m_picture.stride[i] = w[i];
		for (int y = 0; y < h[i]; y++, to += w[i]) std::copy_n(p.plane[i] + (ptrdiff_t)y * p.stride[i], w[i], to);
	}
	m_fresh = true;
}

void MoviePlayer::Tick()
{
	if (!m_on || m_paused) return;
	Advance();
	const int64_t due = std::min<int64_t>(m_pos * m_avi.rate / ((int64_t)m_avi.scale * audio::kRate), (int64_t)m_avi.frames.size() - 1);
	bool over = m_pos >= m_length;
	while (m_next <= due && !over) {
		MoviePicture p;
		int got = DecodeNext(p);
		if (got > 0) Keep(p);
		if (m_badRun >= kMaxBadRun) over = true;
	}
	if (over) {
		Close();
		if (m_env.ended) m_env.ended();
		return;
	}
	if (m_fresh) {
		m_fresh = false;
		m_count.shown++;
		MovieToRgb(m_picture, m_rgb);
		if (m_env.view) m_env.view->ShowMovie(m_rgb, m_avi.width, m_avi.height, m_place);
	}
}

} // namespace pb
