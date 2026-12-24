// evlog.cpp -- EVT1: the event log's writer (pb/evlog.h, docs/EVENT_LOG.md). PORT test hook: reads the game's state, changes
// nothing the game reads. The rebuilt exe's hook (src_test/testhook.cpp, th_ev*) writes the same lines.
#include "pb/evlog.h"
#include "pb/focuspoint.h"
#include "pb/game_state.h"
#include "pb/imagehole.h"
// PORT-FF begin (M29)
#include "pb/findfill.h"
// PORT-FF end
#include "pb/jessestrips.h"   // ---- LANE JS (PORT-JS, M31): one line
// LANE IL (PORT-IL, M33) BEGIN
#include "pb/interlock.h"
// LANE IL (PORT-IL, M33) END
#include "pb/lambchops.h"
#include "pb/os_files.h"
// PORT-OL begin
#include "pb/outerlayer.h"
// PORT-OL end
#include "pb/overlap.h"
#include "pb/rotascope.h"
#include "pb/ui.h"
#include "pb/wad.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <sstream>
#include <typeinfo>
#include <vector>

namespace pb {
namespace evlog {

int g_level = 0;

using namespace pbwin;

namespace {

std::FILE *g_file = nullptr;
long g_seq = 0;
bool g_started = false;
DWORD g_t0 = 0, g_anchorT = 0;
int g_anchorLine = 0;
StateWriter g_puzzle = nullptr;

struct CtlState { const char *cls; std::vector<int> v; };
std::map<unsigned, CtlState> g_ctl;
bool g_ctlBase = false;

struct FileState { uintmax_t size = 0; int64_t mtime = 0; std::string sig; };
std::map<std::string, FileState> g_files;
bool g_fileBase = false;

std::string g_game;
bool g_gameBase = false;
std::vector<std::string> g_pz;
bool g_pzAny = false;

uint32_t Crc32(const uint8_t *p, size_t n)
{
	uint32_t c = 0xffffffffu;
	for (size_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
	}
	return ~c;
}

// EVT2: the structural summary of a player archive (the hook's th_wadsum; pb/wad.h's format): every used directory slot from the
// root block on as `path length isdir\n`, in slot order (a directory's entries follow it, its path + "/"); `SIZE entries N tree CRC`
void WadWalk(const std::vector<uint8_t> &b, uint32_t blk, const std::string &prefix, int depth, std::string &text, int &n, int &steps)
{
	auto le = [&](size_t o) { return (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; };
	uint32_t nb = (uint32_t)(b.size() / 0x400);
	while (blk && blk < nb && depth < 16 && ++steps < 4096) {
		size_t d = (size_t)blk * 0x400;
		for (int s = 0; s < 12; s++) {
			size_t e = d + 4 + (size_t)s * 0x55;
			if (b[e + 0x54]) continue;   // a free slot
			std::string path = prefix;
			for (int k = 0; k < 0x40 && b[e + k] && path.size() < 297; k++) path += (char)b[e + k];
			text += path + " " + std::to_string(le(e + 0x4c)) + " " + std::to_string(le(e + 0x50) & 1) + "\n";
			n++;
			if (le(e + 0x50) & 1) WadWalk(b, le(e + 0x44), path + "/", depth + 1, text, n, steps);
		}
		blk = le(d);
	}
}

std::string WadSummary(const std::vector<uint8_t> &b)
{
	if (b.size() < 0x400) return std::to_string(b.size()) + " short";
	std::string text;
	int n = 0, steps = 0;
	uint32_t root = (uint32_t)b[0x10] | (uint32_t)b[0x11] << 8 | (uint32_t)b[0x12] << 16 | (uint32_t)b[0x13] << 24;
	WadWalk(b, root, "", 0, text, n, steps);
	char t[64];
	std::snprintf(t, sizeof t, "%zu entries %d tree %08x", b.size(), n, Crc32((const uint8_t *)text.data(), text.size()));
	return t;
}

std::string Lower(std::string s)
{
	for (char &c : s)
		if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
	return s;
}

// the six screen.dat classes, by the object's exact type (the hook reads the exe object's RTTI name)
const char *ClassOf(CScreenObject *o)
{
	const std::type_info &t = typeid(*o);
	if (t == typeid(CButton)) return "CButton";
	if (t == typeid(CBitmap)) return "CBitmap";
	if (t == typeid(CText)) return "CText";
	if (t == typeid(CHotSpot)) return "CHotSpot";
	if (t == typeid(CListBox)) return "CListBox";
	if (t == typeid(CEditBox)) return "CEditBox";
	return nullptr;
}

const char *const kButtonFields[] = {"shown", "hover", "track", "checked", "pressed", "selected", "disabled", "focused"};
const char *const kListFields[] = {"shown", "sel", "hot", "press", "rows", "crc"};

// PORT13 (the hook's th_listsum): a list box's content. One line `KEY TEXT\n` per row in key order, TEXT by the list's item callback:
// the text callback 0x505af0 (main screen, Save, Load: a name), the gallery's 0x417e40 (the puzzle key itself), the random list's
// 0x43b550 (ListRec: name|path|key), any other `?`; crc = crc32 of the lines (signed decimal), rows = the item count. The measured
// heights stay out (the font's metrics).
void ListSum(CListBox *l, int &rows, int &crc)
{
	std::string text;
	for (auto &kv : l->m_items) {
		const void *d = kv.second.data;
		std::string t;
		if (l->m_callback == TextItemCallback) t = d ? *static_cast<const std::string *>(d) : std::string();
		else if (l->m_callback == GalleryItemCallback()) t = std::to_string((uint32_t)(uintptr_t)d);
		else if (l->m_callback == ListItemCallback) {
			const ListRec *r = static_cast<const ListRec *>(d);
			t = r ? r->name + "|" + r->path + "|" + std::to_string(r->key) : std::string("||0");
		} else t = "?";
		text += std::to_string(kv.first) + " " + t + "\n";
	}
	rows = (int)l->m_items.size();
	crc = (int)Crc32((const uint8_t *)text.data(), text.size());
}

// PORT13 (the hook's th_evstrip): the radio buttons' strips, read at the entry of CButton::Draw 0x501310
struct StripState { unsigned id; const CButton *obj; int dir, reps; };
std::vector<StripState> g_strips;
int StripFrame(const CButton *b, int dir) { return dir == 1 ? b->m_animIn.frame : b->m_animOut.frame; }
void StripEnd(size_t k, const char *where)
{
	const StripState &s = g_strips[k];
	EmitAt("strip", where, std::to_string(s.id) + " end " + std::to_string(s.dir) + " " + std::to_string(StripFrame(s.obj, s.dir)) + " " +
		std::to_string(s.reps));
	g_strips[k] = g_strips.back();
	g_strips.pop_back();
}
void PollStrips()
{
	ScreenFramework &f = FW();
	for (size_t k = 0; k < g_strips.size();) {
		auto it = f.objects.find(g_strips[k].id);
		if (it == f.objects.end() || it->second.get() != g_strips[k].obj) {
			g_strips[k] = g_strips.back();
			g_strips.pop_back();
			continue;
		}
		if (!g_strips[k].obj->m_bAnimating) {
			StripEnd(k, "idle");
			continue;
		}
		k++;
	}
}
// PORT14: the fly-outs in flight (FlyoutTick)
struct FlyState { const void *scr = nullptr; bool open = false; int reps = 0; };
FlyState g_fly[2];   // 0 the token (states 9 / 10), 1 the hint (5 / 6)
const char *const kSpotFields[] = {"shown", "pressed"};
const char *const kPlainFields[] = {"shown"};

std::vector<int> FieldsOf(CScreenObject *o, const char *cls, const char *const **names)
{
	std::vector<int> v{o->m_bShown ? 1 : 0};
	if (cls[1] == 'B' && cls[2] == 'u') {   // CButton: +0x2d8 .. +0x2e0
		CButton *b = static_cast<CButton *>(o);
		v.insert(v.end(), {b->m_bHover ? 1 : 0, b->m_bTracking ? 1 : 0, b->f2da ? 1 : 0, b->m_bPressedLook ? 1 : 0, b->m_bSelected ? 1 : 0,
			b->f2dd ? 1 : 0, b->m_focusDefined ? (b->m_bFocused ? 1 : 0) : -1});   // EVT2: -1 = `?` (uninitialised in the exe)
		*names = kButtonFields;
	} else if (cls[1] == 'L') {             // CListBox: +0x78, +0x84, +0x88
		CListBox *l = static_cast<CListBox *>(o);
		int rows = 0, crc = 0;
		ListSum(l, rows, crc);   // PORT13
		v.insert(v.end(), {l->m_nSel, l->m_nHot, l->m_pressed, rows, crc});
		*names = kListFields;
	} else if (cls[1] == 'H') {             // CHotSpot: +0x40
		v.push_back(static_cast<CHotSpot *>(o)->f40 ? 1 : 0);
		*names = kSpotFields;
	} else {
		*names = kPlainFields;
	}
	return v;
}

// a field's value; `?` for a CButton's undefined `focused` (field 7; the hook's th_ctlval)
std::string CtlVal(const char *cls, size_t i, int v)
{
	if (cls[1] == 'B' && cls[2] == 'u' && i == 7 && v < 0) return "?";
	return std::to_string(v);
}

void PollControls()
{
	ScreenFramework &f = FW();
	std::map<unsigned, CtlState> now;
	for (auto &kv : f.objects) {
		CScreenObject *o = kv.second.get();
		if (!o) continue;
		const char *cls = ClassOf(o);
		if (!cls) continue;
		const char *const *names = nullptr;
		CtlState s{cls, FieldsOf(o, cls, &names)};
		if (g_ctlBase) {
			auto it = g_ctl.find(kv.first);
			if (it == g_ctl.end()) {
				std::string a = std::to_string(kv.first) + " " + cls + " added";   // with its fields' values (field order)
				for (size_t i = 0; i < s.v.size(); i++) a += " " + CtlVal(cls, i, s.v[i]);
				EmitAt("ctl", "idle", a);
			} else {
				for (size_t i = 0; i < s.v.size() && i < it->second.v.size(); i++)
					if (s.v[i] != it->second.v[i])
						EmitAt("ctl", "idle", std::to_string(kv.first) + " " + cls + " " + names[i] + " " + CtlVal(cls, i, it->second.v[i]) + ">" +
							CtlVal(cls, i, s.v[i]));
			}
		}
		now[kv.first] = std::move(s);
	}
	if (g_ctlBase)
		for (auto &kv : g_ctl)
			if (!now.count(kv.first)) EmitAt("ctl", "idle", std::to_string(kv.first) + " " + kv.second.cls + " removed");
	g_ctl.swap(now);
	g_ctlBase = true;
}

// the watched files of the game folder (exe: the current directory; port: the user root): player files and best times
void PollFiles()
{
	std::map<std::string, FileState> now;
	for (const char *pat : {"*.ply", "*.bly", "besttime.dat"}) {
		std::vector<os::DirEntry> ents;
		if (!os::List("user:", pat, ents)) continue;
		for (const os::DirEntry &e : ents) {
			if (e.isDir) continue;
			std::string name = Lower(e.name);
			os::Resolved r = os::Resolve("user:\\" + e.name);
			std::error_code ec;
			FileState s;
			s.size = std::filesystem::file_size(r.path, ec);
			if (ec) continue;
			s.mtime = (int64_t)std::filesystem::last_write_time(r.path, ec).time_since_epoch().count();
			auto it = g_files.find(name);
			if (it != g_files.end() && it->second.size == s.size && it->second.mtime == s.mtime) {
				now[name] = it->second;
				continue;
			}
			std::vector<uint8_t> data;
			// (not readable now: keep the old record, try again next frame). EVT2: an archive the game holds open writable is not
			// readable for the exe's hook (CDiskFile's share mode 0, WadArchive::HeldOpen): the same here
			if (WadArchive::HeldOpen(r.path.string()) || !os::ReadWhole("user:\\" + e.name, data)) {
				if (it != g_files.end()) now[name] = it->second;
				continue;
			}
			char crc[16];
			std::snprintf(crc, sizeof crc, "%08x", Crc32(data.data(), data.size()));
			// the player archives carry bytes the game leaves undefined (two exe runs differ there): their structural summary (EVT2,
			// WadSummary: the directory tree's names, lengths and kinds); crc for the rest
			bool arch = name.size() > 4 && (name.compare(name.size() - 4, 4, ".ply") == 0 || name.compare(name.size() - 4, 4, ".bly") == 0);
			s.sig = arch ? WadSummary(data) : std::to_string(data.size()) + " " + crc;
			if (g_fileBase && (it == g_files.end() || it->second.sig != s.sig)) EmitAt("file", "idle", Q(name) + " " + s.sig);
			now[name] = s;
		}
	}
	if (g_fileBase)
		for (auto &kv : g_files)
			if (!now.count(kv.first)) EmitAt("file", "idle", Q(kv.first) + " deleted");
	g_files.swap(now);
	g_fileBase = true;
}

void PollGame()
{
	std::string s = "none";
	if (GameState *g = TheApp().game.get())
		s = Q(g->m_name) + " city " + std::to_string(g->m_ed8) + " level " + std::to_string(g->m_nLevel) + " hints " + std::to_string(g->m_nHints) +
			" solved " + std::to_string(g->m_ee4) + " free " + std::to_string(g->m_ee8) + " resume_screen " + std::to_string(g->m_eec) +
			" resume_puzzle " + std::to_string(g->m_ef0) + " dirty " + std::to_string((int)g->m_bDirty);
	if (g_gameBase && s != g_game) EmitAt("game", "idle", s);
	g_game = s;
	g_gameBase = true;
}

void PollPuzzle()
{
	std::vector<std::string> lines;
	std::string t = g_puzzle ? g_puzzle() : PuzzleText(), ln;
	for (char c : t) {
		if (c != '\n') {
			if (c != '\r') ln += c;
			continue;
		}
		// what is not state (the hook cuts the same): Overlap's panels line, the puzzle window's origin on a header line
		if (ln.rfind(" panels ", 0) != 0) {
			size_t w = ln.find(" window o");
			if (w != std::string::npos) ln.erase(w);
			lines.push_back(ln);
		}
		ln.clear();
	}
	if (lines.empty()) {
		if (g_pzAny) EmitAt("pz", "idle", "none");
		g_pzAny = false;
		g_pz.clear();
		return;
	}
	bool all = lines.size() != g_pz.size();
	for (size_t i = 0; i < lines.size(); i++)
		if (all || lines[i] != g_pz[i]) EmitAt("pz", "idle", std::to_string(i) + " " + lines[i]);
	g_pz.swap(lines);
	g_pzAny = true;
}

// the log's time: idle frames x 10 ms (the hook counts its idle frames, not its clock, whose spin steps are the harness's own)
DWORD g_frames = 0;
DWORD Now() { return g_frames * 10; }

} // namespace

bool Open(const std::string &path, int level)
{
	Close();
	g_file = std::fopen(path.c_str(), "wb");
	if (!g_file) return false;
	g_level = level;
	g_seq = 0;
	g_frames = 0;
	g_started = false;
	g_anchorLine = 0;
	g_ctl.clear();
	g_ctlBase = false;
	g_files.clear();
	g_fileBase = false;
	g_gameBase = false;
	g_pz.clear();
	g_pzAny = false;
	g_strips.clear();
	for (FlyState &f : g_fly) f = FlyState();
	return true;
}

void Close()
{
	if (g_file) std::fclose(g_file);
	g_file = nullptr;
	g_level = 0;
}

void Frame() { g_frames++; }

void Start()
{
	if (g_started) return;
	g_started = true;
	g_t0 = Now();
	g_anchorT = g_t0;
}

void Anchor(int scriptLine)
{
	g_anchorLine = scriptLine;
	g_anchorT = g_started ? Now() : 0;
}

void EmitAt(const char *kind, const char *where, const std::string &args)
{
	if (!g_file || !g_level) return;
	DWORD now = Now();
	unsigned long t = g_started ? (unsigned long)(now - g_t0) : 0, rel = g_started ? (unsigned long)(now - g_anchorT) : 0;
	std::fprintf(g_file, "%06ld t=%lu s%d+%lu %s@%s%s%s\n", ++g_seq, t, g_started ? g_anchorLine : 0, rel, kind, where, args.empty() ? "" : " ", args.c_str());
}

void Emit(const char *kind, uint32_t addr, const std::string &args)
{
	char w[16];
	std::snprintf(w, sizeof w, "%06x", addr);
	EmitAt(kind, addr ? w : "idle", args);
}

std::string Q(const std::string &s)
{
	std::string r = "\"";
	for (unsigned char c : s) {
		if (c >= 0x20 && c <= 0x7e && c != '"' && c != '\\') r += (char)c;
		else {
			char b[8];
			std::snprintf(b, sizeof b, "\\x%02x", c);
			r += b;
		}
	}
	return r + "\"";
}

std::string TipText(const std::string &s)   // PORT26 (v8): the hook's th_evtiptext
{
	return std::to_string(s.size()) + " " + Q(s.substr(0, 300));
}

std::string Rc(const RECT &r)
{
	return std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," + std::to_string(r.bottom);
}

std::string Role(HWND h)
{
	ScreenFramework &f = FW();
	if (!h) return "none";
	if (h == f.mainWnd) return "main";
	if (GetWindowLongA(h, GWL_STYLE) & WS_CHILD) return "child";
	if (f.dialogs.count(h)) return "dialog";
	for (CScrDialog *d : f.modal)
		if (d && d->m_hWnd == h) return "dialog";
	return "popup";
}

void PollIdle()
{
	if (!g_level || !g_file || !g_started) return;
	PollStrips();   // PORT13: a strip whose end no Draw saw
	PollControls();
	PollFiles();
	if (g_level >= 2) {
		PollGame();
		PollPuzzle();
	}
}

void StripDraw(const CButton *b)
{
	if (!g_file || !g_level) return;
	int anim = b->m_bAnimating ? 1 : 0, dir = b->m_nAnimDir;
	size_t k = 0;
	for (; k < g_strips.size(); k++)
		if (g_strips[k].obj == b && g_strips[k].id == (unsigned)b->m_nId) break;
	if (k < g_strips.size() && (!anim || g_strips[k].dir != dir)) {
		StripEnd(k, "501310");
		k = g_strips.size();
	}
	if (!anim) return;
	if (k == g_strips.size()) {
		if (g_strips.size() >= 32) return;   // the hook's STRIP_MAX
		g_strips.push_back({(unsigned)b->m_nId, b, dir, 0});
		Emit("strip", 0x501310, std::to_string(b->m_nId) + " start " + std::to_string(dir) + " " + std::to_string(StripFrame(b, dir)) + " " +
			std::to_string(dir == 1 ? b->m_nInFrames : b->m_nOutFrames));
	}
	g_strips[k].reps++;
}

// PORT14 (the hook's th_evflytick; docs/EVENT_LOG.md v5): the reward fly-outs run inside one frame of self-repaints
void FlyoutCall(uint32_t addr, int slot, bool fly, const void *screen, const FlySprite &s)
{
	if (!g_file || !g_level) return;
	Emit("flyout", addr, std::to_string(slot) + " " + (fly ? "1" : "0"));
	// a new call while that kind's flight is open ends it here (the hook's th_evflycall)
	FlyState &f = g_fly[addr == 0x406a40 ? 0 : 1];
	if (!f.open || f.scr != screen) return;
	Emit("flyout", addr, std::string("end ") + (addr == 0x406a40 ? "token" : "hint") + " " + std::to_string((int)s.x) + "," + std::to_string((int)s.y) + " " +
		std::to_string(f.reps));
	f.open = false;
}
void FlyoutTick(const void *screen, int ev, const FlySprite &token, const FlySprite &hint, float secs)
{
	if (!g_file || !g_level) return;
	for (int k = 0; k < 2; k++) {
		bool in = k == 0 ? (ev == 9 || ev == 10) : (ev == 5 || ev == 6);
		const FlySprite &s = k == 0 ? token : hint;
		FlyState &f = g_fly[k];
		const char *kind = k == 0 ? "token" : "hint";
		if (f.open && (f.scr != screen || !in)) {
			if (f.scr == screen)
				Emit("flyout", 0x406e80, std::string("end ") + kind + " " + std::to_string((int)s.x) + "," + std::to_string((int)s.y) + " " +
					std::to_string(f.reps));
			f.open = false;
		}
		if (!in) continue;
		if (!f.open) {
			f.open = true;
			f.scr = screen;
			f.reps = 0;
			Emit("flyout", 0x406e80, std::string("start ") + kind + " " + std::to_string((int)s.x) + "," + std::to_string((int)s.y) + " " +
				std::to_string((int)s.vx) + "," + std::to_string((int)s.vy) + " " + std::to_string((int)((double)secs * 1000000.0)));
		}
		f.reps++;
	}
}

void SetPuzzleWriter(StateWriter w) { g_puzzle = w; }

// th_dumprings (BLD9): the ring board (RotascopeObject +0x168), its configuration, the empty section, the centre's piece and, per cell, the
// piece it shows ("r.c", "C" = the centre's piece, "-" = none), its angles / radii and the middle of its four corners
std::string RingsText()
{
	rota::RotascopeObject *o = rota::Live();
	if (!o || !o->brd) return "";
	rota::RingBoard &b = *o->brd;
	const rota::RingConfig *cfg = b.m_cfg;
	if (!cfg) return "";
	int ns = cfg->nSectors, nr = cfg->nRadii - 1, home = 0, total = 0;
	if (ns < 1 || ns > 8 || nr < 1 || nr > 8) return "rings: bad configuration\n";
	auto name = [&](const rota::CSection *ct) -> std::string {
		if (!ct) return "-";
		if (ct == b.m_centre) return "C";
		for (int k = 0; k < 64; k++)
			if (b.m_cells[k] == ct) return std::to_string(k / 8) + "." + std::to_string(k % 8);
		return "?";
	};
	char ln[300];
	std::string cw = "-";   // the centre's piece: a cell, else "?" (the hook's search covers the cells only)
	if (b.m_centre && b.m_centre->m_pContent) {
		cw = "?";
		for (int k = 0; k < 64; k++)
			if (b.m_cells[k] == b.m_centre->m_pContent) { cw = std::to_string(k / 8) + "." + std::to_string(k % 8); break; }
	}
	std::snprintf(ln, sizeof ln, "rings: sectors %d start %d rings %d empty %d.%d centre shows %s angle %d free-angle %d flags %x strict %d\n", ns,
		cfg->nStartAngle, nr, b.m_selRow, b.m_selCol, cw.c_str(), b.m_centre ? b.m_centre->m_nAngle : 0, b.m_angle, b.m_flags, o->puz.f138);
	std::string t = ln;
	for (int r = 0; r < nr; r++)
		for (int c = 0; c < ns; c++) {
			const rota::CRingSection *s = b.m_cells[r * 8 + c];
			if (!s) continue;
			const rota::CSection *ct = s->m_pContent;
			total++;
			if (ct == s) home++;
			const int *p = &s->m_pts[0][0];
			std::snprintf(ln, sizeof ln, " cell %d.%d shows %s a %d..%d r %d..%d mid %d,%d\n", r, c, name(ct).c_str(), s->m_nA0, s->m_nA1, s->m_nR0,
				s->m_nR1, (p[0] + p[2] + p[4] + p[6]) / 4, (p[1] + p[3] + p[5] + p[7]) / 4);
			t += ln;
		}
	std::snprintf(ln, sizeof ln, "rings: %d of %d cells home\n", home, total);
	return t + ln;
}

// th_dumpfocal (BLD11): the Focus Point record, selection, cursor, flags and every piece's slot / home / state / click point
std::string FocalText()
{
	focus::Globals &g = focus::G();
	focus::FocusPointObject *o = focus::Live();
	std::ostringstream s;
	if (!o) return "";
	RECT wr{0, 0, 0, 0};
	GetWindowRect(o->m_hwndPuzzle, &wr);
	int n = g.rec.count, bx = g.rec.x, by = g.rec.y, home = 0, exact = 0;
	s << "focal: pieces " << n << " board " << bx << "," << by << " " << g.rec.w << "x" << g.rec.h << " mode " << g.rec.mode << " grid "
	  << g.rec.grid << " animate " << g.rec.animate << " selected " << focus::IndexOf(g.selected) << " cursor " << focus::IndexOf(g.cursor)
	  << " animating " << g.animating << " solved " << g.solved << " hintmode " << (g.hintMode ? 1 : 0) << " window origin " << wr.left << ","
	  << wr.top << "\n";
	for (int i = 0; i < n; i++) {
		const focus::Piece *p = g.P(i);
		int ax = p->x - bx, ay = p->y - by;
		bool h = std::abs(ax) - p->sx < 3 && std::abs(ay) - p->sy < 3, e = ax == p->sx && ay == p->sy;
		home += h;
		exact += e;
		s << " piece " << i << " slot " << p->x << "," << p->y << " " << p->w << "x" << p->h << " home " << p->sx << "," << p->sy << " "
		  << p->sw << "x" << p->sh << " state " << p->state << " " << (e ? "exact" : h ? "home" : "away") << " click " << wr.left + p->x + p->w / 2
		  << "," << wr.top + p->y + p->h / 2 << "\n";
	}
	s << "focal: " << home << " of " << n << " pieces home (" << exact << " exact)\n";
	return s.str();
}

// th_dumpoverlap (BLD11): the grid, the pieces, the stacks (bottom .. top), the filled cells
std::string OverlapText()
{
	over::OverlapObject *o = over::Live();
	over::Globals &g = over::G();
	over::GameState *s = g.state;
	if (!o || !s) return "";
	RECT wr{0, 0, 0, 0};
	GetWindowRect(o->m_hwndPuzzle, &wr);
	auto pr = [](const over::Panel *p) {
		RECT r = p ? p->m_rc : RECT{0, 0, 0, 0};
		if (p) for (const over::Panel *q = p->m_parent; q; q = q->m_parent) OffsetRect(&r, q->m_rc.left, q->m_rc.top);
		std::ostringstream t;
		t << r.left << "," << r.top << "," << r.right << "," << r.bottom;
		return t.str();
	};
	std::ostringstream t;
	char fl[16];
	std::snprintf(fl, sizeof fl, "%x", o->m_flags);
	t << "overlap: grid " << s->cols << "x" << s->rows << " cell " << s->cell << " pieces " << s->nPieces << " stacks " << s->nStacks << " held "
	  << s->selected << " placed " << s->placed << " auto " << s->autoCount << " flags " << fl << " hintmode " << (g.hintMode ? 1 : 0)
	  << " window origin " << wr.left << "," << wr.top << "\n";
	t << " panels (puzzle window): grid " << pr(g.grid) << " fish " << pr(g.fish) << " stacks " << pr(g.stacks) << " cursor " << g.cursorPos.x << ","
	  << g.cursorPos.y << "\n";
	for (int i = 0; i < s->nPieces && (size_t)i < s->pieces.size(); i++) {
		const over::Piece &p = s->pieces[(size_t)i];
		t << " piece " << i << " home " << p.x << "," << p.y << " shape " << p.shape << " orient " << p.orient << " rot " << p.rot << " hole " << p.hole
		  << " stack " << p.stack << " id " << p.id << "\n";
	}
	for (int i = 0; i < s->nStacks && i < 8 && (size_t)i < s->stacks.size(); i++) {
		const over::IDeque &q = s->stacks[(size_t)i];
		int cnt = q.Count(), k = q.cnt;
		t << " stack " << i << " count " << cnt << " (bottom .. top):";
		for (int j = 0; q.size > 0 && j < cnt && j < 48; j++) {
			if (++k >= q.size) k = 0;
			t << " " << q.At(k);
		}
		t << "\n";
	}
	if (s->filled && s->cols > 0 && s->cols < 64 && s->rows > 0 && s->rows < 64) {
		int filled = 0;
		for (int j = 0; j < s->rows; j++) {
			std::string row;
			for (int x = 0; x < s->cols; x++) {
				int ix = j * s->cols + x;
				int v = ((uint8_t)s->filled->Byte(ix >> 3) >> (ix & 7)) & 1;
				row += v ? '#' : '.';
				filled += v;
			}
			char ln[100];
			std::snprintf(ln, sizeof ln, " cells %2d %s\n", j, row.c_str());
			t << ln;
		}
		t << "overlap: " << filled << " of " << s->cols * s->rows << " cells filled\n";
	}
	return t.str();
}

// PORT21 (docs/EVENT_LOG.md v7): the hook's th_slstate while a CLambChopsObject is the open puzzle
std::string SlicesText()
{
	LambChopsObject *o = LiveLambChops();
	if (!o || !o->GetBoard()) return "";
	return slices::HookStateText(*o->GetBoard());
}

// PORT27 (docs/EVENT_LOG.md v8): the hook's th_ihstate while a CImageHoleObject is the open puzzle
std::string ImageHoleText()
{
	ih::ImageHoleObject *o = ih::Live();
	if (!o) return "";
	return ih::HookStateText(*o);
}

// ---- LANE JS (PORT-JS, M31) BEGIN
// the REF28 hook's th_jstext(.., 0) while a CJesseStripsObject is the open puzzle (docs/EVENT_LOG_V9_DRAFT_REF28.md)
std::string JesseText()
{
	js::JesseStripsObject *o = js::Live();
	if (!o) return "";
	return js::HookText(*o, false, 0, 0);
}
// ---- LANE JS END

std::string PuzzleText()
{
	std::string t = RingsText();
	if (t.empty()) t = FocalText();
	if (t.empty()) t = OverlapText();
	if (t.empty()) t = SlicesText();
	if (t.empty()) t = ImageHoleText();
	// PORT-FF begin (M29, docs/EVENT_LOG_V9_DRAFT.md 1.1): the hook's th_ffstate while a CFindNFillObject is the open puzzle
	if (t.empty())
		if (ff::FindFillObject *fo = ff::Live()) t = ff::HookStateText(*fo);
	// PORT-FF end
	if (t.empty()) t = JesseText();   // ---- LANE JS (PORT-JS, M31): one line
	// PORT-OL begin
	if (t.empty()) t = OuterLayerText();
	// PORT-OL end
	// LANE IL (PORT-IL, M33) BEGIN: the private hook's th_ilstate (docs/EVENT_LOG_V9_DRAFT_REF29.md 1.1) while a CTrigramsObject is the puzzle
	if (t.empty())
		if (il::InterlockObject *o = il::Live()) t = il::HookStateText(*o, false, 0, 0);
	// LANE IL (PORT-IL, M33) END
	return t;
}

// PORT-OL begin (M30, docs/EVENT_LOG_V9_DRAFT.md 2.1): the hook's th_olstate while a C3DSkinObject is the open puzzle
std::string OuterLayerText()
{
	ol::OuterLayerObject *o = ol::Live();
	if (!o) return "";
	return ol::HookStateText(*o);
}
// PORT-OL end

} // namespace evlog
} // namespace pb
