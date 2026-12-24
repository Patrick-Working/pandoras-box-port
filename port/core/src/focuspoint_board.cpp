// focuspoint_board.cpp -- M11: the Focus Point board (pb/focuspoint.h): the parser of Puzzle.zoo (TU 71), the board's free
// functions (TU 72: HandleInput, the swap, the solved test, the hint, the free puzzle, EnterPlayMode, ResetView, Restart's
// layout), the piece record's lookups and frames (TU 73), the swap animation and its sprites (TU 75), and the GDI calls of
// the board done on the surfaces (Windows 98's rules, measured on the rebuilt exe's reference pictures, build/BLD11).
// Every function names the address it mirrors; "PORT:" marks a deviation.
#include "pb/focuspoint.h"
#include "pb/evlog.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace pb {
namespace focus {

using namespace pbwin;

namespace {
int32_t I32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }
int16_t I16(const uint8_t *p) { return (int16_t)(uint16_t)((uint32_t)p[0] | (uint32_t)p[1] << 8); }
void P32(uint8_t *p, int32_t v) { uint32_t u = (uint32_t)v; p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8); p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24); }
void P16(uint8_t *p, int16_t v) { uint16_t u = (uint16_t)v; p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8); }
const POINT kPromptPos{13, 15};   // g_005bd730

FocusPointObject *Wnd() { return G().boardWnd; }   // g_005bb7e8
Surface &Work() { return Wnd()->m_work; }
void Invalidate(int l, int t, int r, int b)
{
	RECT rc{l, t, r, b};
	Wnd()->InvalidateBoardRect(&rc);
}
uint32_t GridColour()   // g_005addb4[g_005bd3b6] (PORT: an index outside the table reads entry 0, the exe read past it)
{
	int i = G().rec.gridColour;
	return kGridColours[(i >= 0 && i < 7) ? i : 0];
}
} // namespace

const uint32_t kGridColours[7] = {0x0000ff, 0xff0000, 0x00ff00, 0x00ffff, 0xffffff, 0xff00ff, 0xffff00};   // g_005addb4

// ---------------------------------------------------------------- records (field by field, little-endian)
void Piece::Read(const uint8_t *p)
{
	x = I32(p); y = I32(p + 4); w = I32(p + 8); h = I32(p + 12);
	sx = I32(p + 16); sy = I32(p + 20); sw = I32(p + 24); sh = I32(p + 28);
	state = I32(p + 32);
}
void Piece::Write(uint8_t *p) const
{
	P32(p, x); P32(p + 4, y); P32(p + 8, w); P32(p + 12, h);
	P32(p + 16, sx); P32(p + 20, sy); P32(p + 24, sw); P32(p + 28, sh);
	P32(p + 32, state);
}
void Record::Read(const uint8_t *p)
{
	count = I32(p); x = I32(p + 4); y = I32(p + 8); w = I32(p + 12); h = I32(p + 16);
	mode = I32(p + 20); grid = I32(p + 24); animate = I16(p + 28); gridColour = I16(p + 30);
	std::memcpy(tail.data(), p + 32, tail.size());
}
void Record::Write(uint8_t *p) const
{
	P32(p, count); P32(p + 4, x); P32(p + 8, y); P32(p + 12, w); P32(p + 16, h);
	P32(p + 20, mode); P32(p + 24, grid); P16(p + 28, animate); P16(p + 30, gridColour);
	std::memcpy(p + 32, tail.data(), tail.size());
}

Globals &G()
{
	static Globals g;
	return g;
}

std::vector<std::string> *g_trace = nullptr;
namespace {
int g_traceDepth = 0;
}
TraceScope::TraceScope(const char *what, std::initializer_list<int> args)
{
	if (g_trace && g_traceDepth == 0) {
		std::string s = what;
		for (int v : args) s += " " + std::to_string(v);
		g_trace->push_back(s);
	}
	g_traceDepth++;
}
TraceScope::~TraceScope() { g_traceDepth--; }

int IndexOf(const Piece *p)
{
	if (!p) return -1;
	const Globals &g = G();
	for (int i = 0; i < 0x90; i++)
		if (g.table[(size_t)i].get() == p) return i;
	return -2;
}


// ================================================================ the GDI of the board
// Measured on build/BLD11/ref_focuspoint (the rebuilt exe in the Windows 98 VM; its start picture equals retail's): the
// selection frame (pen PS_INSIDEFRAME 4, R2_MERGEPEN, yellow) and the cursor frame (PS_INSIDEFRAME 2, R2_NOT) are bands of 4 /
// 2 pixels inside [l, r) x [t, b), every pixel once (p02_select against p01_start: 704 pixels for a 48 x 48 piece; the cursor
// frame 752 pixels for 96 x 96); the 1-pixel pen with a null brush is the rectangle's outer pixels, right / bottom excluded.
namespace gdi98 {

// Windows 98's COLORONCOLOR stretch, one axis of s source pixels onto d destination pixels (fitted on the rebuilt exe's start
// picture, which equals retail's; docs/PORT_M11.md, build/PORT11/tools/stretch_fit3.py): a DDA started half a step in.
// Enlarging (d >= s) walks the DESTINATION: pixel i shows source (i * step + step / 2) >> 16, step = (s << 16) / d (truncated).
// Shrinking (d < s) walks the SOURCE: source pixel u lands on (u * step + step / 2) >> 16, step = (d << 16) / s, and the LAST
// source pixel landing on a destination pixel is the one it keeps.
// PORT15 (docs/PORT_M15.md job 1; MEASURED, Windows 98's GDI is not the exe's code and is not read): that 16.16 step with its
// truncation holds for the COLUMNS only. The ROWS walk the same way in EXACT integers (enlarging: row i shows
// floor((2i + 1) s / 2d); shrinking: source row u lands on floor((2u + 1) d / 2s), the last one kept). The two differ only where the
// exact value is a whole number (the truncated step falls one short): k08_start's 224->240, 64->80 and 80->64 rows (3,983 px).
// Read from every Focus Point picture of four reference runs of the rebuilt exe (BLD11 ref_focuspoint, BLD12 ref_newyork, the two
// pic_ny_city runs; build/PORT15/tools/axisall.py): the rows' exact rule fits all 212 scaled row axes, the truncated one fails 3;
// the columns' truncated rule fits all 256 scaled column axes, the exact one fails 93.
namespace {
std::vector<int> AxisTable(int s, int d, bool rows)
{
	std::vector<int> t((size_t)d, 0);
	if (rows) {
		if (d >= s) {
			for (int i = 0; i < d; i++) t[(size_t)i] = (int)(((int64_t)(2 * i + 1) * s) / (2 * (int64_t)d));
		} else {
			for (int u = 0; u < s; u++) {
				int64_t i = ((int64_t)(2 * u + 1) * d) / (2 * (int64_t)s);
				if (i < d) t[(size_t)i] = u;
			}
		}
		return t;
	}
	if (d >= s) {
		uint32_t step = (uint32_t)(((uint64_t)(uint32_t)s << 16) / (uint32_t)d);
		for (int i = 0; i < d; i++) t[(size_t)i] = (int)(((uint64_t)i * step + step / 2) >> 16);
	} else {
		// GDI1 begin (docs/GDI_M1.md rule 5; MEASURED by PORT-FF2, C:\pandora-ff docs/PORT_M34.md "2026-12-10, 3:22 AM": 86 fly frames of the
		// exe, all equal; the 16.16 step above missed 31 of them by one column; equal to it on all 22 Focus Point column axes): shrinking
		// COLUMNS, source u lands on floor((u d + floor(d / 2) - 1) / s), the last one kept. (Rows keep their exact rule above.)
		for (int u = 0; u < s; u++) {
			int64_t n = (int64_t)u * d + d / 2 - 1;
			int64_t i = n >= 0 ? n / s : -((-n + s - 1) / s);
			if (i >= 0 && i < d) t[(size_t)i] = u;
		}
		// GDI1 end
	}
	return t;
}
} // namespace


void StretchBlt(Surface &dst, int x, int y, int w, int h, Surface *src, int sx, int sy, int sw, int sh)
{
	if (!src || !src->HasPixels() || !dst.HasPixels() || w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
	int bpp = src->Depth() / 8;
	if (bpp < 1) return;   // (the board's sources are 16 / 24 bits)
	// one row of the source's depth at a time, converted into the destination by a SRCCOPY blit (the depth conversion of
	// the software GDI, as BitBlt between depths)
	Surface row(w, 1, src->Depth());
	if (src->Depth() <= 8) {
		row.Data().colors = src->Data().colors;
		row.Data().hasPalette = src->Data().hasPalette;
	}
	if (evlog::On(3)) {   // PORT15: level 3 `draw@StretchBlt`, the hook's line of the API call (the board's surfaces are memory DCs)
		auto mem = [](const Surface &s) { return "mem " + std::to_string(s.Width()) + "x" + std::to_string(s.Height()); };
		evlog::EmitAt("draw", "StretchBlt", mem(dst) + " " + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(x + w) + "," +
			std::to_string(y + h) + " " + mem(*src) + " " + std::to_string(sx) + "," + std::to_string(sy) + "," + std::to_string(sx + sw) + "," +
			std::to_string(sy + sh) + " rop cc0020");
	}
	std::vector<int> xs = AxisTable(sw, w, false), ys = AxisTable(sh, h, true);
	for (int &v : xs) v += sx;
	for (int j = 0; j < h; j++) {
		int dy = y + j;
		if (dy < 0 || dy >= dst.Height()) continue;
		int syj = sy + ys[(size_t)j];
		if (syj < 0 || syj >= src->Height()) continue;
		const uint8_t *srow = src->Lock() + (ptrdiff_t)syj * src->Pitch();
		uint8_t *drow = row.Lock();
		for (int i = 0; i < w; i++) {
			int s = xs[(size_t)i];
			if (s < 0) s = 0;
			if (s >= src->Width()) s = src->Width() - 1;
			std::memcpy(drow + (size_t)i * (size_t)bpp, srow + (size_t)s * (size_t)bpp, (size_t)bpp);
		}
		dst.BitBlt(x, dy, w, 1, &row, 0, 0, kRopSrcCopy);
	}
}

void PatBlack(Surface &dst, int x, int y, int w, int h)
{
	if (!dst.HasPixels()) return;
	int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(dst.Width(), x + w), y1 = std::min(dst.Height(), y + h);
	int bpp = std::max(1, dst.Depth() / 8);
	for (int j = y0; j < y1; j++)
		if (x1 > x0) std::memset(dst.Lock() + (ptrdiff_t)j * dst.Pitch() + (size_t)x0 * (size_t)bpp, 0, (size_t)(x1 - x0) * (size_t)bpp);
}

namespace {
uint16_t *Px16(Surface &s, int x, int y) { return (uint16_t *)(s.Lock() + (ptrdiff_t)y * s.Pitch() + (size_t)x * 2); }
bool In(Surface &s, int x, int y) { return x >= 0 && y >= 0 && x < s.Width() && y < s.Height(); }
}

void Outline(Surface &dst, int l, int t, int r, int b, uint32_t colour)
{
	if (!dst.HasPixels() || dst.Depth() != 16 || r - l < 2 || b - t < 2) return;   // (as pbwin's Rectangle)
	uint16_t v = (uint16_t)SolidPixel(dst, colour);
	for (int x = l; x < r; x++) {
		if (In(dst, x, t)) *Px16(dst, x, t) = v;
		if (In(dst, x, b - 1)) *Px16(dst, x, b - 1) = v;
	}
	for (int y = t + 1; y < b - 1; y++) {
		if (In(dst, l, y)) *Px16(dst, l, y) = v;
		if (In(dst, r - 1, y)) *Px16(dst, r - 1, y) = v;
	}
}

void InsideFrame(Surface &dst, int l, int t, int r, int b, int width, bool merge, uint32_t colour)
{
	if (!dst.HasPixels() || dst.Depth() != 16) return;
	uint16_t v = (uint16_t)SolidPixel(dst, colour);
	for (int y = std::max(0, t); y < std::min(dst.Height(), b); y++)
		for (int x = std::max(0, l); x < std::min(dst.Width(), r); x++) {
			bool band = x < l + width || x >= r - width || y < t + width || y >= b - width;
			if (!band) continue;
			uint16_t *p = Px16(dst, x, y);
			// PORT: R2_NOT inverts the 15 colour bits (GDI inverts the unused 16th bit too; nothing reads it)
			*p = merge ? (uint16_t)(*p | v) : (uint16_t)(*p ^ 0x7fff);
		}
}

void InvertBox(Surface &dst, int l, int t, int r, int b)
{
	if (!dst.HasPixels() || dst.Depth() != 16) return;
	for (int y = std::max(0, t); y < std::min(dst.Height(), b); y++)
		for (int x = std::max(0, l); x < std::min(dst.Width(), r); x++) *Px16(dst, x, y) ^= 0x7fff;
}

} // namespace gdi98

// ================================================================ TU 71
int ParsePuzzleData(HWND hwnd, const uint8_t *data, size_t total)   // 0x4a40d0
{
	Globals &g = G();
	FocusPointObject *bw = Wnd();
	if (g.rec.count != 0 || g.picture || bw->m_hasPicture) {
		if (g.solved == 0) {
			if (MessageBoxA(hwnd, "Current puzzle has not been solved!\n Load a new one anyway?", "Warning", 0x34) != 6) return 0;
		}
		g.picture.reset();
		bw->m_picture.clear();
		bw->m_hasPicture = false;
		for (int i = 0; i < g.rec.count && i < 0x90; i++) g.table[(size_t)i].reset();
		g.rec.count = 0;
	}
	// the 64-byte header copy compared with lstrcmpA (PORT: bounded to the 0x40 bytes and to the data)
	char hdr[0x41] = {};
	if (total >= 4 + 0x40) std::memcpy(hdr, data + 4, 0x40);
	if (total >= 4 + 0x160 && std::strcmp(hdr, kSignature) == 0) {
		int32_t n = I32(data);
		// PORT: the block length and the piece count are bounded by the data (the exe trusted the file)
		if (n < 0x160 || (size_t)n + 4 > total) n = (int32_t)std::min<size_t>(total - 4, (size_t)std::max<int32_t>(n, 0x160));
		size_t sz = total - (size_t)n - 4;
		const uint8_t *pic = data + n + 4;
		bw->m_picture.assign(pic, pic + sz);
		bw->m_hasPicture = true;
		g.rec.Read(data + 4 + 0x40);
		int maxCount = (int)std::min<size_t>(0x90, ((size_t)n - 0x160) / Piece::kBytes);
		if (g.rec.count < 0) g.rec.count = 0;
		if (g.rec.count > maxCount) g.rec.count = maxCount;   // PORT: the exe's table holds 0x90
		for (int i = 0; i < g.rec.count; i++) {
			g.table[(size_t)i].reset(new Piece);
			g.table[(size_t)i]->state = 0;
		}
		for (int i = 0; i < g.rec.count; i++) g.table[(size_t)i]->Read(data + 4 + 0x160 + (size_t)i * Piece::kBytes);
		g.picture.reset(new Surface);
		g.picture->Decode(bw->m_picture.data(), bw->m_picture.size(), 1);
		return 1;
	}
	MessageBoxA(hwnd, "Invalid file header!", nullptr, 0x30);
	return 0;
}

void LoadBackdrop()   // 0x4a4380
{
	Globals &g = G();
	if (!g.backdrop) {
		g.backdrop.reset(new Surface);
		g.backdrop->Load("312.bmp", Wnd()->m_dirType, 0, 0, 1);
	}
}

// ================================================================ TU 72
void SetMode(int mode)   // 0x4a45b0
{
	Globals &g = G();
	if (mode == 1) {
		for (int i = 0; i < g.rec.count; i++) {
			g.P(i)->x += g.playX - 0x10;
			g.P(i)->y += g.playY - 0x10;
		}
		g.rec.x = g.playX;
		g.rec.y = g.playY;
		g.drawX = g.phaseX;
		g.drawY = g.phaseY;
	} else {
		for (int i = 0; i < g.rec.count; i++) {
			g.P(i)->x += 0x10 - g.playX;
			g.P(i)->y += 0x10 - g.playY;
		}
		g.rec.x = 0x10;
		g.rec.y = 0x10;
		g.drawX = 0;
		g.drawY = 0;
	}
	g.rec.mode = mode;
}

int AllocBoardObjects(void *owner)   // 0x4a46b0
{
	Globals &g = G();
	g.lastExtra = owner ? 1 : 0;
	g.swapA.reset(new SwapSprite);
	g.swapB.reset(new SwapSprite);
	for (auto &s : g.spr) s.reset(new Surface(0x1e, 0x1e, 0x10));
	g.compose.reset(new Surface(0x240, 0x1e0, 0x10));
	g.border.reset(new Surface);
	g.border->Load("border.bmp", Wnd()->m_dirType, 0, 0, 1);
	LoadBackdrop();
	Wnd()->DrawGridDots();
	g.rec.mode = 1;
	g.rec.grid = 1;
	g.rec.animate = 1;
	return 1;
}

namespace {
void CursorEnsure()   // the keyboard cursor picked at the board centre when there is none (inline in HandleInput)
{
	Globals &g = G();
	if (g.cursor == nullptr && (g.cursor = CentrePiece()) != nullptr) {
		Wnd()->PlaySoundId(0xcec);
		DrawCursorFrame(g.cursor);
	}
}
void CursorMove(Piece *p)   // the keyboard / hover cursor moves to p (inline)
{
	Globals &g = G();
	if (p == g.cursor) return;
	if (g.cursor) {
		Repaint(g.cursor);
		if (g.cursor == g.selected) DrawSelectionFrame(g.selected);
	}
	g.cursor = p;
	if (p) {
		Wnd()->PlaySoundId(0xcec);
		DrawCursorFrame(g.cursor);
	}
}
void HintPromptOff()
{
	TraceScope ts("prompt", {});
	Wnd()->ShowPrompt("", kPromptPos, 0x270);
}
// the swap of a selected piece and another one, as the click and the key do (both arms of HandleInput)
void SwapSelectedWith(Piece *p, bool key)
{
	Globals &g = G();
	if (g.cursor) {
		Repaint(g.cursor);
		g.cursor = nullptr;
	}
	DrawSelectionFrame(g.selected);
	if (key) {
		if (g.rec.animate) {
			Wnd()->PlaySoundId(0xcef);
			StartSwapAnimation(g.selected, p);
		} else {
			Wnd()->PlaySoundId(0xcf0);
		}
	} else {
		if (g.rec.animate == 0) Wnd()->PlaySoundId(0xcf0);
		else Wnd()->PlaySoundId(0xcef);
		if (g.rec.animate) StartSwapAnimation(g.selected, p);
	}
	SwapPieceRects(g.selected, p);
	g.lastA = g.selected;
	g.lastB = p;
	g.cursor = g.selected;
	if (!g.rec.animate) {
		Repaint(g.selected);
		Repaint(p);
		Wnd()->ShowNextTip(0);
	}
	g.selected = nullptr;
	if (!g.animating && CheckSolved() == 1) {
		Wnd()->RefreshBoard();
		Wnd()->DrawGridOverlay();
		Wnd()->OnSolved(1);
	}
}
} // namespace

int HandleInput(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, int extra)   // 0x4a48a0 (equivalent row)
{
	Globals &g = G();
	g.lastExtra = extra;
	if (g.tipIndex == -1) Wnd()->ShowNextTip(0);
	switch (msg) {
	case WM_DESTROY:
		NoteDestroy();
		return 0;
	case WM_ACTIVATE:
		return 0;
	case WM_KEYDOWN:
		if (g.rec.mode == 0) {
			// PORT: the editor's Delete key (mode 0 is never reached in play; see the header)
			PG().log.push_back("focus: editor key");
		}
		if (g.rec.mode != 1 || g.animating || !g.rec.count) return 1;
		if (g.hintMode) break;
		switch (wp) {
		case VK_UP:
			CursorEnsure();
			CursorMove(NeighbourUp(g.cursor));
			break;
		case VK_DOWN:
			CursorEnsure();
			CursorMove(NeighbourDown(g.cursor));
			break;
		case VK_LEFT:
			CursorEnsure();
			CursorMove(NeighbourLeft(g.cursor));
			break;
		case VK_RIGHT:
			CursorEnsure();
			CursorMove(NeighbourRight(g.cursor));
			break;
		case VK_RETURN:
		case VK_SPACE: {
			if (g.cursor == nullptr) break;
			int x = g.cursor->CentreX(), y = g.cursor->CentreY();
			if (g.selected == nullptr) {
				if (g.cursor) {
					Repaint(g.cursor);
					g.cursor = nullptr;
				}
				g.selected = PieceAt(x, y);
				if (g.selected == nullptr) break;
				DrawSelectionFrame(g.selected);
				Wnd()->PlaySoundId(0xced);
				break;
			}
			Piece *p = PieceAt(x, y);
			if (p == g.selected || p == nullptr) {
				Repaint(g.selected);
				g.selected = nullptr;
				DrawCursorFrame(g.cursor);
				Wnd()->PlaySoundId(0xcee);
				break;
			}
			SwapSelectedWith(p, true);
			if (!Live()) return 0;   // PORT: the success box's Continue ended the puzzle (the exe read freed globals here)
			if (g.rec.animate) break;
			if (!g.cursor) break;
			DrawCursorFrame(g.cursor);
			break;
		}
		default:
			return 1;
		}
		return 0;
	case WM_LBUTTONDOWN: {
		if (g.rec.mode == 0) {
			PG().log.push_back("focus: editor button");   // PORT: the editor's rubber band / drag (not ported)
			return 1;
		}
		if (g.rec.mode != 1) return 0;
		if (g.animating) return 0;
		if (g.solved) return 0;
		unsigned x = (unsigned)(lp & 0xffff), y = (unsigned)((uint32_t)lp >> 16 & 0xffff);
		if (g.selected == nullptr) {
			if (g.cursor) {
				Repaint(g.cursor);
				g.cursor = nullptr;
			}
			g.selected = PieceAt((int)x, (int)y);
			if (g.selected) {
				if (g.hintMode) {
					g.hintMode = false;
					HintPromptOff();
					FocusPointObject *a = g.live;
					a->m_host->AfterHintUsed(ApplyHint(true));
					if (g.animating) return 0;
					if (CheckSolved() != 1) return 0;
					Wnd()->RefreshBoard();
					Wnd()->DrawGridOverlay();
					Wnd()->OnSolved(1);
					return 0;
				}
				DrawSelectionFrame(g.selected);
				Wnd()->PlaySoundId(0xced);
				return 0;
			}
			if (!g.hintMode) return 0;
			g.hintMode = false;
			HintPromptOff();
			g.live->m_host->AfterHintUsed(false);
			return 0;
		}
		Piece *p = PieceAt((int)x, (int)y);
		if (p == g.selected || p == nullptr) {
			Repaint(g.selected);
			g.selected = nullptr;
			Wnd()->PlaySoundId(0xcee);
			return 0;
		}
		SwapSelectedWith(p, false);
		if (!Live()) return 0;   // PORT: as above
		if (g.rec.animate) return 0;
		if (!g.cursor) return 0;
		DrawCursorFrame(g.cursor);
		return 0;
	}
	case WM_RBUTTONDOWN:
		if (g.rec.mode != 0) break;
		PG().log.push_back("focus: editor diagnostics");   // PORT: the editor's right button (not ported)
		break;
	case WM_LBUTTONUP:
		if (g.rec.mode == 0) {
			PG().log.push_back("focus: editor button up");   // PORT: (not ported)
			break;
		}
		if (g.rec.mode == 1 && g.buttonDown) {
			if (g.animating) break;
			if (g.solved) break;
			unsigned x = (unsigned)(lp & 0xffff), y = (unsigned)((uint32_t)lp >> 16 & 0xffff);
			g.buttonDown = 0;
			if (g.savedCursor) {
				SetCursor(g.savedCursor);
				g.savedCursor = nullptr;
				g.dragCursor = nullptr;
			}
			Piece *p = PieceAt((int)x, (int)y);
			if (!p) break;
			if (p == g.selected) break;
			{
				TraceScope ts("send", {});
				SendMessageA(hwnd, WM_LBUTTONDOWN, (WPARAM)-1, lp);   // the drag's drop: a click on the piece under the pointer
			}
			break;
		}
		[[fallthrough]];   // the exe's case falls into WM_MOUSEMOVE (a button-up without a drag moves the hover cursor)
	case WM_MOUSEMOVE:
		if (g.rec.mode == 0) {
			PG().log.push_back("focus: editor move");   // PORT: (not ported)
			break;
		}
		if (g.rec.mode != 1) break;
		if (g.animating || g.solved) break;
		CursorMove(PieceAt((int)(lp & 0xffff), (int)((uint32_t)lp >> 16 & 0xffff)));
		if (!g.selected) return 0;
		if (!(wp & MK_LBUTTON)) return 0;
		g.buttonDown = 1;
		g.dragCursor = LoadCursorA(Wnd()->m_hInst, MAKEINTRESOURCEA(0x70));
		if (g.dragCursor) g.savedCursor = SetCursor(g.dragCursor);
		return 0;
	case WM_RBUTTONUP:
		if (g.rec.mode == 0) ResetView();
		break;
	case 0x30f:   // WM_QUERYNEWPALETTE
		return 0;
	}
	return 1;
}

void ClearSelectionMarks()   // 0x4a5770
{
	Globals &g = G();
	for (int i = 0; i < g.rec.count; i++)
		if (g.P(i)->state == 1) DrawHandles(g.P(i), 0);
}

void SwapPieceRects(Piece *a, Piece *b)   // 0x4a57b0
{
	int x = a->x, y = a->y, w = a->w, h = a->h;
	a->x = b->x;
	a->y = b->y;
	a->w = b->w;
	a->h = b->h;
	b->x = x;
	b->y = y;
	b->w = w;
	b->h = h;
}

void RemoveDegeneratePieces()   // 0x4a5c20
{
	Globals &g = G();
	for (;;) {
		int i;
		for (i = 0; i < g.rec.count; i++) {
			Piece *p = g.P(i);
			if (p->w <= 0 || p->h <= 0 || p->sw <= 0 || p->sh <= 0) break;
		}
		if (i == g.rec.count) return;
		g.table[(size_t)i].reset();
		g.rec.count--;
		for (int j = i; j < g.rec.count; j++) g.table[(size_t)j] = std::move(g.table[(size_t)j + 1]);
	}
}

int CheckSolved()   // 0x4a5ca0
{
	Globals &g = G();
	g.solved = 0;
	for (int i = 0; i < g.rec.count; i++) {
		// ORIGINAL QUIRK kept: abs(slot - board) MINUS the home offset: a piece left of / above its home passes
		if (std::abs(g.P(i)->x - g.rec.x) - g.P(i)->sx >= 3) return 0;
		if (std::abs(g.P(i)->y - g.rec.y) - g.P(i)->sy >= 3) return 0;
	}
	Wnd()->m_host->SetMode(0);
	g.solved = -1;
	return 1;
}

void NoteDestroy() { G().windowGone = 1; }   // 0x4a5d30

bool ApplyHint(bool hasStrings)   // 0x4a5d40
{
	Globals &g = G();
	bool r = false;
	if (g.selected != nullptr && g.rec.mode == 1) {
		Piece *n = PieceInHomeOf(g.selected);
		if (n == g.selected) {
			Repaint(g.selected);
			g.selected = nullptr;
			std::string caption = LangString(0xcea), text = LangString(0xce9);
			if (hasStrings && !caption.empty() && !text.empty()) {
				TraceScope ts("message", {});
				Wnd()->ShowMessage(text, caption);
			}
			r = true;
		} else if (n == nullptr) {
			Repaint(g.selected);
			g.selected = nullptr;
		} else {
			DrawSelectionFrame(g.selected);
			r = true;
			if (g.rec.animate != 0) StartSwapAnimation(g.selected, n);
			SwapPieceRects(g.selected, n);
			if (g.rec.animate == 0) {
				Repaint(g.selected);
				Repaint(n);
			}
			Wnd()->DrawGridOverlay();
			g.selected = nullptr;
		}
	}
	return r;
}

void AutoSolveStep()   // 0x4a5e90
{
	Globals &g = G();
	if (g.autoSolving != 0) return;
	g.freeUsed = 1;
	if (g.selected != nullptr) {
		Repaint(g.selected);
		g.selected = nullptr;
	}
	if (g.cursor != nullptr) {
		Repaint(g.cursor);
		g.cursor = nullptr;
	}
	g.lastA = nullptr;
	g.lastB = nullptr;
	for (int i = 0; i != g.rec.count; i++) {
		Piece *n = PieceInHomeOf(g.P(i));
		if (n != g.P(i) && n != nullptr) {
			if (g.rec.animate != 0) StartSwapAnimation(g.P(i), n);
			SwapPieceRects(g.P(i), n);
			g.autoSolving = 1;
			if (g.rec.animate == 0) {
				Repaint(g.P(i));
				Repaint(n);
				Wnd()->DrawGridOverlay();
			}
			return;
		}
	}
}

void AutoSwapOne()   // 0x4a5f70
{
	Globals &g = G();
	for (int i = 0; i != g.rec.count; i++) {
		Piece *r = PieceInHomeOf(g.P(i));
		if (r != g.P(i) && r != nullptr) {
			if (g.rec.animate != 0) StartSwapAnimation(g.P(i), r);
			SwapPieceRects(g.P(i), r);
			if (g.rec.animate != 0) return;
			Repaint(g.P(i));
			Repaint(r);
			Wnd()->DrawGridOverlay();
			return;
		}
	}
}

void EnterPlayMode(int w, int h)   // 0x4a6000
{
	Globals &g = G();
	g.rec.mode = 1;
	g.rec.grid = 1;
	int x = (w - g.rec.w) / 2;
	g.rec.animate = 1;
	g.playX = x;
	if (x < 0) {
		x = 0;
		g.playX = x;
	}
	int y = (h - g.rec.h) / 2;
	g.playY = y;
	if (y < 0x10) {
		y = 0x10;
		g.playY = y;
	}
	g.phaseX = x % 16;
	g.phaseY = y % 16;
	SetMode(1);
	RemoveDegeneratePieces();
	for (int i = 0; i < g.rec.count; i++) g.startSet[(size_t)i] = true;
	for (int i = 0; i < g.rec.count; i++) {
		g.start[(size_t)i].x = g.P(i)->x;
		g.start[(size_t)i].y = g.P(i)->y;
		g.start[(size_t)i].w = g.P(i)->w;
		g.start[(size_t)i].h = g.P(i)->h;
	}
	ClearSelectionMarks();
	g.selected = nullptr;
	Wnd()->ClearBoardArea();
	Wnd()->PaintBackdrop();
	Wnd()->BlitBoard();
	Wnd()->DrawGridDots();
	Wnd()->DrawGridOverlay();
	g.solved = 0;
}

void ResetView()   // 0x4a6160 (through the thunk 0x4a2720)
{
	ClearSelectionMarks();
	G().selected = nullptr;
	Wnd()->ClearBoardArea();
	Wnd()->PaintBackdrop();
	Wnd()->BlitBoard();
	Wnd()->DrawGridDots();
	Wnd()->DrawGridOverlay();
}

void RestoreInitialLayout()   // 0x4a6190
{
	Globals &g = G();
	for (int i = 0; i < g.rec.count; i++) {
		g.P(i)->x = g.start[(size_t)i].x;
		g.P(i)->y = g.start[(size_t)i].y;
		g.P(i)->w = g.start[(size_t)i].w;
		g.P(i)->h = g.start[(size_t)i].h;
		g.P(i)->state = 0;
	}
	g.selected = nullptr;
	g.lastA = nullptr;
	g.lastB = nullptr;
}

// ================================================================ TU 73
Piece *PieceAt(int x, int y)   // 0x4a6380
{
	Globals &g = G();
	for (int i = 0; i < g.rec.count; i++) {
		int qx = g.P(i)->x, qy = g.P(i)->y;
		if (x >= qx && x < g.P(i)->w + qx && y >= qy && y < g.P(i)->h + qy) {
			g.grabX = x - qx;
			g.grabY = y - qy;
			return g.P(i);
		}
	}
	return nullptr;
}

Piece *PieceInHomeOf(const Piece *pc)   // 0x4a6500
{
	Globals &g = G();
	for (int i = 0; i < g.rec.count; i++) {
		int tx = pc->sx + g.rec.x;
		if (tx == g.P(i)->x && pc->sy + g.rec.y == g.P(i)->y) return g.P(i);
	}
	return nullptr;
}

Piece *CentrePiece()   // 0x4a6550
{
	Globals &g = G();
	int x0 = g.rec.w / 2 + g.rec.x - 0x60, x1 = g.rec.w / 2 + g.rec.x + 0x60;
	int y0 = g.rec.h / 2 + g.rec.y - 0x60, y1 = g.rec.h / 2 + g.rec.y + 0x60;
	for (int i = 0; i < g.rec.count; i++) {
		int v = g.P(i)->x;
		if (v > x0 && v < x1) {
			v = g.P(i)->y;
			if (v > y0 && v < y1) return g.P(i);
		}
	}
	return g.P(0);
}

Piece *NeighbourUp(Piece *p)   // 0x4a65e0
{
	Piece *r = PieceAt(p->x + 2, p->y - 2);
	return r ? r : p;
}
Piece *NeighbourDown(Piece *p)   // 0x4a6600
{
	Piece *r = PieceAt(p->w + p->x - 2, p->h + p->y + 2);
	return r ? r : p;
}
Piece *NeighbourLeft(Piece *p)   // 0x4a6630
{
	Piece *r = PieceAt(p->x - 2, p->h + p->y - 2);
	return r ? r : p;
}
Piece *NeighbourRight(Piece *p)   // 0x4a6650
{
	Piece *r = PieceAt(p->w + p->x + 2, p->y + 2);
	return r ? r : p;
}

void DrawSelectionFrame(Piece *p)   // 0x4a6790: PS_INSIDEFRAME 4, yellow, R2_MERGEPEN, null brush
{
	TraceScope ts("sel", {IndexOf(p)});
	if (G().solved != 0) return;
	gdi98::InsideFrame(Work(), p->x, p->y, p->w + p->x, p->h + p->y, 4, true, 0xffff);
	Invalidate(p->x - 1, p->y - 1, p->w + 1 + p->x, p->h + 1 + p->y);
}

void DrawFrame(Piece *p)   // 0x4a6970: the grid colour, 1-pixel pen, null brush
{
	TraceScope ts("frame", {IndexOf(p)});
	if (G().solved != 0) return;
	gdi98::Outline(Work(), p->x, p->y, p->w + p->x, p->h + p->y, GridColour());
	Invalidate(p->x, p->y, p->x + p->w, p->y + p->h);
}

void DrawHandles(Piece *p, int m)   // 0x4a6a70: four 7 x 7 boxes under R2_NOT (black pen, solid black brush)
{
	TraceScope ts("handles", {IndexOf(p), m});
	Surface &w = Work();
	int l = p->x - 3, t = p->y - 3;
	gdi98::InvertBox(w, l, t, l + 7, t + 7);
	l = p->w + p->x - 3;
	t = p->y - 3;
	gdi98::InvertBox(w, l, t, l + 7, t + 7);
	l = p->w + p->x - 3;
	t = p->h + p->y - 3;
	gdi98::InvertBox(w, l, t, l + 7, t + 7);
	l = p->x - 3;
	t = p->h + p->y - 3;
	gdi98::InvertBox(w, l, t, l + 7, t + 7);
	p->state = m;
	Invalidate(p->x - 3, p->y - 3, p->w + p->x + 4, p->h + p->y + 4);
}

void RememberHome(Piece *p)   // 0x4a6e90
{
	Globals &g = G();
	p->sx = p->x - g.rec.x;
	p->sy = p->y - g.rec.y;
	p->sw = p->w;
	p->sh = p->h;
	if (p->sx > g.rec.w) p->sx = 0;
	if (p->sy > g.rec.h) p->sy = 0;
}

void Repaint(Piece *p)   // 0x4a6ee0
{
	TraceScope ts("repaint", {IndexOf(p)});
	Globals &g = G();
	if (!g.picture) return;
	if (g.rec.mode == 1) gdi98::StretchBlt(Work(), p->x, p->y, p->w, p->h, g.picture.get(), p->sx, p->sy, p->sw, p->sh);
	if (g.rec.grid != 0 && g.animating == 0) {
		DrawFrame(p);
		return;
	}
	Invalidate(p->x, p->y, p->w + p->x, p->h + p->y);
}

void DrawCursorFrame(Piece *p)   // 0x4a7010: PS_INSIDEFRAME 2 under R2_NOT, null brush
{
	TraceScope ts("cur", {IndexOf(p)});
	if (G().solved != 0) return;
	gdi98::InsideFrame(Work(), p->x, p->y, p->w + p->x, p->h + p->y, 2, false, 0xff);
	Invalidate(p->x - 1, p->y - 1, p->w + 1 + p->x, p->h + 1 + p->y);
}

// ================================================================ TU 75
void SwapSprite::AssignPiece(const Piece &o)   // 0x4a7ce0
{
	if (&o != this) static_cast<Piece &>(*this) = o;
}

void StartSwapAnimation(Piece *a, Piece *b)   // 0x4a7490
{
	Globals &g = G();
	SwapSprite *A = g.swapA.get(), *B = g.swapB.get();
	A->AssignPiece(*a);
	A->ox = 0;
	A->oy = 0;
	A->dw = a->w << 8;
	A->dh = a->h << 8;
	B->AssignPiece(*b);
	B->ox = 0;
	B->oy = 0;
	B->dw = b->w << 8;
	B->dh = b->h << 8;
	A->large = g.spr[0].get();   // g_005bd834 = g_005bd784's DC
	B->large = g.spr[1].get();   // g_005bd838 = g_005bd788's
	A->small = g.spr[2].get();   // g_005bd848 = g_005bd78c's
	B->small = g.spr[3].get();   // g_005bd84c = g_005bd790's
	A->otherW = B->w;
	A->otherH = B->h;
	B->otherW = A->w;
	B->otherH = A->h;
	A->cx = A->w / 2 + A->x;
	A->cy = A->h / 2 + A->y;
	B->cx = B->w / 2 + B->x;
	B->cy = B->h / 2 + B->y;
	A->dx = ((B->cx - A->cx) * 0x100) / 0x28;
	A->dy = ((B->cy - A->cy) * 0x100) / 0x28;
	B->dx = -A->dx;
	B->dy = -A->dy;
	A->shrinkW = ((A->w - 0x1e) * 0x100) / 0xf;
	A->shrinkH = ((A->h - 0x1e) * 0x100) / 0xf;
	A->growW = ((A->otherW - 0x1e) * 0x100) / 0xf;
	A->growH = ((A->otherH - 0x1e) * 0x100) / 0xf;
	B->shrinkW = ((B->w - 0x1e) * 0x100) / 0xf;
	B->shrinkH = ((B->h - 0x1e) * 0x100) / 0xf;
	B->growW = ((B->otherW - 0x1e) * 0x100) / 0xf;
	B->growH = ((B->otherH - 0x1e) * 0x100) / 0xf;
	g.animStep = 0;
	g.animMove = 0;
	g.animPhase = 1;
	g.animating = 1;
}

void StepSwapAnimation()   // 0x4a7800
{
	Globals &g = G();
	SwapSprite *A = g.swapA.get(), *B = g.swapB.get();
	if (g.animating == 0) {
		if (g.autoSolving == 0) return;
		if (CheckSolved() != 0) {
			Wnd()->RefreshBoard();
			Wnd()->DrawGridOverlay();
			Wnd()->OnSolved(1);
			G().autoSolving = 0;
			return;
		}
		AutoSwapOne();
		return;
	}
	if (g.animStep > 0 || g.animPhase != 3) {
		if (g.animStep >= 0xf) {
			if (g.animPhase == 1) {
				A->px = A->x * 0x100 + A->ox;
				A->py = A->y * 0x100 + A->oy;
				B->px = B->x * 0x100 + B->ox;
				B->py = B->y * 0x100 + B->oy;
				A->SaveUnder();
				B->SaveUnder();
				A->GrabSmall();
				B->GrabSmall();
				A->ClearLarge();
				B->ClearLarge();
				int x = A->x, y = A->y, w = A->w, h = A->h;
				A->x = B->x;
				A->y = B->y;
				A->w = B->w;
				A->h = B->h;
				B->x = x;
				B->y = y;
				B->w = w;
				B->h = h;
				g.animPhase = 2;
			}
		} else if (g.animPhase == 1) {
			A->dw = A->dw - A->shrinkW;
			A->dh = A->dh - A->shrinkH;
			A->ox = (A->w * 0x100 - A->dw) >> 1;
			A->oy = (A->h * 0x100 - A->dh) >> 1;
			A->DrawZoomed();
			B->dw = B->dw - B->shrinkW;
			B->dh = B->dh - B->shrinkH;
			B->ox = (B->w * 0x100 - B->dw) >> 1;
			B->oy = (B->h * 0x100 - B->dh) >> 1;
			B->DrawZoomed();
			g.animStep = g.animStep + 1;
			return;
		}
		if (g.animPhase == 2) {
			A->RestoreUnder();
			B->RestoreUnder();
			A->px = A->px + A->dx;
			A->py = A->py + A->dy;
			B->px = B->px + B->dx;
			B->py = B->py + B->dy;
			A->SaveUnder();
			B->SaveUnder();
			A->BlitSmall();
			B->BlitSmall();
			g.animMove = g.animMove + 1;
			if (g.animMove < 0x28) return;
			g.animPhase = 3;
			return;
		}
		if (g.animPhase != 3) return;
		A->dw = A->dw + A->growW;
		A->dh = A->dh + A->growH;
		A->ox = (A->w * 0x100 - A->dw) >> 1;
		A->oy = (A->h * 0x100 - A->dh) >> 1;
		A->DrawZoomed();
		B->dw = B->dw + B->growW;
		B->dh = B->dh + B->growH;
		B->ox = (B->w * 0x100 - B->dw) >> 1;
		B->oy = (B->h * 0x100 - B->dh) >> 1;
		B->DrawZoomed();
		g.animStep = g.animStep - 1;
		return;
	}
	A->FinalBlit();
	B->FinalBlit();
	A->Outline();
	B->Outline();
	g.animating = 0;
	PickCursorAtPointer();
	int r = CheckSolved();
	if (r == 1) {
		Wnd()->RefreshBoard();
		Wnd()->DrawGridOverlay();
		Wnd()->OnSolved(1);
		if (!Live()) return;   // PORT: the success box's Continue ended the puzzle (the exe went on in freed memory)
		G().autoSolving = 0;
	} else if (g.autoSolving != 0) {
		AutoSwapOne();
		goto L_92a;
	}
	Wnd()->ShowNextTip(0);
L_92a:
	if (G().cursor == nullptr) return;
	DrawCursorFrame(G().cursor);
}

void PickCursorAtPointer()   // 0x4a7ca0
{
	HWND hWnd = Wnd()->m_hwndPuzzle;
	POINT pt;
	GetCursorPos(&pt);
	ScreenToClient(hWnd, &pt);
	G().cursor = PieceAt(pt.x, pt.y);
}

namespace {
int Which(const SwapSprite *s) { return s == G().swapA.get() ? 0 : s == G().swapB.get() ? 1 : -1; }
#define SPRITE_TRACE(name) TraceScope ts(name, {Which(this), x, y, w, h, px, py, ox, oy, dw, dh})
}

void SwapSprite::DrawZoomed()   // 0x4a7d30
{
	SPRITE_TRACE("zoomed");
	Globals &g = G();
	if (!g.picture) return;
	gdi98::PatBlack(*g.compose, 0, 0, w, h);
	gdi98::StretchBlt(*g.compose, ox >> 8, oy >> 8, dw >> 8, dh >> 8, g.picture.get(), sx, sy, sw, sh);
	Work().BitBlt(x, y, w, h, g.compose.get(), 0, 0, kRopSrcCopy);
	Invalidate(x, y, w + x, h + y);
}

void SwapSprite::GrabSmall()   // 0x4a7e50
{
	SPRITE_TRACE("grab");
	Globals &g = G();
	if (!g.picture) return;
	gdi98::StretchBlt(*small, 0, 0, 0x1e, 0x1e, g.picture.get(), sx, sy, sw, sh);
}

void SwapSprite::BlitSmall()   // 0x4a7eb0
{
	SPRITE_TRACE("small");
	Work().BitBlt(px >> 8, py >> 8, 0x1e, 0x1e, small, 0, 0, kRopSrcCopy);
	int l = px >> 8, t = py >> 8;
	Invalidate(l, t, l + 0x1e, t + 0x1e);
}

void SwapSprite::SaveUnder()   // 0x4a7f40
{
	SPRITE_TRACE("save");
	saveX = px;
	saveY = py;
	int sz = dw;
	saveW = sz;
	saveH = sz;
	large->BitBlt(0, 0, sz >> 8, sz >> 8, &Work(), px >> 8, py >> 8, kRopSrcCopy);
}

void SwapSprite::RestoreUnder()   // 0x4a7fb0
{
	SPRITE_TRACE("restore");
	Work().BitBlt(saveX >> 8, saveY >> 8, saveW >> 8, saveH >> 8, large, 0, 0, kRopSrcCopy);
	int l = saveX >> 8, t = saveY >> 8;
	Invalidate(l, t, (saveW >> 8) + l, (saveH >> 8) + t);
}

void SwapSprite::ClearLarge()   // 0x4a8050
{
	SPRITE_TRACE("clear");
	gdi98::PatBlack(*large, 0, 0, 0x3c, 0x3c);
}

void SwapSprite::FinalBlit()   // 0x4a8070
{
	SPRITE_TRACE("final");
	Globals &g = G();
	if (!g.picture) return;
	gdi98::StretchBlt(Work(), x, y, w, h, g.picture.get(), sx, sy, sw, sh);
	Invalidate(x, y, w + x, h + y);
}

void SwapSprite::Outline()   // 0x4a8130
{
	SPRITE_TRACE("outline");
	if (G().rec.grid == 0) return;
	gdi98::Outline(Work(), x, y, w + x, h + y, GridColour());
	Invalidate(x, y, w + x, h + y);
}

} // namespace focus
} // namespace pb
