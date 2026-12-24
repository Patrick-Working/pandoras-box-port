// sound_module.cpp -- SND1 (pb/sound_module.h, docs/PORT_SOUND.md)
#include "pb/sound_module.h"
#include "pb/os_files.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace pb {

using audio::GraphValue;

namespace {

const char *const kTricksters[7] = {"Maui", "Puck", "Eris", "Coyote", "Monkey", "Anansi", "Raven"};   // g_005baee8

struct Place { int id; const char *region; };
const Place kPlaces[] = {   // g_005a9da0: the screens and cities and the music region each one sends
	{0, ""}, {1, "Intro"}, {100, "Main"}, {400, "Map"}, {501, "Germany"}, {502, "Greece"}, {503, "MiddleEast"}, {504, "Asia"}, {505, "Germany"},
	{506, "MiddleEast"}, {507, "India"}, {508, "UK"}, {509, "Italy"}, {510, "Australia"}, {511, "MiddleEast"}, {512, "Asia"}, {513, "UK"},
	{514, "Africa"}, {515, "SouthAmerica"}, {516, "Spain"}, {517, "SouthAmerica"}, {518, "Italy"}, {519, "Russia"}, {520, "Africa"}, {521, "USA"},
	{522, "France"}, {523, "France"}, {524, "USA"}, {525, "SouthAmerica"}, {526, "Italy"}, {527, "Russia"}, {528, "USA"}, {529, "USA"}, {530, "Asia"},
	{531, "Australia"}, {532, "Australia"}, {533, "Asia"}, {534, "USA"}, {535, "Germany"}, {536, "End of Level"}, {1000, "levelend"},
};

} // namespace

SoundModule::SoundModule(uint32_t seed) : m_graph(m_mixer, [this](const std::string &p) { return Read(p); }, seed) {}

audio::WavePtr SoundModule::Read(const std::string &path)
{
	std::weak_ptr<const audio::Wave> &known = m_files[path];
	audio::WavePtr w = known.lock();
	if (w) return w;
	std::string why;
	w = audio::LoadWave(path, &why);
	known = w;
	if (w) m_mixer.Note("file", path, w->frames);
	else m_mixer.Note("no file", path + ": " + why);
	return w;
}

bool SoundModule::StartMusic(const std::string &folder, std::string *why)
{
	std::lock_guard<std::mutex> hold(m_game);
	std::vector<uint8_t> text;
	if (!os::ReadWhole(folder + "music\\Pandora.htm", text)) {
		if (why) *why = "music\\Pandora.htm cannot be read";
		return false;
	}
	if (!m_graph.Read(std::string(text.begin(), text.end()), why)) return false;
	if (!m_graph.SetInput("MusicPath", GraphValue::S(folder))) {
		if (why) *why = "the media graph has no input MusicPath";
		return false;
	}
	m_graph.Preload();
	m_hasMusic = true;
	return true;
}

// ================================================================ effects
bool SoundModule::Load(int id, const std::string &path)   // 0x43c2f0
{
	std::lock_guard<std::mutex> hold(m_game);
	if (m_effects.count(id)) return true;   // (std::map::insert: the first one stays)
	Effect e;
	e.wave = Read(path);
	e.label = std::to_string(id) + " " + path;
	if (!e.wave) return false;
	m_effects[id] = e;
	m_mixer.Note("load", e.label);
	return true;
}

void SoundModule::Free(int id)   // 0x43c5c0
{
	std::lock_guard<std::mutex> hold(m_game);
	auto it = m_effects.find(id);
	if (it == m_effects.end()) return;
	m_mixer.Note("free", std::to_string(id));
	m_mixer.Stop(it->second.voice);
	m_effects.erase(it);
}

void SoundModule::Play(int id)   // 0x43c6b0: one voice per effect; again while it plays = from the top
{
	std::lock_guard<std::mutex> hold(m_game);
	auto it = m_effects.find(id);
	m_mixer.Note(!m_effectsOn ? "play off" : it == m_effects.end() ? "play none" : "play", std::to_string(id));
	if (!m_effectsOn || it == m_effects.end()) return;
	Effect &e = it->second;
	if (m_mixer.Playing(e.voice)) {
		m_mixer.Restart(e.voice);
		return;
	}
	audio::VoiceSpec s;   // the original's channel: 22050 Hz, 2 tracks, volume 1, pan 0, InitFlags 0x24 (no interpolation)
	s.wave = e.wave;
	e.voice = m_mixer.Start(s, e.label);
}

void SoundModule::Stop(int id)   // 0x43c750
{
	std::lock_guard<std::mutex> hold(m_game);
	auto it = m_effects.find(id);
	if (it == m_effects.end()) return;
	m_mixer.Note("stopfx", std::to_string(id));
	m_mixer.Stop(it->second.voice);
}

bool SoundModule::IsPlaying(int id)   // 0x43c7b0
{
	std::lock_guard<std::mutex> hold(m_game);
	auto it = m_effects.find(id);
	return it != m_effects.end() && m_mixer.Playing(it->second.voice);
}

void SoundModule::Finish(int id, uint32_t maxMs)
{
	const uint32_t step = 5;
	for (uint32_t t = 0; m_wait && t < maxMs && IsPlaying(id) && m_wait(step); t += step) {}
}

// ================================================================ music
bool SoundModule::SetInput(const std::string &name, const GraphValue &v)
{
	std::lock_guard<std::mutex> hold(m_game);
	GraphValue t;
	if (v.To(GraphValue::Str, t)) m_mixer.Note("set", name + "=" + t.str);
	return m_hasMusic && m_graph.SetInput(name, v);
}

void SoundModule::HoldForTest(int ms)
{
	std::lock_guard<std::mutex> hold(m_game);
	std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

std::string SoundModule::Input(const std::string &name)
{
	std::lock_guard<std::mutex> hold(m_game);
	GraphValue v;
	return m_graph.GetInput(name, v) && v.To(GraphValue::Str, v) ? v.str : std::string();
}

void SoundModule::SetLocation(int id)   // 0x43be10 (a place that is not in the table: "")
{
	const char *region = "";
	for (const Place &p : kPlaces)
		if (p.id == id) region = p.region;
	SetInput("Location", GraphValue::S(region));
}

void SoundModule::SetProperty(uint32_t setter, int value)
{
	switch (setter) {
	case kSoundTrickster:
		if (value >= 0 && value < 7) SetInput("Trickster", GraphValue::S(kTricksters[value]));
		break;
	case kSoundInPuzzle: SetInput("InPuzzle", GraphValue::I(value)); break;
	case kSoundStopStory: SetInput("StopStory", GraphValue::I(-1)); break;
	case kSoundTransition: SetInput("Transition", GraphValue::I(-1)); break;
	case kSoundSuccess: SetInput("Success", GraphValue::I(-1)); break;
	case kSoundChallenge: SetInput("Challenge", GraphValue::I(-1)); break;
	}
}

void SoundModule::SetStory(int piece, int story)   // 0x43c000
{
	SetInput("Piece", GraphValue::I(piece));
	if (story >= 1 && story <= 7) SetInput("Story", GraphValue::S(kTricksters[story - 1]));
}

void SoundModule::SetMusicOn(bool on) { SetInput("Mute", GraphValue::I(on ? 0 : 1)); }   // 0x43bfe0

void SoundModule::SetEffectsOn(bool on)   // g_005ba65d: what is playing plays on
{
	std::lock_guard<std::mutex> hold(m_game);
	m_effectsOn = on;
}

void SoundModule::Pause(bool on)   // 0x43c210: effects are stopped, not halted; the music comes back by the script
{
	{
		std::lock_guard<std::mutex> hold(m_game);
		if (m_paused == on) return;
		m_paused = on;
		if (on)
			for (auto &e : m_effects) m_mixer.Stop(e.second.voice);
	}
	SetInput("Pause", GraphValue::I(on ? 1 : 0));
}

// ================================================================ the device's side
void SoundModule::Render(int16_t *out, int frames)
{
	while (frames > 0) {
		int64_t now = m_mixer.Now();
		int64_t next = m_mixer.NextEnd();
		bool mine = m_game.try_lock();
		if (mine) {
			std::vector<int> ended;
			m_mixer.TakeEnded(ended);
			m_due.insert(m_due.end(), ended.begin(), ended.end());
			for (size_t i = 0; i < m_due.size(); i++) m_graph.VoiceEnded(m_due[i]);   // (an effect's voice: nothing to do)
			m_due.clear();
			if (m_graph.NextTime() <= now) m_graph.Tick();
			next = std::min(m_mixer.NextEnd(), m_graph.NextTime());
			m_game.unlock();
		}
		int n = (int)std::clamp<int64_t>(next - now, 1, mine ? frames : std::min(frames, 64));
		m_mixer.Render(out, n);
		out += n * 2;
		frames -= n;
	}
}

void SoundModule::Skip(int64_t frames)
{
	std::vector<int16_t> bin(4096 * 2);
	for (; frames > 0; frames -= 4096) Render(bin.data(), (int)std::min<int64_t>(frames, 4096));
}

} // namespace pb
