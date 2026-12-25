// housing_game.cpp -- WID1 (docs/PORT_WIDE.md): the housing's two contacts with the game, version 2 (pb/housing.h):
//  ReadGame: which buttons this screen or puzzle has, which can be pressed at this moment, which never (reads only);
//  StepsOf:  the input the ORIGINAL has for each of them. Keys where the game has a key (the pointer stays where it is, and with it a
//            held Overlap piece), else a click on the game's own button.
// The keys were read out of the port's code of each type (the addresses stand there); tests/wide_suite.py proves each of them against the
// same key, right click, wheel or button pressed by the test's script.
#include "pb/findfill.h"
#include "pb/focuspoint.h"
#include "pb/game_state.h"
#include "pb/housing.h"
#include "pb/story.h"
#include "pb/imagehole.h"
#include "pb/interlock.h"
#include "pb/jessestrips.h"
#include "pb/lambchops.h"
#include "pb/lensbender.h"
#include "pb/media.h"
#include "pb/multi.h"
#include "pb/outerlayer.h"
#include "pb/overlap.h"
#include "pb/puzzle.h"
#include "pb/rotascope.h"
#include "pb/strings.h"
#include "pb/ui.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cstdlib>
#include <array>
#include <map>

namespace pb {
namespace housing {

using namespace pbwin;

namespace {

// the button ID of the open screen as long as it stands there, grey or not
CButton *Any(unsigned id)
{
	CScreen *s = FW().Current();
	if (!s || std::find(s->m_vec0c.begin(), s->m_vec0c.end(), id) == s->m_vec0c.end()) return nullptr;
	CButton *b = dynamic_cast<CButton *>(FW().Obj(id));
	return b && b->m_bShown ? b : nullptr;
}
// the same when it can be pressed now
CButton *Button(unsigned id)
{
	CButton *b = Any(id);
	return b && !b->f2dd ? b : nullptr;
}

// Menu (command 0x36), Back (0x34) and Help (kind 2, or the command 0x131) stand on nearly every screen, under different ids
CButton *NavAny(Cmd c)
{
	CScreen *s = FW().Current();
	if (!s) return nullptr;
	for (unsigned id : s->m_vec0c) {
		CButton *b = Any(id);
		if (!b) continue;
		const uint32_t cmd = b->m_def.cmd, arg = b->m_def.arg;
		if (c == Cmd::Menu ? cmd == 10 && arg == 0x36 : c == Cmd::Back ? cmd == 10 && arg == 0x34 : cmd == 2 || (cmd == 10 && arg == 0x131)) return b;
	}
	return nullptr;
}
CButton *Nav(Cmd c)
{
	CButton *b = NavAny(c);
	return b && !b->f2dd ? b : nullptr;
}

// the open drop menu (ui_menu.cpp's popup: no screen of its own)
CScrDialog *DropMenu()
{
	return PG().menuOpen && !FW().modal.empty() && FW().modal.back() && FW().modal.back()->m_screenId == -1 ? FW().modal.back() : nullptr;
}

// its rows as ShowDropMenu 0x414290 makes them: all of LANGENU's menu 0x69 without separators; grey: Main Screen on the main screen, Save
// where there is nothing to save
struct Row { std::string text; bool enabled; };
std::vector<Row> MenuRows()
{
	std::vector<Row> out;
	std::vector<PeStringTable::MenuItem> items;
	if (FW().strings) FW().strings->Table(StringModule::Lang).GetMenuItems(0x69, 0, items);
	const int cur = FW().current;
	const bool main = cur == 100, noSave = main || cur == 150 || cur == 501 || cur == 600 || cur == 1100 || cur == 1101 || cur == 1103;
	for (const PeStringTable::MenuItem &i : items) {
		if (i.flags & 0x800) continue;
		bool grey = (i.flags & 1) != 0 && i.id != 0x9c41 && i.id != 0x9c47 && i.id != 0x9c44;
		grey |= (i.id == 0x9c41 && main) || (i.id == 0x9c44 && noSave);
		std::string t;
		for (char c : i.text)
			if (c != '&') t += c;
		out.push_back(Row{t, !grey});
	}
	return out;
}

// a puzzle is open and takes input: nothing in front of it, not paused, not over
bool g_behind = false;   // ReadGame looks behind a box: the buttons stay as they were before it came
bool PuzzleTakesInput()
{
	if (!PG().puzzle || (!FW().modal.empty() && !g_behind) || PG().pause != 0) return false;
	CPuzzleScreen *s = dynamic_cast<CPuzzleScreen *>(FW().Current());
	return s && !s->m_finished;
}
bool Takes(unsigned id) { return PuzzleTakesInput() && Button(id); }

// ---- what each type allows now (the guards of its own key handler)
bool OverlapHolds()
{
	over::OverlapObject *o = PuzzleTakesInput() ? over::Live() : nullptr;
	return o && PG().puzzle.get() == o && o->m_started && !o->m_paused && !o->m_autoSolving && !over::G().endHandled && over::G().autoKey < 0 && over::G().state &&
		over::G().state->HeldPiece();
}
ol::OuterLayerObject *OuterLayer()
{
	ol::OuterLayerObject *o = PuzzleTakesInput() ? ol::Live() : nullptr;
	return o && !o->m_bLocked && !o->m_bSolved ? o : nullptr;
}
bool OuterLayerTurns()
{
	ol::OuterLayerObject *o = OuterLayer();
	return o && o->m_cfg.enableRotation && o->m_selected >= 0 && (size_t)o->m_selected < o->m_pieces.size() && o->m_pieces[(size_t)o->m_selected].state != 1;
}
js::JesseStripsObject *Strips()
{
	js::JesseStripsObject *o = PuzzleTakesInput() ? js::Live() : nullptr;
	return o && !o->m_paused && !o->m_winPending && !js::g_solved ? o : nullptr;
}
// ONE strip only: with several selected the original refuses the turn everywhere: the right button 0x4b58c0, its Rotate button 0x4b0330,
// and the keys too, because Tick 0x4b33a0 takes m_rotateEnabled away as soon as the selection is not one strip on the open tray
bool StripsTurn()
{
	js::JesseStripsObject *o = Strips();
	if (!o || !o->m_rotateEnabled || o->m_dragging || o->m_selection.size() != 1 || o->m_tray < 0 || o->m_tray > 4) return false;
	for (unsigned id : o->m_selection)
		if (!o->m_trays[o->m_tray].count(id)) return false;
	return true;
}
bool SlicesTurn()
{
	LambChopsObject *o = PuzzleTakesInput() ? LiveLambChops() : nullptr;
	return o && o->m_started && o->m_inputOn && !o->m_won && o->GetBoard() && o->HasSelection();
}
bool InterlockTurns()
{
	il::InterlockObject *o = PuzzleTakesInput() ? il::Live() : nullptr;
	return o && (o->m_flags & 9) == 1 && !o->m_won && o->m_selected >= 0;
}
ff::FindFillObject *FindFill()
{
	ff::FindFillObject *o = PuzzleTakesInput() ? ff::Live() : nullptr;
	return o && !(o->m_flags & 0x18) && !o->m_solution && !o->m_finished ? o : nullptr;
}
// the switch of the picture's movement: Image Hole has none, Focus Point, Rotascope, Slices one each; the grid's in two types
unsigned AnimateId() { const int t = PG().puzzle ? PG().typeIndex : -1; return t == 1 ? 0xc81 : t == 2 ? 0x1037 : t == 8 ? 0x2777 : 0; }
unsigned GridId() { const int t = PG().puzzle ? PG().typeIndex : -1; return t == 1 ? 0xc82 : t == 2 ? 0x1038 : 0; }

// the main menu: the player whose row is chosen AND stands in the name box can be removed (the original asks first)
bool CanRemove()
{
	if (FW().current != 100 || (!FW().modal.empty() && !g_behind)) return false;
	CListBox *l = dynamic_cast<CListBox *>(FW().Obj(0x6c));
	CEditBox *e = dynamic_cast<CEditBox *>(FW().Obj(0x6b));
	if (!l || !e || !l->m_bShown || l->m_nSel < 0 || !e->m_hEdit) return false;
	auto it = l->m_items.find((unsigned)l->m_nSel);
	return it != l->m_items.end() && it->second.data && *(std::string *)it->second.data == e->GetText();
}

std::string Title(std::string s)   // the game's names are in capitals: "OUTER LAYER" -> "Outer Layer"
{
	bool first = true;
	for (char &c : s) {
		if (!first && c >= 'A' && c <= 'Z') c = (char)(c + 32);
		first = c == ' ';
	}
	return s;
}

std::string TextOf(unsigned id)
{
	CText *t = dynamic_cast<CText *>(FW().Obj(id));
	return t ? t->s64 : std::string();
}

void Key(std::vector<Step> &v, unsigned vk)
{
	v.push_back(Step{Step::KeyDown, 0, 0, vk});
	v.push_back(Step{Step::KeyUp, 0, 0, vk});
}

// a click in the frame, then the pointer away from everything (not while an Overlap piece hangs on it)
void Click(std::vector<Step> &v, int x, int y)
{
	v.push_back(Step{Step::Move, x, y, 0});
	v.push_back(Step{Step::Down, x, y, 0});
	v.push_back(Step{Step::Up, x, y, 0});
	if (!OverlapHolds()) v.push_back(Step{Step::Park, -1, -1, 0});
}

void Click(std::vector<Step> &v, CButton *b)
{
	if (!b) return;
	const RECT *r = b->GetRect();
	POINT p{(r->left + r->right) / 2, (r->top + r->bottom) / 2};
	if (b->HitTest(p)) Click(v, p.x, p.y);
}

} // namespace

bool MoviePlaying() { return GetVideoSink() && GetVideoSink()->Playing(); }
int g_turnPlant = 0;
int TurnStack()
{
	static struct Seen { const void *who = nullptr; std::vector<int> look; int last = -1; } seen;
	over::OverlapObject *o = PG().puzzle ? over::Live() : nullptr;
	over::Globals &g = over::G();
	if (!o || PG().puzzle.get() != o || !g.state || !g.stacks) { seen = Seen(); return -1; }
	// a stack that looks different now was used: a piece taken, put or snapped back, cycled, turned. Several at once: a new start
	const int n = std::min(g.state->nStacks, (int32_t)g.stacks->m_kids.size());
	std::vector<int> look;
	for (int i = 0; i < n; i++) {
		over::IDeque *q = g.state->GetStack(i);
		const int count = q ? (int)q->Count() : 0, top = count ? q->Top() : -1;
		over::Piece *p = count ? g.state->GetPiece(top) : nullptr;
		look.insert(look.end(), {count, top, p ? p->rot : 0});
	}
	if (seen.who != o || seen.look.size() != look.size()) seen = Seen{o, look, -1};
	else if (seen.look != look) {
		int k = -1, changed = 0;
		for (int i = 0; i < n; i++)
			if (!std::equal(look.begin() + 3 * i, look.begin() + 3 * i + 3, seen.look.begin() + 3 * i)) { k = i; changed++; }
		seen.last = changed == 1 ? k : -1;
		seen.look = look;
	}
	if (!PuzzleTakesInput() || !o->m_started || o->m_paused || o->m_autoSolving || g.endHandled || g.autoKey >= 0 || g.state->HeldPiece()) return -1;
	const int from = g_turnPlant == 1 ? 0 : std::max(0, seen.last);
	for (int i = 0; i < n; i++)
		if (look[(size_t)((from + i) % n) * 3]) return (from + i) % n;
	return -1;
}
bool TurnMark(int &left, int &top, int &width, int &height)
{
	const int n = TurnStack();
	if (n < 0) return false;
	over::Globals &g = over::G();
	RECT r = g.stacks->m_kids[(size_t)n]->m_rc;
	g.stacks->ToScreenRect(&r);
	POINT a{r.left, r.top}, b{r.right, r.bottom};
	over::PuzzleToScreen(&a);
	over::PuzzleToScreen(&b);
	left = (int)a.x;
	top = (int)a.y;
	width = (int)(b.x - a.x);
	height = (int)(b.y - a.y);
	return true;
}
bool LiftDeaf() { const LambChopsObject *s = LiveLambChops(); return s && GetCapture() != s->m_hwndPuzzle; }
bool PressOpen() { return Strips() && Strips()->m_pendingSingle; }
bool PieceInHand() { return OverlapHolds(); }
bool Listens() { return FW().modal.empty() && (!PG().puzzle || PG().pause == 0); }

std::pair<int, size_t> Scene()
{
	size_t h = (size_t)PG().puzzle.get();
	for (const auto &d : FW().modal) h = h * 31 + (size_t)&*d;
	return {FW().Current() ? (int)FW().current : 0, h};
}
const void *ZoomHere() { return PG().puzzle && FW().modal.empty() && dynamic_cast<CPuzzleScreen *>(FW().Current()) && !MoviePlaying() ? PG().puzzle.get() : nullptr; }

int DragLift(double zoom)
{
	constexpr int kFinger = 64;                                // frame pixels: about 7 mm on a phone (a guess: no finger has tried it)
	if (!PuzzleTakesInput()) return 0;
	if (OverlapHolds()) return kFinger - 16 + (int)(over::G().state->cell * over::G().state->held.h / 2 * zoom);   // (its middle hangs on the pointer, not the point that was taken)
	bool drags = false;
	if (ol::OuterLayerObject *o = OuterLayer()) drags = o->m_sel >= 0 && GetCapture() == o->m_hwndPuzzle;
	else if (js::JesseStripsObject *j = Strips()) drags = j->m_dragging;
	else if (lb::LensBenderObject *l = lb::Live()) drags = l->m_drag.dragging;
	else if (il::InterlockObject *i = il::Live()) drags = i->m_dragging;
	else if (LambChopsObject *s = LiveLambChops()) drags = s->GetBoard() && s->GetBoard()->selected && s->GetBoard()->downOnBoard;
	return drags ? kFinger : 0;
}

bool FieldOf(Field &f)
{
	CBasePuzzle *p = dynamic_cast<CBasePuzzle *>(PG().puzzle.get());
	RECT w;
	if (!p || !p->m_hwndPuzzle || !GetWindowRect(p->m_hwndPuzzle, &w)) return false;
	RECT r{0, 0, w.right - w.left, w.bottom - w.top};
	if (over::Live() == p && over::G().stacks) r.left = over::G().stacks->m_rc.right;
	else if (ol::OuterLayerObject *o = dynamic_cast<ol::OuterLayerObject *>(p)) r = o->RegionRect(1);
	else if (dynamic_cast<js::JesseStripsObject *>(p)) r.top = js::kTabsBottom;
	else if (dynamic_cast<ff::FindFillObject *>(p)) r.left = ff::kTraysWidth;
	f = Field{(int)(w.left + r.left), (int)(w.top + r.top), (int)std::min(w.right, w.left + r.right), (int)std::min(w.bottom, w.top + r.bottom), (int)w.left, (int)w.top, (int)w.right, (int)w.bottom};
	return f.right - f.left >= 100 && f.bottom - f.top >= 100;
}

bool NothingToTake(int x, int y, bool scan)
{
	CBasePuzzle *p = dynamic_cast<CBasePuzzle *>(PG().puzzle.get());
	RECT w;
	if (!p || !p->m_hwndPuzzle || !GetWindowRect(p->m_hwndPuzzle, &w)) return false;
	const POINT q{x - w.left, y - w.top};
	if (over::Live() == p) return !OverlapHolds();                                  // (what lies in the picture stays there: only the stacks give pieces)
	if (ol::OuterLayerObject *o = dynamic_cast<ol::OuterLayerObject *>(p)) {
		POINT v{0, 0}, c{0, 0};
		int hit = -1;
		if (o->m_floating.Back() >= 0 || o->RegionHit(q) != 1) return false;
		o->RegionToLocal(q, v, 1);
		unsigned short n = 0;
		if (o->m_warp.GetArrow(v, &n) && (short)n > 0) return true;                  // (a click)
		return !(o->m_warp.GetCell(v, c) && o->ManipHitTest(c.x, c.y, &hit) && hit >= 0);
	}
	if (js::JesseStripsObject *j = dynamic_cast<js::JesseStripsObject *>(p)) {
		const js::Cell c = j->CellFromPoint(q.x, q.y);
		return !j->m_dragging && (c.x < 0 || c.y < 0 || c.x >= 45 || c.y >= 45 || j->Stack(j->m_tray, c.x, c.y).empty());
	}
	if (dynamic_cast<ff::FindFillObject *>(p)) return !scan;
	if (dynamic_cast<ih::ImageHoleObject *>(p) || (rota::Live() && (CBasePuzzle *)rota::Live() == p)) return true;
	if (focus::Live() && (CBasePuzzle *)focus::Live() == p) {
		focus::Globals &g = focus::G();
		if (g.selected) return false;
		for (int i = 0; i < g.rec.count; i++)                                       // (PieceAt, without its note of the place)
			if (q.x >= g.P(i)->x && q.x < g.P(i)->w + g.P(i)->x && q.y >= g.P(i)->y && q.y < g.P(i)->h + g.P(i)->y) return false;
		return true;
	}
	if (LambChopsObject *s = dynamic_cast<LambChopsObject *>(p)) {
		if (!s->GetBoard()) return false;
		float fx = 0, fy = 0;
		slices::Board::WindowFractions(q.x, q.y, w.right - w.left, w.bottom - w.top, fx, fy);
		return !s->GetBoard()->dragging && !s->GetBoard()->PickAt(fx, fy);
	}
	if (lb::LensBenderObject *l = dynamic_cast<lb::LensBenderObject *>(p)) {
		const int k = l->HitTestSlot(q);
		return !l->m_drag.dragging && (k < 0 || k == 6 || !l->m_slots[k].HitTest(q));   // (6: the picture in the middle, what was attached stays)
	}
	if (il::InterlockObject *i = dynamic_cast<il::InterlockObject *>(p)) return !i->m_dragging && !i->PieceUnder(il::Pt{q.x, q.y});
	return false;
}

bool CarriedNow(Carried &c)
{
	Field f;
	if (!FieldOf(f)) return false;
	const int W = f.winRight - f.winLeft, H = f.winBottom - f.winTop;
	const Surface *piece = nullptr;
	Surface *under = nullptr, *mask = nullptr;
	RECT b{0, 0, 0, 0};
	int sx = 0, sy = 0;
	const bool hangs = OverlapHolds();
	if (hangs) {
		over::Globals &g = over::G();
		if (!g.root || !g.fish || !g.fish->m_showCursor) return false;
		b = RECT{g.cursorPos.x, g.cursorPos.y, g.cursorPos.x + g.state->cell * 2, g.cursorPos.y + g.state->cell * 2};
		c.atX = g.lastPt.x;
		c.atY = g.lastPt.y;
		piece = &g.state->cursor;
	} else if (ol::OuterLayerObject *o = OuterLayer()) {
		const int i = o->m_floating.Back();
		if (i < 0 || (size_t)i >= o->m_pieces.size()) return false;
		ol::Piece &p = o->m_pieces[(size_t)i];
		if (!p.sVisible || !p.surf.HasPixels()) return false;
		b = p.Rect();
		c.atX = b.left + o->m_dragGrab.x;
		c.atY = b.top + o->m_dragGrab.y;
		piece = &p.surf;
		if (p.surf.HasMask()) mask = p.surf.Mask();
		under = &o->m_work;
	} else {
		return false;
	}
	c.atX += f.winLeft;
	c.atY += f.winTop;
	RECT v{std::max<int>(b.left, 0), std::max<int>(b.top, 0), std::min<int>(b.right, W), std::min<int>(b.bottom, H)};
	sx = (int)(v.left - b.left);
	sy = (int)(v.top - b.top);
	c.w = (int)(v.right - v.left);
	c.h = (int)(v.bottom - v.top);
	if (c.w < 1 || c.h < 1 || !piece->HasPixels() || sx + c.w > piece->Width() || sy + c.h > piece->Height()) return false;
	if (!under) {                                              // (Overlap draws the piece last, over everything: the same once more without it)
		static Surface bare;
		over::Globals &g = over::G();
		if ((bare.Width() != W || bare.Height() != H) && !bare.Create(W, H, 16)) return false;
		g.fish->SetShowCursor(false);
		g.root->Draw(&bare, &v);
		g.fish->SetShowCursor(true);
		under = &bare;
	}
	if (v.right > under->Width() || v.bottom > under->Height()) return false;
	c.x = f.winLeft + (int)v.left;
	c.y = f.winTop + (int)v.top;
	c.piece.resize((size_t)c.w * (size_t)c.h);
	c.under.resize(c.piece.size());
	size_t n = 0;
	for (int y = 0; y < c.h; y++)
		for (int x = 0; x < c.w; x++, n++) {
			const uint16_t q = (uint16_t)(piece->RawPixel((uint32_t)(sx + x), sy + y) & 0x7fff);
			const bool none = mask ? mask->RawPixel((uint32_t)(sx + x), sy + y) != 0 : hangs && q == 0x7c1f;
			c.piece[n] = none ? 0x8000 : q;
			c.under[n] = (uint16_t)(under->RawPixel((uint32_t)(v.left + x), (int)v.top + y) & 0x7fff);
		}
	return true;
}

bool AimsFirst() { return FindFill() != nullptr; }

void CoversOf(const State &s, std::vector<Cover> &out)
{
	CScreen *n = FW().Current();
	if (!FW().mainWnd || !n || !n->m_surf88.HasPixels()) return;
	const int W = n->m_surf88.Width(), H = n->m_surf88.Height();
	auto add = [&](Cmd c, unsigned id) {
		CButton *b = id ? Any(id) : nullptr;
		if (!b) return;
		auto put = [&](const RECT &r, bool caption) {
			Cover v;
			v.cmd = c;
			v.id = id;
			v.caption = caption;
			v.left = std::max(0, (int)r.left);
			v.top = std::max(0, (int)r.top);
			v.right = std::min(W, (int)r.right);
			v.bottom = std::min(H, (int)r.bottom);
			if (v.right > v.left && v.bottom > v.top) out.push_back(v);
		};
		put(*b->GetRect(), false);
		if (b->m_bHover && b->m_bHover2 && !b->m_caption.empty())   // Menu, Back, Help: the name ends at m_off, left of the three (CButton::Draw 0x501310)
			put(RECT{b->m_off.x - b->m_rcHover.right, b->m_off.y - 5 - b->m_rcHover.bottom, b->m_off.x + 4, b->m_off.y}, true);
		if (b->m_bHover && c != Cmd::Menu && c != Cmd::Back && c != Cmd::Help) put(RECT{b->m_rcFace.left, b->GetRect()->bottom, b->m_rcFace.right, b->m_rcFace.bottom}, true);
	};
	for (const std::vector<Item> *v : {&s.nav, &s.play})
		for (const Item &i : *v) add(i.cmd, i.id);
	for (unsigned id : s.never) add(Cmd::None, id);
}

void ClockCover(std::vector<Cover> &out)
{
	CScreen *n = FW().Current();
	if (!PG().puzzle || !PG().timeText || !PG().timerOption || !n || !n->m_surf88.HasPixels()) return;
	Cover v;                                                   // CreateTimerTexts 0x443960: the text and its shadow
	v.id = kClockId;
	v.left = 0x1fb; v.top = 0; v.right = 0x267; v.bottom = 0x1b;
	out.push_back(v);
}

// ---- the arrows beside the trays (ALN1)
namespace {
void Sprite(Picture &o, Surface &s, Surface *mask, int sx, int w, int h)
{
	o.Create(w, h);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const COLORREF c = s.GetPixel((uint32_t)(sx + x), y);
			uint8_t *p = o.At(x, y);
			p[0] = (uint8_t)c; p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)(c >> 16);
			// a mask picture is grey (AlphaBlend); the picture's own key mask has a bit set where it is clear (BuildMask); without both the pure blue is clear
			int a = 255;
			if (mask && mask->HasPixels()) a = mask->Depth() == 1 ? (mask->RawPixel((uint32_t)x, y) ? 255 : 0) : (int)(mask->GetPixel((uint32_t)x, y) & 255);
			else if (s.HasMask() && s.Mask() && s.Mask()->HasPixels()) a = s.Mask()->RawPixel((uint32_t)(sx + x), y) ? 0 : 255;
			if (p[2] > 246 && p[0] < 9 && p[1] < 9) a = 0;
			p[3] = (uint8_t)a;
		}
}
// how well the frame shows this state of it: 0 .. 1 over its solid pixels
double Seen(const Surface &f, int x0, int y0, const Picture &p)
{
	int n = 0, ok = 0;
	for (int y = 0; y < p.h; y++)
		for (int x = 0; x < p.w; x++) {
			const uint8_t *c = p.At(x, y);
			if (c[3] < 250) continue;
			n++;
			if (x0 + x < 0 || y0 + y < 0 || x0 + x >= f.Width() || y0 + y >= f.Height()) continue;
			const uint32_t v = f.RawPixel((uint32_t)(x0 + x), y0 + y);
			ok += std::abs((int)(v >> 10 & 31) - (c[0] >> 3)) <= 2 && std::abs((int)(v >> 5 & 31) - (c[1] >> 3)) <= 2 && std::abs((int)(v & 31) - (c[2] >> 3)) <= 2;
		}
	return n ? (double)ok / n : 0;
}
} // namespace

void ArrowsOf(Art &a, const Surface &screen, std::vector<Arrow> &out)
{
	out.clear();
	if (!PG().puzzle || !screen.HasPixels() || screen.Depth() != 16 || MoviePlaying()) return;
	struct Small { int x, y; bool down; };
	std::vector<Small> v;                                      // in the frame, up and down of a tray one after the other
	int type = 0, reach = 0;                                    // (the strip's right edge, from the arrow's left edge)
	Surface *img[2][4] = {}, *mask[2][4] = {};
	int strip = 0, across = 0, middle = 0;                      // the middle between the screen's edge and the piece (0: as the small one); the piece's middle, from the up arrow's top (0: the small ones' middle)
	Surface *wood = nullptr;                                    // the picture the puzzle paints its strip from, and where that begins in the frame
	POINT at0{0, 0};
	static std::map<int, std::array<Picture, 4>> sprites;       // by the picture's key (the disc has one set a type)
	auto place = [&](HWND w, int x, int y, bool down) { POINT p{x, y}; ClientToScreen(w, &p); v.push_back(Small{(int)p.x, (int)p.y, down}); };
	if (over::Live() && PG().puzzle.get() == over::Live() && over::G().stacks && over::G().buttons) {
		type = 1;
		strip = 28;
		reach = 48;
		across = 29;
		middle = 28;
		over::StackPanel *s = over::G().stacks;
		if (over::G().root) wood = over::G().root->GetBackground();
		over::PuzzleToScreen(&at0);
		const size_t n = s->m_kids.size() / 3;                    // the stacks, their up arrows, their down arrows
		for (size_t i = 0; i < n; i++)
			for (int k = 0; k < 2; k++) {
				over::Panel *b = s->m_kids[n * (size_t)(k + 1) + i].get();
				RECT r{0, 0, 28, 28};
				b->ToScreenRect(&r);
				POINT p{r.left, r.top};
				over::PuzzleToScreen(&p);
				v.push_back(Small{(int)p.x, (int)p.y, k == 1});
			}
		for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) img[k][i] = over::G().buttons.get();
	} else if (ol::Live() && PG().puzzle.get() == ol::Live()) {
		type = 2;
		reach = 46;
		across = 29;
		middle = 25;
		wood = &ol::Live()->m_tableImage;
		ClientToScreen(ol::Live()->Wnd(), &at0);
		for (ol::Tray &t : ol::Live()->m_trays)
			for (ol::Tray::Button *b : {&t.up, &t.down}) {
				const bool d = b == &t.down;
				for (int i = 0; i < 4; i++) { img[d][i] = &b->img[i]; mask[d][i] = &b->mask[i]; }
				place(ol::Live()->Wnd(), b->rc.left, b->rc.top, d);
			}
	} else if (ff::Live() && PG().puzzle.get() == ff::Live() && ff::Live()->m_collage && ff::Live()->m_collage->scrollUp && ff::Live()->m_collage->scrollDown) {
		type = 3;
		reach = 46;
		wood = &ff::Live()->m_art[1];
		ClientToScreen(ff::Live()->Wnd(), &at0);
		for (ff::ScrButton *b : {ff::Live()->m_collage->scrollUp.get(), ff::Live()->m_collage->scrollDown.get()}) {
			const bool d = !v.empty();
			for (int i = 0; i < 4; i++) { img[d][i] = &b->img[i]; mask[d][i] = &b->mask[i]; }
			place(ff::Live()->Wnd(), b->rc.left, b->rc.top, d);
		}
	}
	for (size_t i = 0; i + 1 < v.size(); i += 2) {
		const int mid = middle ? v[i].y + middle : (v[i].y + v[i + 1].y + 24) / 2;
		for (int d = 0; d < 2; d++) {
			const Small &s = v[i + (size_t)d];
			const int key = 0x10000 + 2 * type + d;
			std::array<Picture, 4> &p = sprites[key];
			if (p[0].Empty())
				for (int k = 0; k < 4; k++) {
					Surface *q = img[d][k];
					if (!q || !q->HasPixels() || (strip && q->Width() < 6 * strip)) return;
					static const int at[4] = {0, 4, 2, 4};            // Overlap's one picture: up, pressed (which it shows only with the pointer on it), under the pointer
					if (strip) Sprite(p[(size_t)k], *q, nullptr, (at[k] + d) * strip, strip, strip);
					else Sprite(p[(size_t)k], *q, mask[d][k], 0, q->Width(), q->Height());
				}
			if (!a.PutFaces(key, p.data())) return;
			int state = -1;
			double best = .96;
			for (int k = 0; k < 4; k++) {
				const double g = Seen(screen, s.x, s.y, p[(size_t)k]);
				if (g > best) { best = g; state = k; }
			}
			if (state < 0 || !wood || !wood->HasPixels()) continue;   // something lies over it, or it is not there now
			Arrow o;
			o.bareX = s.x; o.bareY = s.y; o.bareW = p[0].w; o.bareH = p[0].h;
			int clear = 0, same = 0;                                  // (the wood must be the one that is seen round the arrow)
			for (int y = 0; y < o.bareH; y++)
				for (int x = 0; x < o.bareW; x++) {
					const int wx = s.x + x - (int)at0.x, wy = s.y + y - (int)at0.y;
					if (wx < 0 || wy < 0 || wx >= wood->Width() || wy >= wood->Height()) { o.bare.push_back(0x8000); continue; }
					uint16_t v = 0;
					if (wood->Depth() == 16) v = (uint16_t)(wood->RawPixel((uint32_t)wx, wy) & 0x7fff);
					else {
						const COLORREF q = wood->GetPixel((uint32_t)wx, wy);
						v = (uint16_t)((q & 255) >> 3 << 10 | (q >> 8 & 255) >> 3 << 5 | (q >> 16 & 255) >> 3);
					}
					o.bare.push_back(v);
					bool any = false;                                 // (the game draws a lit arrow over the dark one: the edge of the other picture may be left)
					for (const Picture &q : p) any |= q.At(x, y)[3] != 0;
					if (any) continue;
					clear++;
					same += (screen.RawPixel((uint32_t)(s.x + x), s.y + y) & 0x7fff) == v;
				}
			if (same < clear * 95 / 100) continue;
			int bx, by, bw, bh;
			a.FaceBox(key, bx, by, bw, bh);
			o.key = key;
			o.state = state;
			o.w = bw * kArrow;
			o.h = bh * kArrow;
			// a pair stands round the small ones' middle, kArrowGap between the bodies; not over the top rail
			double fx, fy, fw, fh;
			a.FaceBody(key, fx, fy, fw, fh);
			const double left = across ? at0.x + across - fw * kArrow / 2 : s.x + bx + fx - 1.5, high = fh * kArrow, room = std::max(0.0, 45 - (mid - kArrowGap / 2 - high)), top = room + (d ? mid + kArrowGap / 2 : mid - kArrowGap / 2 - high);
			o.x = left + (bw / 2.0 - fx) * kArrow;
			o.y = top + (bh / 2.0 - fy) * kArrow;
			// a piece carried over the large one's place stays on top: then the game's own small one is seen
			int bareN = 0, bareSame = 0;
			for (int y = std::max(0, (int)top); y < std::min(screen.Height(), (int)(top + high)); y++)
				for (int x = std::max(0, (int)left); x < std::min(screen.Width(), (int)(left + fw * kArrow)); x++) {
					bool small = false;
					for (int q = 0; q < 2; q++) small |= x >= v[i + (size_t)q].x && x < v[i + (size_t)q].x + 30 && y >= v[i + (size_t)q].y && y < v[i + (size_t)q].y + 30;
					const int wx = x - (int)at0.x, wy = y - (int)at0.y;
					if (small || wx < 0 || wy < 0 || wx >= wood->Width() || wy >= wood->Height()) continue;
					uint16_t c = 0;
					if (wood->Depth() == 16) c = (uint16_t)(wood->RawPixel((uint32_t)wx, wy) & 0x7fff);
					else {
						const COLORREF q = wood->GetPixel((uint32_t)wx, wy);
						c = (uint16_t)((q & 255) >> 3 << 10 | (q >> 8 & 255) >> 3 << 5 | (q >> 16 & 255) >> 3);
					}
					bareN++;
					bareSame += (screen.RawPixel((uint32_t)x, y) & 0x7fff) == c;
				}
			if (bareSame < bareN * 97 / 100) continue;
			o.toX = s.x + bx + bw / 2;
			o.toY = s.y + by + bh / 2;
			o.left = std::max(0, s.x - 6);
			o.right = s.x + reach;
			o.top = d ? mid + (int)room : std::max(43, mid + (int)room - 58);
			o.bottom = d ? mid + (int)room + 58 : mid + (int)room;
			out.push_back(o);
		}
	}
}

bool BoxOver(int x, int y)
{
	for (CScrDialog *d : FW().modal) {
		RECT r;
		if (d && d->m_screenId != -1 && d->m_hWnd && GetWindowRect(d->m_hWnd, &r) && x >= r.left && x < r.right && y >= r.top && y < r.bottom) return true;
	}
	return false;
}

void PicturesShown(ShownPictures &out)
{
	out.clear();
	CScreen *n = FW().Current();
	if (!FW().mainWnd || !n) return;
	n->Shown(out);
	int layer = 0;
	for (CScrDialog *d : FW().modal) {
		RECT r;
		layer++;
		if (!d || d->m_screenId == -1 || !d->m_hWnd || !GetWindowRect(d->m_hWnd, &r)) continue;
		const size_t from = out.size();
		d->Shown(out);
		for (size_t i = from; i < out.size(); i++) {            // from the box's own pixels to the frame's, and nothing beside the box
			ShownPicture &p = out[i];
			p.layer = layer;
			p.x += r.left;
			p.y += r.top;
			p.ax += r.left;
			p.ay += r.top;
			p.clip = RECT{std::max(p.clip.left + r.left, r.left), std::max(p.clip.top + r.top, r.top), std::min(p.clip.right + r.left, r.right), std::min(p.clip.bottom + r.top, r.bottom)};
		}
	}
}

bool LoadFacesOf(Art &a, const Item &i)
{
	if (a.Tried(i.face)) return a.HasFaces(i.face);
	std::string names[4];
	if (CButton *b = i.id ? Any(i.id) : nullptr) {
		for (int k = 0; k < 4; k++) names[k] = std::string((const char *)b->m_def.faces[k], strnlen((const char *)b->m_def.faces[k], 0x1c));
		return a.LoadFaces(i.face, b->f20 ? b->f20 : FW().ScreensDir(), names);
	}
	if (i.face != 0xc82 || !TheApp().root) return false;
	static const char *grid[4] = {"grid_u.png", "grid_d.png", "grid_uh.png", "grid_dh.png"};   // Jesse's Strips has no grid button: Focus Point's
	for (int k = 0; k < 4; k++) names[k] = grid[k];
	MultiDirectory d;
	return d.Open(PuzzleTypeOf(1).code, TheApp().root) && a.LoadFaces(i.face, &d, names);
}

bool CoverPixels(const Cover &c, std::vector<uint16_t> &px)
{
	px.clear();
	CScreen *n = FW().Current();
	if (!n || !n->m_surf88.HasPixels() || c.left < 0 || c.top < 0 || c.right > n->m_surf88.Width() || c.bottom > n->m_surf88.Height()) return false;
	Surface &s = n->m_surf88;
	auto other = [&](int x, int y) {                            // (a button's name reaches a little into the next button's place)
		for (unsigned id : n->m_vec0c)
			if (CButton *b = id != c.id ? Any(id) : nullptr) {
				const RECT *r = b->GetRect();
				if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return true;
			}
		return false;
	};
	const bool boxes = !FW().modal.empty();
	for (int y = c.top; y < c.bottom; y++)
		for (int x = c.left; x < c.right; x++) {
			if ((boxes && BoxOver(x, y)) || (c.caption && other(x, y))) { px.push_back(0x8000); continue; }
			if (s.Depth() == 16) { px.push_back((uint16_t)(s.RawPixel((uint32_t)x, y) & 0x7fff)); continue; }
			const COLORREF q = s.GetPixel((uint32_t)x, y);     // (the workshop's picture stays in 24 bits)
			px.push_back((uint16_t)((q & 255) >> 3 << 10 | (q >> 8 & 255) >> 3 << 5 | (q >> 16 & 255) >> 3));
		}
	return !px.empty();
}

void ReadGame(State &s, bool magnifierOn, bool viewer)
{
	s = State();
	ScreenFramework &f = FW();
	if (!f.mainWnd || f.current < 0) {                        // the game is not running (yet, or any more): the start picture
		s.rails = 2;
		return;
	}
	const int level = TheApp().game ? TheApp().game->m_nLevel : 0;
	s.status = f.statusShown;
	s.screen = f.current;
	switch (f.current) {
	case 150: case 400: case 500: case 501: case 600: s.rails = 1; break;
	case 40: case 200: case 250: s.rails = 2; break;
	default: break;                                         // the main menu (100) and the puzzles' frames (1100 .. 13000)
	}
	for (CScrDialog *d : f.modal)
		if (d && d->m_screenId != -1) s.screen = (int)d->m_screenId;   // the last one is in front
	if (PG().puzzle && PG().typeIndex >= 0) {
		if (CButton *b = dynamic_cast<CButton *>(f.Obj(150 + (unsigned)PG().typeIndex))) s.title = Title(b->m_caption);   // Puzzles Only's own names
		if (s.title.empty())                                   // the story: the heading of the puzzle's own screen (2001 .. 13001)
			if (CText *t = dynamic_cast<CText *>(f.Obj((unsigned)f.current + 1))) s.title = Title(t->s64);
		if (PG().timerOption && PG().timeText) s.foot = PG().timeText->s64;
	} else {
		if (f.current == 500) s.title = Title(TextOf(0x20d));
		if (level >= 1 && level <= 7 && f.current != 100) s.foot = "Level " + std::to_string(level);
	}
	if (s.title.empty()) s.title = LangString(0x38);
	s.movie = MoviePlaying();
	if (s.movie) return;
	s.box = !f.modal.empty();
	if (DropMenu()) {                                          // its rows stand on the box in the middle (Housing::PaintMenu)
		int k = 0;
		for (const Row &r : MenuRows()) {
			if (r.enabled) s.rows.push_back(Item((Cmd)((int)Cmd::Row0 + k), Sign::Menu, r.text, "", k == g_menuSelected));
			k++;
		}
	}
	struct Behind { Behind() { g_behind = true; } ~Behind() { g_behind = false; } } behind;
	// a button: FACE its picture's key, ID the game's own small one (0: it has none; -1 the same as FACE), USABLE now
	auto add = [&](std::vector<Item> &v, Cmd c, Sign g, const std::string &label, int face, int id, bool usable, bool lit, const std::string &hint) -> Item * {
		CButton *b = id ? Any((unsigned)(id < 0 ? face : id)) : nullptr;
		if (id && !b) return nullptr;                             // the game has taken its button away: ours goes with it
		Item i{c, g, label, hint, lit};
		i.face = face;
		i.grey = !usable;
		if (b) {
			i.id = (unsigned)b->m_nId;
			if (!b->m_status.empty()) i.hint = b->m_status;
			if (!b->m_label.empty()) {
				i.number = b->m_label;
				i.nx = b->txt.x;
				i.ny = b->txt.y;
			}
		}
		v.push_back(i);
		return &v.back();
	};
	CPuzzleScreen *puzzle = dynamic_cast<CPuzzleScreen *>(f.Current());
	// Hint and Free Puzzle work in the story's puzzles only (modes 2 and 4). In the others CPuzzleScreen::Enter 0x435810, EnableHelpers 0x436280 and
	// CRandomPuzzleScreen::EnableHelpers 0x4383c0 leave them grey for good, without a number
	const bool helpers = puzzle && (PG().mode == 2 || PG().mode == 4);
	if (puzzle && !helpers) s.never = {0x132, 0x133};
	{
		auto nav = [&](Cmd c, Sign g, const char *label, int face) { if (CButton *b = NavAny(c)) add(s.nav, c, g, label, face, b->m_nId, !b->f2dd, false, ""); };
		nav(Cmd::Menu, Sign::Menu, "Menu", 0x36);
		// the game's own button 303 pauses and, pressed again, goes on (CmdTogglePause 0x414e10; it stays enabled in the pause)
		if (puzzle) add(s.nav, Cmd::Pause, PG().pause ? Sign::Normal : Sign::Pause, PG().pause ? "Resume" : "Pause", 0x12f, -1, PG().puzzle && Button(0x12f), PG().pause != 0, "");
		nav(Cmd::Back, Sign::Back, "Back", 0x34);
		nav(Cmd::Help, Sign::Help, "Help", 0x32);
		if (helpers) add(s.nav, Cmd::Hint, Sign::Hint, "Hint", 0x133, -1, PG().puzzle && Button(0x133), PG().hintShown, "");
	}
	if (puzzle) {
		add(s.play, Cmd::Restart, Sign::Ccw, "Restart", 0x130, -1, PG().puzzle && Button(0x130), false, "");
		if (helpers) add(s.play, Cmd::Free, Sign::Hint, "Free Puzzle", 0x132, -1, PG().puzzle && Button(0x132), false, "");
	}
	if (CanRemove()) add(s.play, Cmd::Remove, Sign::Remove, "Remove Player", 0, 0, true, false, "Remove the player whose name is chosen. The game asks first.");
	if (f.current == 100 && g_wideScreens) {                    // UIX1: the five on the wood. The game's own ones stand small under the covers (CMainScreen::WideEnter)
		static const Cmd five[5] = {Cmd::Tutorial, Cmd::Gallery, Cmd::PuzzlesOnly, Cmd::Options, Cmd::Load};
		for (unsigned k = 0; k < 5; k++)
			if (CButton *b = Any(0x66 + k))
				if (Item *i = add(s.play, five[k], Sign::Menu, "", 0, b->m_nId, !b->f2dd, false, "")) {
					i->word = LangString(b->m_def.labelId);
					i->hot = b->m_bHover && f.modal.empty();
				}
	}
	if (!puzzle || !PG().puzzle) return;
	// in every puzzle, but not where the press itself plays and nothing is aimed or carried: Image Hole, Rotascope (the owner, 2026-12-24)
	if (!viewer && PG().typeIndex != 0 && PG().typeIndex != 2) add(s.nav, Cmd::Magnifier, Sign::Zoom, "Magnifier", 0, 0, true, magnifierOn, "Show the part under your finger enlarged.");
	auto play = [&](Cmd c, Sign g, const char *label, int face, int id, bool usable, bool lit = false, const char *hint = "") { return add(s.play, c, g, label, face, id, usable, lit, hint); };
	auto turned = [&](const char *hint, int face, bool usable) {   // the turn the other way: the game's own picture with its sign mirrored
		if (!s.play.empty() && s.play.back().cmd == Cmd::Rotate)
			if (Item *i = play(Cmd::RotateBack, Sign::Ccw, "Rotate Back", face, 0, usable, false, hint)) i->mirror = true;
	};
	// the order in each type is that of the game's strip from the top down
	if (over::Live() && PG().puzzle.get() == over::Live()) {
		const bool turns = OverlapHolds() || TurnStack() >= 0;   // (TCH3: also what lies on top of the stack used last, as the original's right button on it)
		play(Cmd::Rotate, Sign::Cw, "Rotate", 0x1519, -1, turns);
		turned("Turn the piece the other way.", 0x1519, turns);
	} else if (ol::Live() && PG().puzzle.get() == ol::Live()) {
		if (ol::Live()->m_cfg.enableRotation) {
			play(Cmd::Rotate, Sign::Cw, "Rotate", 0x1a0a, -1, OuterLayerTurns());
			turned("Turn the piece the other way.", 0x1a0a, OuterLayerTurns());
		} else s.never.push_back(0x1a0a);                        // (RotateSelected 0x467370 does nothing then; no puzzle of the disc has it)
		play(Cmd::ViewRight, Sign::Right, "Go Right", 0x1a0c, -1, OuterLayer() != nullptr);
		play(Cmd::ViewLeft, Sign::Left, "Go Left", 0x1a0b, -1, OuterLayer() != nullptr);
	} else if (js::Live() && PG().puzzle.get() == js::Live()) {
		play(Cmd::Rotate, Sign::Cw, "Rotate", 0x231f, -1, StripsTurn());
		turned("Turn the strip the other way.", 0x231f, StripsTurn());
		play(Cmd::Grid, Sign::Grid, "Grid", 0xc82, 0, Strips() != nullptr, js::Live()->m_gridOverlay != 0, "Show or hide the lines of the grid.");
	} else if (PG().typeIndex == 8) {
		play(Cmd::Animate, Sign::Normal, "Animate", 0x2777, -1, Takes(0x2777), Any(0x2777) && Any(0x2777)->f2da);
		play(Cmd::Flip, Sign::FlipV, "Flip", 0x2774, -1, SlicesTurn());
		play(Cmd::Rotate, Sign::Cw, "Rotate", 0x2775, -1, SlicesTurn());
		play(Cmd::RotateBack, Sign::Ccw, "Rotate Back", 0x2776, -1, SlicesTurn());
	} else if (PG().typeIndex == 10) {
		play(Cmd::Rotate, Sign::Cw, "Rotate", 0x2f46, -1, InterlockTurns());
		turned("Turn the piece the other way.", 0x2f46, InterlockTurns());
		play(Cmd::Flip, Sign::FlipV, "Flip", 0x2f45, -1, InterlockTurns());
	} else if (ff::Live() && PG().puzzle.get() == ff::Live()) {
		const int t = ff::Live()->m_tool;
		const bool on = FindFill() != nullptr;
		play(Cmd::Blue, Sign::Blue, "Blue", 0x332f, -1, on, t == 1);
		play(Cmd::Yellow, Sign::Yellow, "Yellow", 0x3330, -1, on, t == 2);
		play(Cmd::Red, Sign::Red, "Red", 0x3331, -1, on, t == 3);
		play(Cmd::Green, Sign::Green, "Green", 0x3332, -1, on, t == 4);
		play(Cmd::Eraser, Sign::Eraser, "Erase", 0x3333, -1, on, t == 0);
		play(Cmd::ClearAll, Sign::Remove, "Clear All", 0x3334, -1, on && Button(0x3334));
		play(Cmd::Undo, Sign::Undo, "Undo", 0, 0, on && ff::Live()->CanTakeBack(), false, "Take back the last fill, erase or Clear All.");   // (the owner, 2026-12-24)
	} else if (PG().typeIndex == 0) {
		auto speed = [&](Cmd c, Sign g, const char *label, int id) { play(c, g, label, id, -1, Takes((unsigned)id), Any((unsigned)id) && Any((unsigned)id)->f2da); };
		speed(Cmd::Slow, Sign::Slow, "Slow", 0xa28);
		speed(Cmd::Normal, Sign::Normal, "Medium", 0xa29);
		speed(Cmd::Fast, Sign::Right, "Fast", 0xa2a);
	} else if (AnimateId()) {                                  // Focus Point, Rotascope
		play(Cmd::Animate, Sign::Normal, "Animate", (int)AnimateId(), -1, Takes(AnimateId()), Any(AnimateId()) && Any(AnimateId())->f2da);
		play(Cmd::Grid, Sign::Grid, "Grid", (int)GridId(), -1, Takes(GridId()), Any(GridId()) && Any(GridId())->f2da);
	}
}

void TakeBack() { if (ff::FindFillObject *o = FindFill()) o->TakeBack(); }
void KeepUndo() { ff::g_keepUndo = true; }

std::vector<Step> StepsOf(Cmd c)
{
	std::vector<Step> v;
	if ((int)c >= (int)Cmd::Row0) {                            // a row of the drop menu: a click on it (the rows are equally high, 3 pixels inside)
		CScrDialog *d = DropMenu();
		std::vector<Row> rows = d ? MenuRows() : std::vector<Row>();
		size_t i = (size_t)((int)c - (int)Cmd::Row0);
		RECT r;
		if (i >= rows.size() || !rows[i].enabled || !GetWindowRect(d->m_hWnd, &r)) return v;
		int h = (r.bottom - r.top - 6) / (int)rows.size();
		Click(v, (r.left + r.right) / 2, r.top + 3 + (int)i * h + h / 2);
		return v;
	}
	if (!FW().modal.empty() || !FW().mainWnd) return v;
	switch (c) {
	case Cmd::Menu: case Cmd::Back: case Cmd::Help: Click(v, Nav(c)); return v;
	case Cmd::Pause: if (PG().puzzle) Click(v, Button(0x12f)); return v;
	case Cmd::Tutorial: case Cmd::Gallery: case Cmd::PuzzlesOnly: case Cmd::Options: case Cmd::Load:
		if (FW().current == 100) Click(v, Button(0x66 + (unsigned)c - (unsigned)Cmd::Tutorial));
		return v;
	case Cmd::Hint: if (PG().puzzle) Click(v, Button(0x133)); return v;
	case Cmd::Restart: if (PG().puzzle) Click(v, Button(0x130)); return v;
	case Cmd::Free: if (PG().puzzle) Click(v, Button(0x132)); return v;
	case Cmd::Remove:
		if (!CanRemove()) return v;
		// Delete belongs to the list (CMainScreen::HandleMsg 0x41c700); in the name box it is the box's own key: Tab goes to the list first
		if (FW().Current()->m_nFocus == 0x6b) Key(v, VK_TAB);
		Key(v, VK_DELETE);
		return v;
	case Cmd::Slow: case Cmd::Normal: case Cmd::Fast: {
		const unsigned id = 0xa28 + (unsigned)c - (unsigned)Cmd::Slow;
		if (PG().typeIndex == 0 && Takes(id)) Click(v, Button(id));
		return v;
	}
	case Cmd::Animate: if (Takes(AnimateId())) Click(v, Button(AnimateId())); return v;
	case Cmd::ClearAll: if (FindFill()) Click(v, Button(0x3334)); return v;
	case Cmd::Undo: if (FindFill() && FindFill()->CanTakeBack()) v.push_back(Step{Step::TakeBack, 0, 0, 0}); return v;
	case Cmd::ViewLeft: case Cmd::ViewRight:                   // the two view buttons' own arithmetic (OuterLayer v20 0x46c1c0) as the keys 1 .. 4
		if (ol::OuterLayerObject *o = OuterLayer()) Key(v, '0' + (unsigned)(c == Cmd::ViewLeft ? (o->m_nCamera + 2) % 4 + 1 : o->m_nCamera % 4 + 1));
		return v;
	case Cmd::Grid:
		if (GridId() && Takes(GridId())) Click(v, Button(GridId()));
		if (!Strips()) return v;
		v.push_back(Step{Step::KeyDown, 0, 0, VK_CONTROL});
		Key(v, 'G');
		v.push_back(Step{Step::KeyUp, 0, 0, VK_CONTROL});
		return v;
	case Cmd::Blue: case Cmd::Yellow: case Cmd::Red: case Cmd::Green:
		if (FindFill()) Key(v, '1' + (unsigned)c - (unsigned)Cmd::Blue);
		return v;
	case Cmd::Eraser: if (FindFill()) Key(v, 'E'); return v;
	case Cmd::Flip: if (SlicesTurn() || InterlockTurns()) Key(v, VK_HOME); return v;
	case Cmd::Rotate: case Cmd::RotateBack: {
		const bool on = c == Cmd::Rotate;
		if (OverlapHolds()) {
			// over the stacks' column the two keys belong to the stacks (0x4e2c90): the piece is brought over the picture first
			over::Globals &g = over::G();
			POINT p{0, 0};
			GetCursorPos(&p);
			over::ScreenToPuzzle(&p);
			if (g.stacks && g.grid && g.stacks->ContainsPoint(p)) {
				RECT r = g.grid->m_rc;
				g.grid->GetParent()->ToScreenRect(&r);
				POINT q{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
				over::PuzzleToScreen(&q);
				v.push_back(Step{Step::Move, q.x, q.y, 0});
			}
			Key(v, on ? VK_NEXT : VK_PRIOR);
		} else if (const int n = TurnStack(); n >= 0) {        // the pointer on the stack, then the keys that turn its top piece (0x4e2c90: a right press there)
			POINT q = over::G().stacks->GetStackCentre(n);
			over::PuzzleToScreen(&q);
			POINT p{0, 0};
			if (!GetCursorPos(&p) || p.x != q.x || p.y != q.y) v.push_back(Step{Step::Move, q.x, q.y, 0});
			Key(v, on ? VK_NEXT : VK_PRIOR);
		} else if (OuterLayerTurns()) Key(v, on ? VK_NEXT : VK_PRIOR);
		else if (StripsTurn() || SlicesTurn() || InterlockTurns()) Key(v, on ? VK_PRIOR : VK_NEXT);
		return v;
	}
	default: return v;
	}
}

} // namespace housing
} // namespace pb
