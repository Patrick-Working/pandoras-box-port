// music_graph.cpp -- SND1 (pb/music_graph.h, docs/PORT_SOUND.md). Addresses: the function of the original whose rule is meant.
#include "pb/music_graph.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pb {
namespace audio {
namespace {

char LowerC(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
std::string Lower(std::string s)
{
	for (char &c : s) c = LowerC(c);
	return s;
}
bool Same(const std::string &a, const std::string &b) { return a.size() == b.size() && Lower(a) == Lower(b); }
std::string Trim(const std::string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
size_t FindNoCase(const std::string &s, const char *what, size_t from)
{
	size_t n = std::strlen(what);
	for (size_t i = from; i + n <= s.size(); i++) {
		size_t k = 0;
		while (k < n && LowerC(s[i + k]) == LowerC(what[k])) k++;
		if (k == n) return i;
	}
	return std::string::npos;
}
int Hex(char c)
{
	c = LowerC(c);
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
std::string Decode(const std::string &s)   // `XX
{
	std::string r;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '`' && i + 2 < s.size() && Hex(s[i + 1]) >= 0 && Hex(s[i + 2]) >= 0) {
			r += (char)(Hex(s[i + 1]) * 16 + Hex(s[i + 2]));
			i += 2;
		} else r += s[i];
	}
	return r;
}
std::vector<std::string> Split(const std::string &s, char at)
{
	std::vector<std::string> v(1);
	for (char c : s)
		if (c == at) v.emplace_back();
		else v.back() += c;
	return v;
}
bool Number(const std::string &text, double &v)   // always with '.' (LCID 0x409), whatever the program's locale is
{
	std::string s = Trim(text);
	size_t i = 0;
	bool minus = false, digits = false;
	if (i < s.size() && (s[i] == '-' || s[i] == '+')) minus = s[i++] == '-';
	double r = 0, f = 1;
	for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; i++) { r = r * 10 + (s[i] - '0'); digits = true; }
	if (i < s.size() && s[i] == '.')
		for (i++; i < s.size() && s[i] >= '0' && s[i] <= '9'; i++) { f *= 10; r = r * 10 + (s[i] - '0'); digits = true; }
	if (!digits || i != s.size()) return false;
	v = (minus ? -r : r) / f;
	return true;
}
int64_t MsToFrames(int64_t ms) { return (ms * kRate + 999) / 1000; }   // the first frame at or after that time

// the pins of the node types by the position of their input / output (the GetPinText functions 0x4591c9, 0x44ac32, 0x449866, 0x44d358, 0x44f923)
struct PinRange { const char *type, *kind; int first, last; };
const PinRange kPins[] = {
	{"channel", "in", 1, 1}, {"channel", "ctrlin", 2, 4},
	{"urlwav", "out", 1, 1}, {"urlwav", "ctrlin", 2, 21},
	{"urlcollection", "ctrlout", 1, 1}, {"urlcollection", "ctrlin", 2, 2},
	{"loop", "in", 1, 1}, {"loop", "out", 2, 2},
	{"crossfade", "in", 1, 40}, {"crossfade", "ctrlin", 41, 60},
};
std::string PinKind(const std::string &type, int pin)
{
	for (const PinRange &p : kPins)
		if (type == p.type && pin >= p.first && pin <= p.last) return p.kind;
	return "";
}

enum { kFlagVolume = 1, kFlagPan = 2, kFlagOnStop = 8, kFlagNearest = 0x20 };   // a channel's InitFlags

} // namespace

bool GraphValue::To(Kind k, GraphValue &out) const   // VariantChangeTypeEx
{
	if (k == kind) {
		out = *this;
		return true;
	}
	GraphValue r;
	r.kind = k;
	if (k == Str) {
		if (kind == None) return false;
		char b[40];
		std::snprintf(b, sizeof b, num == std::floor(num) && std::fabs(num) < 1e15 ? "%.0f" : "%g", num);
		r.str = b;
	} else {
		double v = num;
		if (kind == None || (kind == Str && !Number(str, v))) return false;
		if (k == Int) v = std::nearbyint(v);
		r.num = k == Bool ? (v != 0 ? -1 : 0) : v;
	}
	out = r;
	return true;
}

MusicGraph::MusicGraph(Mixer &mixer, LoadFn load, uint32_t seed) : m_mixer(mixer), m_load(std::move(load)), m_seed(seed) {}

// ================================================================ reading the file (0x452fa7, 0x454763, 0x454978, 0x45d865, 0x45da2e)
bool MusicGraph::Fail(std::string *why, const std::string &t)
{
	if (why) *why = t;
	m_nodes.clear();
	m_inputs.clear();
	m_events.clear();
	m_connections = m_records = 0;
	return false;
}

bool MusicGraph::Read(const std::string &html, std::string *why)
{
	Fail(nullptr, "");
	size_t at = FindNoCase(html, "<object", 0);
	size_t cls = at == std::string::npos ? at : FindNoCase(html, "clsid:1E9CB887-EAAF-11D1-A3BF-0060B0C2587C", at);
	size_t end = cls == std::string::npos ? cls : FindNoCase(html, "</object>", cls);
	if (end == std::string::npos) return Fail(why, "no media graph object");
	std::map<std::string, std::string> bag;
	for (size_t p = cls; (p = FindNoCase(html, "<param", p)) != std::string::npos && p < end;) {
		p += 6;
		std::map<std::string, std::string> attr;
		while (p < end && html[p] != '>') {   // name="value"; a value may hold '>'
			size_t eq = html.find_first_of("=>", p);
			if (eq == std::string::npos || html[eq] == '>') { p = eq == std::string::npos ? end : eq; break; }
			std::string key = Lower(Trim(html.substr(p, eq - p)));
			size_t q = html.find('"', eq), q2 = q == std::string::npos ? q : html.find('"', q + 1);
			if (q2 == std::string::npos || q2 > end) return Fail(why, "a PARAM is cut off");
			attr[key] = html.substr(q + 1, q2 - q - 1);
			p = q2 + 1;
		}
		if (attr.count("name")) bag[Lower(attr["name"])] = attr["value"];
	}
	auto item = [&](const char *what, int k) -> const std::string * {
		auto it = bag.find(std::string(what) + "(" + std::to_string(k) + ")");
		return it == bag.end() ? nullptr : &it->second;
	};
	for (int k = 1; const std::string *s = item("nodes", k); k++) {
		Node n;
		if (!ReadNode(*s, n)) return Fail(why, "node " + std::to_string(k) + " is not understood");
		n.random = m_seed + (uint32_t)k * 7919u;
		m_nodes.push_back(n);
	}
	for (int k = 1; const std::string *s = item("connections", k); k++, m_connections++)
		if (!Connect(*s)) return Fail(why, "connection " + std::to_string(k) + " is not understood");
	for (int k = 1; const std::string *s = item("inputs", k); k++) {   // 0,Name,,type,first value
		std::vector<std::string> f = Split(Decode(*s), ',');
		double kind;
		Input in;
		GraphValue v;
		if (f.size() != 5 || Trim(f[0]) != "0" || !Number(f[3], kind) || (kind != 3 && kind != 8 && kind != 11) || !Term(Decode(f[4]), v) ||
			!v.To((GraphValue::Kind)(int)kind, in.value))
			return Fail(why, "input " + std::to_string(k) + " is not understood");
		in.name = Decode(f[1]);
		m_inputs.push_back(in);
	}
	for (int k = 1; const std::string *s = item("events", k); k++) {
		Event e;
		if (!ReadEvent(*s, e)) return Fail(why, "event " + std::to_string(k) + " is not understood");
		m_events.push_back(e);
	}
	if (m_nodes.empty() || m_inputs.empty() || m_events.empty()) return Fail(why, "the media graph is empty");
	return true;
}

bool MusicGraph::ReadNode(const std::string &s, Node &n)   // Type[,Key:Value]*
{
	std::vector<std::string> f = Split(s, ',');
	n.type = Lower(Trim(f[0]));
	if (PinKind(n.type, 1).empty()) return false;
	for (size_t i = 1; i < f.size(); i++) {
		size_t c = f[i].find(':');
		if (c == std::string::npos) return false;
		n.props[Lower(Trim(f[i].substr(0, c)))] = Trim(f[i].substr(c + 1));
	}
	auto text = [&](const char *key) { auto it = n.props.find(key); return it == n.props.end() ? std::string() : it->second; };
	bool ok = true;
	auto number = [&](const char *key, double def) {
		auto it = n.props.find(key);
		double v = def;
		if (it != n.props.end() && !Number(it->second, v)) ok = false;
		return v;
	};
	n.name = text("name");
	if (n.type == "channel") {
		n.tracks = (int)number("tracks", 2);
		n.flags = (int)number("initflags", 0);
		n.volume = std::max(0.0f, (float)number("volume", 1));
		n.pan = std::clamp((float)number("pan", 0), -1.0f, 1.0f);
		n.mute = number("mute", 0) != 0;
		if (n.volume > 1 || number("samplerate", kRate) != kRate) return false;
	} else if (n.type == "crossfade") {
		n.tracks = (int)number("tracks", 2);
		n.flags = (int)number("initflags", 0);
		n.factor = (float)number("volumefactor", 1);
		float interval = (float)number("timerinterval", 0.1);
		if (!(interval >= 0.01f && interval < 1000) || !(n.factor >= 0 && n.factor <= 1) || number("samplerate", kRate) != kRate) return false;
		n.tickMs = (int)(interval * 1000.0f);
	} else if (n.type == "urlwav") {
		n.url = text("url");
	} else if (n.type == "loop") {
		n.index = (int)number("iterations", 0);
	} else {
		for (int k = 1; n.props.count("urls(" + std::to_string(k) + ")"); k++) {
			n.urls.push_back(text(("urls(" + std::to_string(k) + ")").c_str()));
			n.weights.push_back((float)number(("weights(" + std::to_string(k) + ")").c_str(), 0));
		}
		n.pickOnLoad = number("selectrandomurl", 0) != 0;
		n.pickOnActivate = number("randomizeonactivate", 0) != 0;
	}
	return ok && (n.tracks == 1 || n.tracks == 2);
}

bool MusicGraph::Connect(const std::string &s)   // a:b-c:d = node a's pin b to node c's pin d, either way round
{
	int v[4], k = 0;
	for (const std::string &side : Split(s, '-')) {
		std::vector<std::string> f = Split(side, ':');
		double a, b;
		if (k > 2 || f.size() != 2 || !Number(f[0], a) || !Number(f[1], b) || !(a >= 1 && a <= 9999 && b >= 1 && b <= 9999)) return false;
		v[k++] = (int)a;
		v[k++] = (int)b;
	}
	if (k != 4 || v[0] > (int)m_nodes.size() || v[2] > (int)m_nodes.size()) return false;
	std::string p = PinKind(m_nodes[v[0] - 1].type, v[1]), q = PinKind(m_nodes[v[2] - 1].type, v[3]);
	if (p == "out" || p == "ctrlout") {
		std::swap(p, q);
		std::swap(v[0], v[2]);
		std::swap(v[1], v[3]);
	}
	if (p == "in" && q == "out") return m_nodes[v[0] - 1].wavIn.emplace(v[1], v[2] - 1).second;
	if (p == "ctrlin" && q == "ctrlout" && m_nodes[v[0] - 1].type == "urlwav") {
		m_nodes[v[2] - 1].target = v[0] - 1;
		return true;
	}
	return false;
}

bool MusicGraph::ReadEvent(const std::string &s, Event &e)   // 0,T,,trigger and then A,,action | CB,,condition | CE
{
	std::vector<std::string> f = Split(s, ',');
	if (f.size() < 4 || Trim(f[0]) != "0" || f[1] != "T") return false;
	std::string t = Trim(Decode(f[3]));
	if (t.size() < 3 || t[1] != ':' || (t[0] != 'S' && t[0] != 'R')) return false;
	e.input = t[0] == 'S';
	e.trigger = Trim(t.substr(2));
	std::vector<std::vector<Record> *> open{&e.body};
	for (size_t i = 4; i < f.size();) {
		m_records++;
		if (f[i] == "CE") {
			if (open.size() == 1) return false;
			open.pop_back();
			i++;
			continue;
		}
		bool cond = f[i] == "CB";
		if ((!cond && f[i] != "A") || i + 2 >= f.size() || open.size() > 40) return false;
		open.back()->push_back(Record{cond ? 'C' : 'A', Decode(f[i + 2]), {}});
		if (cond) open.push_back(&open.back()->back().body);
		i += 3;
	}
	return open.size() == 1;
}

MusicGraph::Counts MusicGraph::Size() const { return {m_nodes.size(), m_connections, m_inputs.size(), m_events.size(), m_records}; }

MusicGraph::Input *MusicGraph::FindInput(const std::string &name)
{
	for (Input &i : m_inputs)
		if (Same(i.name, name)) return &i;
	return nullptr;
}

int MusicGraph::FindNode(const std::string &name) const
{
	for (size_t i = 0; i < m_nodes.size(); i++)
		if (!m_nodes[i].name.empty() && Same(m_nodes[i].name, name)) return (int)i;
	return -1;
}

// ================================================================ the script
bool MusicGraph::SetInput(const std::string &name, const GraphValue &v)   // 0x45ed13
{
	Input *i = FindInput(name);
	if (!i || !v.To(i->value.kind, i->value)) return false;
	Fire(true, i->name);
	return true;
}

bool MusicGraph::GetInput(const std::string &name, GraphValue &v) const
{
	const Input *i = const_cast<MusicGraph *>(this)->FindInput(name);
	if (i) v = i->value;
	return i != nullptr;
}

void MusicGraph::Fire(bool input, const std::string &trigger)   // QueueInputChange 0x45eb4b, QueueNodeEvent 0x45ebd1, DrainEventQueue 0x45ea67
{
	m_queue.push_back({input, trigger, m_stack});
	if (m_draining) return;   // the outer call goes on with the queue
	m_draining = true;
	while (!m_queue.empty()) {
		Fired f = m_queue.front();
		m_queue.pop_front();
		m_stack = f.stack;
		// first every condition, then the actions of all events that fire, in the file's order (CollectActions 0x45e720)
		std::vector<std::pair<int, std::vector<const std::string *>>> run;
		for (size_t i = 0; i < m_events.size(); i++) {
			const Event &e = m_events[i];
			if (e.input != f.input || !Same(e.trigger, f.trigger) || std::count(m_stack.begin(), m_stack.end(), (int)i)) continue;
			run.emplace_back((int)i, std::vector<const std::string *>());
			Collect(e.body, run.back().second);
		}
		for (auto &r : run)
			for (const std::string *a : r.second) {
				m_stack.push_back(r.first);
				Action(*a);   // (an action that fails is passed over)
				m_stack.pop_back();
			}
	}
	m_stack.clear();
	m_draining = false;
}

void MusicGraph::Collect(const std::vector<Record> &body, std::vector<const std::string *> &out)
{
	for (const Record &r : body) {
		if (r.kind == 'A') out.push_back(&r.text);
		else if (Condition(r.text)) Collect(r.body, out);
	}
}

namespace {
// `text` cut at the relations outside quotes: term, relation, term [, relation, term]
std::vector<std::string> CutRelations(const std::string &s)
{
	std::vector<std::string> v(1);
	bool quoted = false;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '"') quoted = !quoted;
		if (!quoted && (s[i] == '=' || s[i] == '<' || s[i] == '>')) {
			std::string op(1, s[i]);
			if (s[i] != '=' && i + 1 < s.size() && (s[i + 1] == '=' || (s[i] == '<' && s[i + 1] == '>'))) op += s[++i];
			v.push_back(op);
			v.emplace_back();
		} else v.back() += s[i];
	}
	return v;
}
} // namespace

bool MusicGraph::Condition(const std::string &text)   // each relation compares the FIRST term (0x45e1e0, 0x45e4ce)
{
	std::vector<std::string> t = CutRelations(text);
	GraphValue a, b;
	if (t.size() < 3 || !Term(t[0], a)) return false;
	for (size_t i = 1; i + 1 < t.size(); i += 2) {
		if (!Term(t[i + 1], b) || !b.To(a.kind, b)) return false;
		int c;
		if (a.kind == GraphValue::Str) c = Lower(a.str).compare(Lower(b.str));
		else c = a.num < b.num ? -1 : a.num > b.num;
		const std::string &op = t[i];
		if (!(op == "=" ? c == 0 : op == "<>" ? c != 0 : op == "<" ? c < 0 : op == ">" ? c > 0 : op == "<=" ? c <= 0 : c >= 0)) return false;
	}
	return true;
}

bool MusicGraph::Term(const std::string &text, GraphValue &v)   // a string, a number or an input
{
	std::string s = Trim(text);
	if (s.size() >= 2 && s[0] == '"' && s.back() == '"') {
		v = GraphValue::S(s.substr(1, s.size() - 2));
		return true;
	}
	double d;
	if (Number(s, d)) {
		v.kind = s.find('.') == std::string::npos ? GraphValue::Int : GraphValue::Real;
		v.num = d;
		v.str.clear();
		return true;
	}
	return GetInput(s, v);
}

bool MusicGraph::Action(const std::string &text)   // Input=v | Node.Property=v | Node.Method(...)
{
	size_t eq = std::string::npos, par = std::string::npos;
	bool quoted = false;
	for (size_t i = 0; i < text.size() && eq == std::string::npos && par == std::string::npos; i++) {
		if (text[i] == '"') quoted = !quoted;
		else if (!quoted && text[i] == '=') eq = i;
		else if (!quoted && text[i] == '(') par = i;
	}
	std::string left = Trim(text.substr(0, std::min(eq, par)));
	size_t dot = left.find('.');
	if (eq != std::string::npos) {
		GraphValue v;
		if (!Term(text.substr(eq + 1), v)) return false;
		if (dot == std::string::npos) return SetInput(left, v);   // AssignInput 0x45e8ab
		int n = FindNode(left.substr(0, dot));
		return n >= 0 && Put(m_nodes[(size_t)n], Lower(left.substr(dot + 1)), v);
	}
	size_t close = text.rfind(')');
	if (dot == std::string::npos || par == std::string::npos || close == std::string::npos || close < par) return false;
	std::vector<GraphValue> args;
	std::string inside = text.substr(par + 1, close - par - 1);
	if (!Trim(inside).empty())
		for (const std::string &a : Split(inside, ',')) {
			args.emplace_back();
			if (!Term(a, args.back())) return false;
		}
	int n = FindNode(left.substr(0, dot));
	return n >= 0 && Call(m_nodes[(size_t)n], Lower(left.substr(dot + 1)), args);
}

// ================================================================ the nodes
bool MusicGraph::Put(Node &n, const std::string &prop, const GraphValue &v)
{
	GraphValue r;
	auto real = [&](float &out) {
		if (!v.To(GraphValue::Real, r)) return false;
		out = (float)r.num;
		return true;
	};
	if (n.type == "channel") {   // 0x459185 ff.
		float f;
		if (prop == "volume") {
			if (!real(f) || !(n.flags & kFlagVolume) || f > 1) return false;
			n.volume = std::max(f, 0.0f);
			m_mixer.SetVolume(n.voice, VolumeToMb(n.volume));
			return true;
		}
		if (prop == "mute") {
			if (!v.To(GraphValue::Bool, r) || !(n.flags & kFlagVolume)) return false;
			n.mute = r.num != 0;
			m_mixer.SetMute(n.voice, n.mute);
			return true;
		}
	} else if (n.type == "crossfade" && prop == "volumefactor") {   // at once, with the scale the last fade left (ApplyVolumeFactor 0x4492e0)
		float f;
		if (!real(f) || f < 0 || f > 1) return false;
		n.factor = f;
		for (Node::Fade &c : n.fades) SetFadeVolume(n, c, c.cur);
		return true;
	} else if (n.type == "urlwav" && prop == "url") {
		return v.kind == GraphValue::Str && PutUrl(n, v.str);
	} else if (n.type == "urlcollection" && prop == "index") {   // 0x449b28 case 4
		if (!v.To(GraphValue::Int, r) || r.num < 1 || r.num > (double)n.urls.size() || n.target < 0) return false;
		if (!PutUrl(m_nodes[(size_t)n.target], n.urls[(size_t)r.num - 1])) return false;
		n.index = (int)r.num;
		return true;
	}
	return false;
}

bool MusicGraph::Call(Node &n, const std::string &method, const std::vector<GraphValue> &args)
{
	int self = (int)(&n - m_nodes.data());
	if (n.type == "channel") {
		if (method == "play") return Play(self);
		if (method == "stop") {
			StopChannel(self, false);
			return true;
		}
	} else if (n.type == "crossfade") {
		if (method == "stop") {
			StopFades(n);
			return true;
		}
		if (method == "fadeto" && !args.empty() && args.size() <= 3) {   // FadeTo(Index, Time = 0.75, Volume = 1.0) 0x448b9b
			GraphValue i, t, v;
			t.kind = v.kind = GraphValue::Real;
			t.num = 0.75;
			v.num = 1;
			if (!args[0].To(GraphValue::Int, i) || (args.size() > 1 && !args[1].To(GraphValue::Real, t)) || (args.size() > 2 && !args[2].To(GraphValue::Real, v)))
				return false;
			if (!(v.num >= 0 && v.num <= 1)) return false;
			FadeTo(n, (int)i.num, (float)t.num, (float)v.num);
			return true;
		}
	} else if (method == "loadmedia") {
		Node *w = &n;
		if (n.type == "urlcollection") {
			if (n.target < 0) return false;
			if (n.pickOnLoad) {
				if (!Pick(n)) return false;
			} else if (n.index == 0) {
				n.index = 1;
				if (n.urls.empty() || !PutUrl(m_nodes[(size_t)n.target], n.urls[0])) return false;
			}
			w = &m_nodes[(size_t)n.target];
		}
		if (w->type != "urlwav" || w->active) return false;   // a file that is playing is not touched (0x44b3dc)
		// (called without an argument the original read the file later, when it was first played; the port reads it here: never while it mixes)
		if (!w->wave) w->wave = m_load(Path(w->url));
		return w->wave != nullptr;
	}
	return false;
}

std::string MusicGraph::Path(const std::string &url) const   // 0x450f42
{
	std::string r;
	for (size_t i = 0; i < url.size();) {
		size_t e = url.compare(i, 2, "$(") ? std::string::npos : url.find(')', i);
		GraphValue v;
		if (e != std::string::npos && GetInput(url.substr(i + 2, e - i - 2), v) && v.To(GraphValue::Str, v)) {
			r += v.str;
			i = e + 1;
		} else r += url[i++];
	}
	return r;
}

bool MusicGraph::PutUrl(Node &w, const std::string &url)
{
	if (w.active) return false;   // the old music goes on
	if (w.url != url) w.wave.reset();
	w.url = url;
	return true;
}

bool MusicGraph::Pick(Node &c)   // SelectRandom 0x449f8d
{
	if (c.urls.empty() || c.target < 0) return false;
	auto next = [&] {
		c.random = c.random * 214013u + 2531011u;
		return (int)(c.random >> 16 & 0x7fff);
	};
	float sum = 0;
	for (float w : c.weights) sum += w;
	size_t i = 0;
	if (sum < 0.01f) i = (size_t)next() % c.urls.size();
	else {
		float at = (float)next() / 32767.0f * sum, to = c.weights[0];
		while (to < at && i + 1 < c.urls.size()) to += c.weights[++i];
	}
	if (!PutUrl(m_nodes[(size_t)c.target], c.urls[i])) return false;
	c.index = (int)i + 1;
	return true;
}

bool MusicGraph::Source(int node, int &wav, int64_t &plays) const   // the chain above an input: Loop ... Loop, URLWav
{
	plays = 1;
	for (size_t depth = 0; depth <= m_nodes.size(); depth++) {
		const Node &n = m_nodes[(size_t)node];
		if (n.type == "urlwav") {
			wav = node;
			return true;
		}
		auto it = n.wavIn.find(1);
		if (n.type != "loop" || it == n.wavIn.end()) return false;
		if (n.index < 0 || plays == kNever) plays = kNever;   // Iterations: that many MORE plays; -1 without end (0x44a78a)
		else plays = std::min<int64_t>(plays * ((int64_t)n.index + 1), 1000000000);
		node = it->second;
	}
	return false;
}

bool MusicGraph::Hold(int node, VoiceSpec &spec, int &wav)
{
	if (!Source(node, wav, spec.plays)) return false;
	Node &w = m_nodes[(size_t)wav];
	if (!w.active) {
		for (Node &c : m_nodes)   // OnBeforeActivate
			if (c.type == "urlcollection" && c.target == wav && c.pickOnLoad && c.pickOnActivate) Pick(c);
		if (!w.wave) w.wave = m_load(Path(w.url));
	}
	if (!w.wave) return false;
	w.active++;
	spec.wave = w.wave;
	return true;
}

void MusicGraph::Release(int wav)
{
	if (wav >= 0 && m_nodes[(size_t)wav].active > 0) m_nodes[(size_t)wav].active--;
}

bool MusicGraph::Play(int node)   // 0x458ea7
{
	Node &n = m_nodes[(size_t)node];
	if (n.voice) return true;
	auto in = n.wavIn.find(1);
	VoiceSpec s;
	int wav = -1;
	if (in == n.wavIn.end() || !Hold(in->second, s, wav)) return false;
	s.tracks = n.tracks;
	s.linear = !(n.flags & kFlagNearest);
	s.volumeMb = VolumeToMb(n.volume);
	s.panMb = PanToMb(n.pan);
	s.mute = n.mute;
	n.voice = m_mixer.Start(s, n.name + " " + m_nodes[(size_t)wav].url);
	n.held = wav;
	return true;
}

void MusicGraph::StopChannel(int node, bool ended)
{
	Node &n = m_nodes[(size_t)node];
	if (!n.voice) return;
	if (!ended) m_mixer.Stop(n.voice);
	n.voice = 0;
	Release(n.held);
	n.held = -1;
	if (n.flags & kFlagOnStop) Fire(false, n.name + ".OnStop");
}

// ---------------------------------------------------------------- CrossFade (0x448c73 .. 0x449576)
void MusicGraph::SetFadeVolume(Node &n, Node::Fade &f, float v)
{
	f.cur = v;
	m_mixer.SetVolume(f.voice, VolumeToMb(n.factor * v, n.scale));
}

void MusicGraph::FadeTo(Node &n, int pin, float seconds, float volume)
{
	n.fadeMs = seconds < 0.75f ? 0 : (int)(std::min(seconds, 100000.0f) * 1000.0f);
	if (pin < 1 || pin > 40) return StartFade(n, 0);
	for (Node::Fade &f : n.fades)
		if (f.pin == pin) {
			f.from = f.cur;
			f.to = volume;
			return StartFade(n, pin);
		}
	auto in = n.wavIn.find(pin);
	if (in == n.wavIn.end()) return;
	VoiceSpec s;
	Node::Fade f{pin, 0, -1, false, 0, 0, 0, volume};
	// PORT: a music file that is missing or damaged. The original left the old music running at that point; here it ends as if the new one
	// played: what sounds fades out, what was about to start does not
	if (!Hold(in->second, s, f.held)) {
		for (size_t i = n.fades.size(); i-- > 0;)
			if (!n.fades[i].active) {
				m_mixer.Stop(n.fades[i].voice);
				Release(n.fades[i].held);
				n.fades.erase(n.fades.begin() + (ptrdiff_t)i);
			}
		return StartFade(n, 0);
	}
	s.tracks = n.tracks;
	s.linear = !(n.flags & kFlagNearest);
	s.volumeMb = VolumeToMb(0, n.scale);
	f.voice = m_mixer.Start(s, n.name + " " + m_nodes[(size_t)f.held].url);
	f.started = m_mixer.Now();
	n.fades.push_back(f);   // its fade starts when it has begun to play (Tick)
}

void MusicGraph::StartFade(Node &n, int pin)   // 0x448d57: every other sounding voice fades out
{
	n.scale = 100;
	for (Node::Fade &f : n.fades)
		if (f.pin != pin && f.active) {
			f.from = f.cur;
			f.to = 0;
			n.scale = 50;
		}
	n.fadeStart = m_mixer.Now();
	n.nextTick = n.fadeMs ? n.fadeStart + MsToFrames(std::min(n.tickMs, n.fadeMs)) : n.fadeStart;
	if (!n.fadeMs) FadeStep(n);
}

void MusicGraph::FadeStep(Node &n)   // OnTimer 0x448e27
{
	int64_t t = m_mixer.Now() - n.fadeStart, end = MsToFrames(n.fadeMs);
	for (Node::Fade &f : n.fades)
		if (f.active) SetFadeVolume(n, f, t >= end ? f.to : (float)((double)f.from + (double)(f.to - f.from) * (double)t * 1000.0 / kRate / n.fadeMs));
	for (size_t i = 0; i < n.fades.size();) {
		Node::Fade f = n.fades[i];
		if (!f.active || f.to != 0 || f.cur != 0) {
			i++;
			continue;
		}
		m_mixer.Stop(f.voice);
		Release(f.held);
		n.fades.erase(n.fades.begin() + (ptrdiff_t)i);
	}
	if (t >= end) n.nextTick = kNever;
	else
		while (n.nextTick <= m_mixer.Now()) n.nextTick = std::min(n.nextTick + MsToFrames(n.tickMs), n.fadeStart + end);
}

void MusicGraph::StopFades(Node &n)   // 0x448c25
{
	n.nextTick = kNever;
	for (Node::Fade &f : n.fades) {
		m_mixer.Stop(f.voice);
		Release(f.held);
	}
	n.fades.clear();
}

int64_t MusicGraph::NextTime() const
{
	int64_t t = kNever;
	for (const Node &n : m_nodes) {
		t = std::min(t, n.nextTick);
		for (const Node::Fade &f : n.fades)
			if (!f.active) t = std::min(t, f.started + 1);
	}
	return t;
}

void MusicGraph::Tick()
{
	int64_t now = m_mixer.Now();
	for (Node &n : m_nodes) {
		if (n.type != "crossfade") continue;
		for (size_t i = 0; i < n.fades.size(); i++)   // OnStarted 0x449576 (no voice leaves here: a voice at its target 0 waits for the step)
			if (!n.fades[i].active && now > n.fades[i].started) {
				n.fades[i].active = true;
				int pin = n.fades[i].pin;
				StartFade(n, pin);
				i = (size_t)-1;   // (an immediate fade may have taken voices away)
			}
		if (n.nextTick <= now) FadeStep(n);
	}
}

bool MusicGraph::VoiceEnded(int voice)
{
	for (size_t i = 0; i < m_nodes.size(); i++) {
		Node &n = m_nodes[i];
		if (n.type == "channel" && n.voice == voice) {
			StopChannel((int)i, true);
			return true;
		}
		for (size_t k = 0; k < n.fades.size(); k++)   // OnPosition 0x449590 (an input without an endless loop)
			if (n.fades[k].voice == voice) {
				Release(n.fades[k].held);
				n.fades.erase(n.fades.begin() + (ptrdiff_t)k);
				return true;
			}
	}
	return false;
}

void MusicGraph::Preload()
{
	std::vector<bool> chosen(m_nodes.size());   // those a collection sets are read when it does
	for (const Node &n : m_nodes)
		if (n.target >= 0) chosen[(size_t)n.target] = true;
	for (size_t i = 0; i < m_nodes.size(); i++)
		if (m_nodes[i].type == "urlwav" && !chosen[i] && !m_nodes[i].wave) m_nodes[i].wave = m_load(Path(m_nodes[i].url));
}

} // namespace audio
} // namespace pb
