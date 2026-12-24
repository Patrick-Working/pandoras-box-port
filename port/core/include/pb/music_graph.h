// pb/music_graph.h -- SND1 (docs/PORT_SOUND.md): the media graph of music\Pandora.htm, READ from the file and run on a Mixer: the inputs, the five
// node types the file uses (URLWav, URLCollection, Loop, CrossFade, Channel) and the event script. Replaces the DSDS 2.2 library of the
// original (src_tu/tu032*.cpp; docs/understanding/AUDIO.md). Time is the mixer's; the owner calls Tick() when Mixer::Now() has reached
// NextTime(). Not thread-safe: the owner holds one lock around every call (pb/sound_module.h).
#ifndef PB_MUSIC_GRAPH_H
#define PB_MUSIC_GRAPH_H
#include "pb/mixer.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace audio {

struct GraphValue {   // the VARIANT types the script needs
	enum Kind { None = 0, Int = 3, Real = 4, Str = 8, Bool = 11 };   // (the numbers are the file's)
	Kind kind = None;
	double num = 0;      // Int, Real, Bool (0 / -1)
	std::string str;
	static GraphValue I(int v) { return {Int, (double)v, ""}; }
	static GraphValue S(const std::string &s) { return {Str, 0, s}; }
	bool To(Kind k, GraphValue &out) const;
};

class MusicGraph {
public:
	using LoadFn = std::function<WavePtr(const std::string &path)>;   // null: not there or damaged
	MusicGraph(Mixer &mixer, LoadFn load, uint32_t seed);

	// the text of Pandora.htm. False (`why`): nothing of it is used
	bool Read(const std::string &html, std::string *why = nullptr);
	bool SetInput(const std::string &name, const GraphValue &v);   // converts to the input's type and runs its scripts, also when the value is the same
	bool GetInput(const std::string &name, GraphValue &v) const;
	void Preload();                                                // the files the graph names outright (after MusicPath is set)
	int64_t NextTime() const;                                      // the next fade step or start of a cross-fade; kNever
	void Tick();
	bool VoiceEnded(int voice);                                    // false: not one of the graph's voices

	struct Counts { size_t nodes, connections, inputs, events, records; };
	Counts Size() const;

private:
	struct Node {
		std::string type, name;                                    // type in lower case
		std::map<std::string, std::string> props;                  // keys in lower case
		std::map<int, int> wavIn;                                  // input pin -> node
		int target = -1;                                           // URLCollection: the node it controls
		// URLWav
		std::string url;
		WavePtr wave;
		int active = 0;
		// URLCollection
		std::vector<std::string> urls;
		std::vector<float> weights;
		int index = 0;
		bool pickOnLoad = false, pickOnActivate = false;
		uint32_t random = 0;
		// Channel
		int voice = 0, tracks = 2, flags = 0, held = -1;
		float volume = 1, pan = 0;
		bool mute = false;
		// CrossFade
		struct Fade { int pin, voice, held; bool active; int64_t started; float cur, from, to; };
		std::vector<Fade> fades;
		float factor = 1, scale = 100;
		int fadeMs = 0, tickMs = 100;
		int64_t fadeStart = 0, nextTick = kNever;
	};
	struct Input { std::string name; GraphValue value; };
	struct Record { char kind; std::string text; std::vector<Record> body; };   // 'A' action, 'C' condition
	struct Event { bool input; std::string trigger; std::vector<Record> body; };
	struct Fired { bool input; std::string trigger; std::vector<int> stack; };

	bool Fail(std::string *why, const std::string &t);
	bool ReadNode(const std::string &s, Node &n);
	bool Connect(const std::string &s);
	bool ReadEvent(const std::string &s, Event &e);
	Input *FindInput(const std::string &name);
	int FindNode(const std::string &name) const;

	void Fire(bool input, const std::string &trigger);
	void Collect(const std::vector<Record> &body, std::vector<const std::string *> &out);
	bool Condition(const std::string &text);
	bool Term(const std::string &text, GraphValue &v);
	bool Action(const std::string &text);
	bool Put(Node &n, const std::string &prop, const GraphValue &v);
	bool Call(Node &n, const std::string &method, const std::vector<GraphValue> &args);

	bool PutUrl(Node &wav, const std::string &url);
	std::string Path(const std::string &url) const;                // $(MusicPath)
	bool Pick(Node &coll);
	bool Source(int node, int &wav, int64_t &plays) const;
	bool Hold(int node, VoiceSpec &spec, int &wav);                // Activate: the file is read if it is not there
	void Release(int wav);
	bool Play(int node);
	void StopChannel(int node, bool ended);
	void FadeTo(Node &n, int pin, float seconds, float volume);
	void StartFade(Node &n, int pin);
	void FadeStep(Node &n);
	void StopFades(Node &n);
	void SetFadeVolume(Node &n, Node::Fade &f, float v);

	Mixer &m_mixer;
	LoadFn m_load;
	uint32_t m_seed;
	std::vector<Node> m_nodes;
	std::vector<Input> m_inputs;
	std::vector<Event> m_events;
	size_t m_connections = 0, m_records = 0;
	std::deque<Fired> m_queue;
	std::vector<int> m_stack;                                      // the events being run (none starts itself again)
	bool m_draining = false;
};

} // namespace audio
} // namespace pb
#endif
