// mixer.cpp -- SND1 (pb/mixer.h, docs/PORT_SOUND.md)
#include "pb/mixer.h"

#include <algorithm>
#include <cmath>

namespace pb {
namespace audio {
namespace {

float LinearToDb(float x)   // DsdsLinearToDb
{
	if (!(x >= 0.001f)) return -100.0f;
	return std::clamp((float)(20.0 * std::log10((double)x)), -100.0f, 100.0f);
}

} // namespace

int VolumeToMb(float volume, float scale) { return (int)(LinearToDb(volume) * scale); }   // (the fraction is cut off)
int PanToMb(float pan) { return (int)((pan < 0 ? LinearToDb(1.0f + pan) : -LinearToDb(1.0f - pan)) * 100.0f); }

int32_t MbToGain(int mb)
{
	if (mb <= kSilentMb) return 0;
	if (mb >= 0) return 65536;   // DirectSound cannot make a buffer louder than it is
	return (int32_t)std::lround(65536.0 * std::pow(10.0, mb / 2000.0));
}

int64_t Mixer::EndOf(const Voice &v)
{
	return v.spec.plays == kNever ? kNever : v.start + v.length * v.spec.plays;
}

Mixer::Voice *Mixer::Find(int voice)
{
	for (Voice &v : m_voices)
		if (v.id == voice) return &v;
	return nullptr;
}

void Mixer::Log(const char *what, const Voice &v, int64_t value)
{
	if (m_keep) m_events.push_back({m_now, what, v.id, value, v.label});
}

int Mixer::Start(const VoiceSpec &s, const std::string &label)
{
	if (!s.wave || !s.wave->frames || s.plays < 1) return 0;
	std::lock_guard<std::mutex> hold(m_lock);
	Voice v;
	v.id = m_next++;
	v.spec = s;
	v.start = m_now;
	v.length = ((int64_t)s.wave->frames * kRate + s.wave->rate - 1) / s.wave->rate;   // FixMulCeil16: a begun frame counts
	v.label = label;
	m_voices.push_back(v);
	Log("start", v, s.plays == kNever ? -1 : s.plays);
	Log("vol", v, s.mute ? kSilentMb : s.volumeMb);
	return v.id;
}

// PORT: a sound that is stopped or started again while it plays goes out in 5 ms under what follows. The jump from the middle of a wave to
// nothing is a click: heard by the owner on the menu's rows (mo.wav lasts half a second, the next row starts it again). The voices' own
// times and events are untouched
void Mixer::Cut(const Voice &v)
{
	if (m_now > v.start && m_now < EndOf(v)) m_tails.push_back({v, m_now});
}

void Mixer::Stop(int voice)
{
	std::lock_guard<std::mutex> hold(m_lock);
	Voice *v = Find(voice);
	if (!v) return;
	Log("stop", *v, 0);
	Cut(*v);
	m_voices.erase(m_voices.begin() + (v - m_voices.data()));
}

void Mixer::Restart(int voice)
{
	std::lock_guard<std::mutex> hold(m_lock);
	Voice *v = Find(voice);
	if (!v) return;
	Cut(*v);
	v->start = m_now;
	Log("restart", *v, 0);
}

void Mixer::SetVolume(int voice, int mb)
{
	std::lock_guard<std::mutex> hold(m_lock);
	Voice *v = Find(voice);
	if (!v || v->spec.volumeMb == mb) return;
	v->spec.volumeMb = mb;
	if (!v->spec.mute) Log("vol", *v, mb);
}

void Mixer::SetMute(int voice, bool on)
{
	std::lock_guard<std::mutex> hold(m_lock);
	Voice *v = Find(voice);
	if (!v || v->spec.mute == on) return;
	v->spec.mute = on;
	Log("vol", *v, on ? kSilentMb : v->spec.volumeMb);
}

bool Mixer::Playing(int voice) const
{
	std::lock_guard<std::mutex> hold(m_lock);
	return const_cast<Mixer *>(this)->Find(voice) != nullptr;
}

int64_t Mixer::Now() const
{
	std::lock_guard<std::mutex> hold(m_lock);
	return m_now;
}

int64_t Mixer::NextEnd() const
{
	std::lock_guard<std::mutex> hold(m_lock);
	int64_t t = kNever;
	for (const Voice &v : m_voices) t = std::min(t, EndOf(v));
	return t;
}

void Mixer::TakeEnded(std::vector<int> &out)
{
	std::lock_guard<std::mutex> hold(m_lock);
	out.swap(m_ended);
	m_ended.clear();
}

void Mixer::Mix(const Voice &v, int64_t now, int32_t *sum, int frames)
{
	int32_t gain = v.spec.mute ? 0 : MbToGain(v.spec.volumeMb);
	if (!gain) return;
	// (each side: the volume, then the pan's attenuation of that side)
	int32_t left = v.spec.panMb > 0 ? MbToGain(std::max(v.spec.volumeMb - v.spec.panMb, kSilentMb)) : gain;
	int32_t right = v.spec.panMb < 0 ? MbToGain(std::max(v.spec.volumeMb + v.spec.panMb, kSilentMb)) : gain;
	const Wave &w = *v.spec.wave;
	const int16_t *p = w.pcm.data();
	const int64_t n = w.frames;
	const int ch = w.channels;
	const bool one = ch == 2 && v.spec.tracks == 1;
	const int64_t step = ((int64_t)w.rate << 16) / kRate;   // 16.16, as the original's converters 0x44db3a (nearest) and 0x44dc7d (linear)
	int64_t at = (now - v.start) % v.length;
	for (int i = 0; i < frames; i++, at = at + 1 == v.length ? 0 : at + 1) {
		int64_t pos = at * step, k = std::min(pos >> 16, n - 1), k2 = std::min(k + 1, n - 1);
		int32_t a[2];
		for (int c = 0; c < 2; c++) {
			int32_t s = p[k * ch + (ch == 2 ? c : 0)];
			if (v.spec.linear && step != 65536) {
				int32_t t = p[k2 * ch + (ch == 2 ? c : 0)];
				s += (int32_t)(((int64_t)(t - s) * (pos & 0xffff)) >> 16);
			}
			a[c] = s;
		}
		if (one) a[0] = a[1] = (a[0] + a[1]) >> 1;
		sum[i * 2] += (int32_t)(((int64_t)a[0] * left + 32768) >> 16);
		sum[i * 2 + 1] += (int32_t)(((int64_t)a[1] * right + 32768) >> 16);
	}
}

void Mixer::Render(int16_t *out, int frames)
{
	std::lock_guard<std::mutex> hold(m_lock);
	if (frames <= 0) return;
	m_sum.assign((size_t)frames * 2, 0);
	int64_t end = m_now + frames;
	for (size_t i = 0; i < m_voices.size();) {
		Voice &v = m_voices[i];
		int64_t e = EndOf(v);
		Mix(v, m_now, m_sum.data(), (int)(std::min(e, end) - m_now));
		if (e > end) {
			i++;
			continue;
		}
		if (m_keep) m_events.push_back({e, "end", v.id, 0, v.label});
		m_ended.push_back(v.id);
		m_voices.erase(m_voices.begin() + (ptrdiff_t)i);
	}
	for (size_t i = 0; i < m_tails.size();) {
		const Tail &t = m_tails[i];
		const int64_t last = std::min(t.from + kTail, EndOf(t.v));
		const int n = (int)(std::min(last, end) - m_now);
		m_tailSum.assign((size_t)n * 2, 0);
		Mix(t.v, m_now, m_tailSum.data(), n);
		for (int k = 0; k < n; k++) {
			const int64_t left = kTail - (m_now + k - t.from);
			for (int c = 0; c < 2; c++) m_sum[(size_t)(k * 2 + c)] += (int32_t)(m_tailSum[(size_t)(k * 2 + c)] * left / kTail);
		}
		if (last > end) i++;
		else m_tails.erase(m_tails.begin() + (ptrdiff_t)i);
	}
	for (size_t i = 0; i < m_sum.size(); i++) out[i] = (int16_t)std::clamp(m_sum[i], -32768, 32767);
	m_now = end;
}

void Mixer::KeepEvents(bool on)
{
	std::lock_guard<std::mutex> hold(m_lock);
	m_keep = on;
	m_events.clear();
}

void Mixer::Note(const std::string &what, const std::string &text, int64_t value)
{
	std::lock_guard<std::mutex> hold(m_lock);
	if (m_keep) m_events.push_back({m_now, what, 0, value, text});
}

std::vector<SoundEvent> Mixer::TakeEvents()
{
	std::lock_guard<std::mutex> hold(m_lock);
	std::vector<SoundEvent> e;
	e.swap(m_events);
	return e;
}

} // namespace audio
} // namespace pb
