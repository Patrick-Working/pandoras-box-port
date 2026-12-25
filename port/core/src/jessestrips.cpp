// jessestrips.cpp -- M31 (PORT-JS): CJesseStripsObject, the Jesse's Strips puzzle (pb/jessestrips.h; src_tu/tu078_jessestrips.cpp,
// tu079_jessestrips2.cpp). Every function names the exe's address; "PORT:" marks a deviation. M35 (PORT-JS2, docs/PORT_M35.md): the
// drawing ported from the exe's code (it replaces M31's stand-ins: plain copies without tints, turns, shadows, frames or grid lines).
#include "pb/jessestrips.h"
#include "pb/disk.h"
#include "pb/evlog.h"
#include "pb/multi.h"
#include "pb/strings.h"

#include "pb/surface_gdi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace pb {
namespace js {

using namespace pbwin;

bool g_solved = true;   // g_005ae1c0: 1 in the exe's .data until InitPuzzle clears it

namespace {
const char *const kFile = "puzzle.jes";             // g_005a9b94
const POINT kPrompt{0x2a, 0x3b};                    // s_promptPos 0x5bd980
const RECT kBoard{0x25, 0x2b, 0x265, 0x20b};        // s_board 0x5bd9f8
const RECT kTabStrip{0x2e, 8, 0x1bd, kTabsBottom};         // s_tabStrip 0x5bd970
const RECT kTab[5] = {{0x2e, 8, 0x7d, 0x2a}, {0x7e, 8, 0xcd, 0x2a}, {0xce, 8, 0x11d, 0x2a}, {0x11e, 8, 0x16d, 0x2a}, {0x16e, 8, 0x1bd, 0x2a}};   // s_tab0 .. 4
const RECT kLabel[5] = {{0x2e, 0x2b, 0x7d, 0x38}, {0x7e, 0x2b, 0xcd, 0x38}, {0xce, 0x2b, 0x11d, 0x38}, {0x11e, 0x2b, 0x16d, 0x38}, {0x16e, 0x2b, 0x1bd, 0x38}};   // s_label0 .. 4
const unsigned kRotateKey = 0x231f;                 // the Rotate button
const unsigned kGridSetting = 0x231e;               // the persisted grid overlay
const UINT_PTR kTimer = 8999;                       // the tab-hover window timer
// the art (exe 0x5ae1d4 .. 0x5ae258: file names of the type's folder)
const char *const kArt[12] = {"background.bmp", "tab1.bmp", "tab1h.bmp", "tab2.bmp", "tab2h.bmp", "tab3.bmp", "tab3h.bmp", "tab4.bmp", "tab4h.bmp",
                              "tab5.bmp", "tab5h.bmp", "screws.bmp"};

inline int FtoL(double v) { return (int)(int64_t)v; }   // __ftol: truncation toward zero

bool LangText(uint32_t id, std::string &out)   // CStr::LoadString(id, m_hStrings): the language module
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Lang, id, out);
}

bool ExeText(uint32_t id, std::string &out)    // CStr::LoadString(id, m_hInstance): the exe's own table
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Exe, id, out);
}

CButton *FindButton(unsigned key)   // the registry lookup (map::find 0x468870) + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

void InvalidateR(HWND h, int l, int t, int r, int b)
{
	RECT rc{l, t, r, b};
	InvalidateRect(h, &rc, 0);
}

uint32_t U32(const std::vector<uint8_t> &b, size_t o) { return (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; }
void Put32(std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i))); }

ExeTables g_tables;
bool g_tablesRead = false;

// GDI1 begin: M35's three local GDI calls (the width-2 pen's LineTo and Rectangle, FrameRect) are pbwin's now (win_gdi.cpp: LineTo /
// Rectangle with the shared pen rule pb::gdi::WideSegment, MEASURED: a width-2 pen covers c - 1 and c across a line through c, from the
// start - 1 to the end along it; FrameRect moved as it was): docs/GDI_M1.md rule 1.
// GDI1 end
} // namespace

// ================================================================ the exe's tables (read from bin/PANDORA.EUL at run time)
bool ReadExeTables(const std::vector<uint8_t> &d, ExeTables &t)
{
	t.ok = false;
	if (d.size() < 0x40) return false;
	uint32_t pe = U32(d, 0x3c);
	if ((size_t)pe + 0xf8 > d.size()) return false;
	unsigned nsec = (unsigned)d[pe + 6] | (unsigned)d[pe + 7] << 8;
	unsigned opt = (unsigned)d[pe + 20] | (unsigned)d[pe + 21] << 8;
	uint32_t base = U32(d, pe + 52);
	auto at = [&](uint32_t va, uint32_t &v) {
		for (unsigned i = 0; i < nsec; i++) {
			size_t o = (size_t)pe + 24 + opt + 40 * i;
			if (o + 40 > d.size()) return false;
			uint32_t vs = U32(d, o + 8), rva = U32(d, o + 12), rs = U32(d, o + 16), rp = U32(d, o + 20);
			uint32_t lo = base + rva;
			if (va >= lo && va + 4 <= lo + (rs < vs || !vs ? rs : vs)) {
				size_t f = (size_t)rp + (va - lo);
				if (f + 4 > d.size()) return false;
				v = U32(d, f);
				return true;
			}
		}
		return false;
	};
	uint32_t v = 0;
	for (int i = 0; i < 2; i++)
		for (int k = 0; k < 4; k++) {
			if (!at(0x5ae010 + 4 * (4 * i + k), v)) return false;
			t.nextKind[i][k] = (int)v;
		}
	for (int i = 0; i < 10; i++)
		for (int k = 0; k < 10; k++) {
			if (!at(0x5ae030 + 4 * (10 * i + k), v)) return false;
			t.lesson[i][k] = (int)v;
		}
	// M35 (PORT-JS2): the drawing's tables g_005adf80 / g_005adfa8 (5 x JsTint, 8 bytes: the int v, then the bytes r, g, b) and
	// g_005adfd0 (16 ints)
	for (int i = 0; i < 5; i++) {
		ExeTables::Tint *tt[2] = {&t.pieceTint[i], &t.backTint[i]};
		const uint32_t base2[2] = {0x5adf80, 0x5adfa8};
		for (int k = 0; k < 2; k++) {
			uint32_t w = 0;
			if (!at(base2[k] + 8 * i, v) || !at(base2[k] + 8 * i + 4, w)) return false;
			tt[k]->v = v;
			tt[k]->r = (uint8_t)w;
			tt[k]->g = (uint8_t)(w >> 8);
			tt[k]->b = (uint8_t)(w >> 16);
		}
	}
	for (int i = 0; i < 16; i++) {
		if (!at(0x5adfd0 + 4 * i, v)) return false;
		t.rotDeg[i] = (int)v;
	}
	t.ok = true;
	return true;
}

const ExeTables &Tables()
{
	if (!g_tablesRead) {
		g_tablesRead = true;
		const StringTables *st = FW().strings;
		std::string path = st ? st->FoundPath(StringModule::Exe) : std::string();
		DiskFile f;
		if (!path.empty() && f.Open(path, nullptr, true)) {
			std::vector<uint8_t> img(f.Size());
			f.Seek(0, kSeekBegin);
			if (!img.empty() && f.Read(img.data(), (uint32_t)img.size())) ReadExeTables(img, g_tables);
			f.Close();
		}
	}
	return g_tables;
}

void SetTablesForTest(const ExeTables &t)
{
	g_tables = t;
	g_tablesRead = true;
}

// ================================================================ puzzle.jes
bool ParsePuzzleFile(const std::vector<uint8_t> &b, FileData &d)   // LoadPuzzleFile 0x4b6e30's reads (Read01 with explicit sizes)
{
	size_t o = 0;
	auto u32 = [&](uint32_t &v) { if (o + 4 > b.size()) return false; v = U32(b, o); o += 4; return true; };
	auto i32 = [&](int &v) { uint32_t u; if (!u32(u)) return false; v = (int)u; return true; };
	if (!u32(d.size) || !u32(d.version) || !i32(d.cell) || !i32(d.v44) || !i32(d.v48) || !i32(d.v4c) || !i32(d.cols) || !i32(d.rows) ||
	    !i32(d.count) || !i32(d.tray))
		return false;
	if (o + 1 > b.size()) return false;
	d.grid = b[o++];
	// the two names: a 0x202-byte window read at `pos`, the file name, then the picture's name after its zero; the file position is then
	// set to pos + both lengths + 2 (f.v17)
	size_t pos = o;
	auto cstr = [&](size_t at, std::string &s) {
		s.clear();
		size_t end = pos + 0x202 < b.size() ? pos + 0x202 : b.size();
		while (at < end && b[at]) s += (char)b[at++];
	};
	cstr(pos, d.fileName);
	cstr(pos + d.fileName.size() + 1, d.pictureName);
	o = pos + d.fileName.size() + d.pictureName.size() + 2;
	uint32_t cnt[5];
	for (int i = 0; i < 5; i++)
		if (!u32(cnt[i])) return false;
	for (int i = 0; i < 5; i++) {
		d.trays[i].clear();
		for (uint32_t j = 0; j < cnt[i]; j++) {
			uint32_t v;
			if (!u32(v)) return false;
			d.trays[i].push_back(v);
		}
	}
	d.pieces.clear();
	for (uint32_t n = 0; n < (uint32_t)d.count; n++) {   // (unsigned)m_pieceCount
		Piece p;
		if (!i32(p.pos.x) || !i32(p.pos.y) || !i32(p.kind) || !i32(p.savePos.x) || !i32(p.savePos.y) || !i32(p.saveKind) || !i32(p.targetPos.x) ||
		    !i32(p.targetPos.y) || !i32(p.targetDir))
			return false;
		if (o + 1 > b.size()) return false;
		p.placed = b[o++];
		if (!i32(p.length) || !i32(p.src[0]) || !i32(p.src[1]) || !i32(p.src[2]) || !i32(p.src[3])) return false;
		d.pieces.push_back(p);
	}
	int m;
	if (!i32(m)) return false;
	d.cells.clear();
	for (int i = 0; i < m; i++) {
		Cell c;
		if (!i32(c.x) || !i32(c.y)) return false;
		d.cells.push_back(c);
	}
	return true;
}

// ================================================================ CJesseStripsObject
JesseStripsObject *Live() { return dynamic_cast<JesseStripsObject *>(PG().puzzle.get()); }

JesseStripsObject::JesseStripsObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4af7e0
	: CBasePuzzle(host, dirPuzzle, dirType), m_artDir(dirType), m_puzzleDir(dirPuzzle), m_grid((size_t)5 * 45 * 45)
{
}

JesseStripsObject::~JesseStripsObject()   // 0x4afbe0
{
	Teardown();
}

void JesseStripsObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	Cleanup();
}

HWND JesseStripsObject::Start(HINSTANCE inst, HWND parent)   // 0x4b0370
{
	CBasePuzzle::Start(inst, parent);
	if (!CreateBackBuffer(0, 0, 0)) return nullptr;
	if (!CreatePuzzleWindow(0, 0)) return nullptr;
	if (!m_host->Init("")) return nullptr;   // Init_00424ad0(0)
	m_host->Init("");                       // m_host->Init(the title g_005adf64): the port's Init reads no text
	m_target = &m_work;
	m_offscreen.Create(m_work.Width(), m_work.Height(), m_work.Depth());
	InitPuzzle();                           // (its result is not read: as the exe)
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	return m_hwndPuzzle;
}

bool JesseStripsObject::InitPuzzle()   // 0x4b1bd0
{
	bool prog = OpenProgress();   // PuzzleProgress: the "Loading..." box (the guard closes it on every return)
	struct Guard { JesseStripsObject *o; bool on; ~Guard() { if (on) o->CloseProgress(); } } guard{this, prog};
	SetProgress(0);
	m_frameBrush = CreateSolidBrush(0xff00);   // the rubber band's brush (M35)
	m_originX = 0x25;
	m_originY = 0x2b;
	m_pictureFromFile = false;
	m_coachState = 10;
	m_marginCols = 0;
	m_marginRows = 0;
	m_winPending = false;
	m_paused = false;
	g_solved = false;
	m_tabCursorOn = false;
	m_hintMode = false;
	m_tray = 0;
	m_hoverTab = -1;
	m_hoverPiece = -1;
	m_gridOverlay = 0;
	m_dragging = false;
	m_banding = false;
	m_rotateEnabled = true;
	m_pendingSingle = false;
	m_pendingCell = Cell{-1, -1};
	m_havePicture = false;
	m_tile16 = Surface();     // m_tile16 / m_tile8 = 0 (M35)
	m_tile8 = Surface();
	m_haveTiles = false;
	m_fileName = "NONE";      // g_005ae268
	m_pictureName = "NONE";
	m_cols = 0;
	m_rows = 0;
	m_pieceCount = 0;
	m_cell = 0;
	m_v44 = m_v48 = m_v4c = 0;
	m_selection.clear();
	m_boardRect = Rect{0, 0, 0, 0};
	m_dirtyRgn.Clear();       // CreateRectRgn(0, 0, 0, 0) (M35)
	std::memset(m_cellMask, 0, sizeof m_cellMask);
	for (auto &v : m_grid) v.clear();
	m_tabCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x1fab));
	m_s1d4.clear();   // g_005ba3c8 ""
	if (!LangText(0x1f46, m_hintPrompt)) return false;
	for (int i = 0; i < 9; i++)
		if (!LangText(0x1f47 + (uint32_t)i, m_lesson[i])) return false;
	SetProgress(10);
	Surface *art[12] = {&m_background, &m_tabs[0], &m_tabs[1], &m_tabs[2], &m_tabs[3], &m_tabs[4], &m_tabs[5], &m_tabs[6], &m_tabs[7], &m_tabs[8],
	                    &m_tabs[9], &m_screws};
	for (int i = 0; i < 12; i++)
		if (!art[i]->Load(kArt[i], m_artDir, 0, 0, 1)) return false;
	SetProgress(0x1e);
	for (int i = 1; i < 12; i++)
		if (!art[i]->BuildMask(0xff0000)) return false;
	SetProgress(0x28);
	for (int i = 0; i < 12; i++) art[i]->SetBitDepth(0x10);
	SetProgress(0x32);
	if (!m_host->AddPushButton((int)kRotateKey, {"rotate_u.BMP", "rotate_D.BMP", "rotate_uh.BMP", "rotate_dh.BMP"}, RECT{0x2ed, 0x1c9, 0, 0}, m_dirType))
		return false;
	m_rotateButton = FindButton(kRotateKey);
	if (!m_rotateButton) return false;
	if (m_rotateEnabled) m_rotateButton->Enable();   // SetDisabled(!m_rotateEnabled)
	else m_rotateButton->Disable();
	if (m_host->IsAudioAvailable()) {
		static const uint32_t ids[8] = {0x2134, 0x2135, 0x2136, 0x2137, 0x2139, 0x2138, 0x213a, 0x213d};
		m_soundOk = true;
		for (uint32_t id : ids) {
			std::string t;
			if (!ExeText(id, t)) return false;
			if (!Music_LoadSound((int)id, t, m_artDir)) m_soundOk = false;   // f_0043c500(id, t, m_artDir)
		}
	} else {
		m_soundOk = false;
	}
	SetProgress(0x3c);
	if (!LoadPuzzleFile(m_puzzleDir, kFile)) return false;
	SetProgress(0x5a);
	m_gridOverlay = m_host->GetPuzzleSetting((int)kGridSetting) != 0;
	if (m_lessonMode) m_tray = 4;
	SelectTray(m_tray, 0);
	SetProgress(100);
	if (guard.on) {
		CloseProgress();
		guard.on = false;
	}
	if (m_lessonMode) CoachEvent(10);
	return true;
}

void JesseStripsObject::Cleanup()   // 0x4b2ec0
{
	m_host->SetPuzzleSetting((int)kGridSetting, m_gridOverlay);
	m_picture.Destroy();
	m_havePicture = false;
	m_pieces.clear();
	m_tile16 = Surface();   // delete m_tile16 / m_tile8, DeleteObject of the brush and the region (M35)
	m_tile8 = Surface();
	m_haveTiles = false;
	if (m_frameBrush) DeleteObject(m_frameBrush);
	m_frameBrush = nullptr;
	m_dirtyRgn.Clear();
	static const int ids[8] = {0x2134, 0x2135, 0x2136, 0x2137, 0x213d, 0x2138, 0x2139, 0x213a};
	for (int id : ids) Music_FreeSound(id);   // f_0043c5c0
	m_host->RemoveObject((int)kRotateKey);
}

bool JesseStripsObject::Restart()   // v27 0x4b3000
{
	g_solved = false;
	m_tabCursorOn = false;
	m_pendingSingle = false;
	m_hintMode = false;
	m_pendingCell = Cell{-1, -1};
	ResetState(true);
	if (m_lessonMode) m_coachState = 10;
	LoadPuzzleFile(m_puzzleDir, m_fileName);   // QUIRK (kept): m_tray, the trays, the pieces AND m_gridOverlay come from the file again
	if (m_lessonMode) {
		m_tray = 4;
		SelectTray(4, 0);
		CoachEvent(10);
	}
	return true;
}

bool JesseStripsObject::SelectTray(int idx, int arg)   // 0x4b3090
{
	RedrawBackground(idx);
	if (g_solved) {
		BlitFinishedPicture(true);
		InvalidateRect(m_hwndPuzzle, nullptr, 0);
		return true;
	}
	if (idx >= 0 && idx < 5 && m_target) {   // the tab face and the screws strip (masked art: BitBlt's masked copy, as the exe)
		m_target->BitBlt(kTab[idx].left, kTab[idx].top, kTab[idx].right - kTab[idx].left, kTab[idx].bottom - kTab[idx].top, &m_tabs[2 * idx], 0, 0,
		                 kRopSrcCopy);
		m_target->BitBlt(kLabel[idx].left, kLabel[idx].top, kLabel[idx].right - kLabel[idx].left, kLabel[idx].bottom - kLabel[idx].top, &m_screws, 0, 0,
		                 kRopSrcCopy);
	}
	if (m_tray != idx) {
		Music_PlaySound(0x2139);
		if (m_dragging) MoveSelectionToTray(m_tray, idx);
		else ClearSelection();
	}
	m_tray = idx;
	if (m_lessonMode) {
		if (idx < 0 || idx > 4) return false;
		CoachEvent(idx);
	}
	RedrawTray(m_tray, arg);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	return true;
}

bool JesseStripsObject::Tick(double)   // v09 0x4b33a0 (dt is not read)
{
	if (m_paused) return false;
	if (m_selection.size() == 1) {
		bool in = m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count(*m_selection.begin());
		if (!m_rotateEnabled) {
			if (in) {
				if (m_rotateButton) m_rotateButton->Enable();   // PORT: a missing button is skipped (the exe dereferenced it)
				m_rotateEnabled = true;
			}
		} else if (!in) {
			if (m_rotateButton) m_rotateButton->Disable();
			m_rotateEnabled = false;
		}
	} else if (m_rotateEnabled) {
		if (m_rotateButton) m_rotateButton->Disable();
		m_rotateEnabled = false;
	}
	if (m_lessonMode && m_coachState == 6 && m_trays[2].empty() && !m_dragging) CoachEvent(9);
	if (m_winPending) {
		m_winPending = false;
		WinSequence();
	}
	return true;
}

bool JesseStripsObject::UpdateTabHover(int x, int y)   // 0x4b3540
{
	int idx = -1;
	if (PtInRect(&kTabStrip, POINT{x, y})) idx = TabAtPoint(x, y);
	int cur = m_hoverTab;
	if (cur != idx) {
		if (cur != -1 && cur != m_tray) DrawTabNormal(cur);
		m_hoverTab = idx;
	}
	return m_hoverTab != -1;
}

bool JesseStripsObject::UpdatePieceHover(POINT pt)   // 0x4b35b0 (equivalent row)
{
	if (PtInRect(&kBoard, pt)) {
		Cell r = CellFromPoint(pt.x, pt.y);
		if (r.x >= 0 && r.y >= 0) {
			int sel = -1;
			// PORT: a cell index of 45 (the `> cols` quirk on a 45-cell board) is read as empty (the exe read the next tray's first stack)
			if (r.x < 45 && r.y < 45 && m_tray >= 0 && m_tray < 5 && !Stack(m_tray, r.x, r.y).empty()) sel = Stack(m_tray, r.x, r.y).back();
			if (sel >= -1 && sel <= m_pieceCount) {
				if (sel != -1) {
					if (m_hoverPiece != sel && m_hoverPiece != -1)
						if (m_trays[m_tray].count((unsigned)m_hoverPiece)) HighlightPiece(m_hoverPiece, false);
					if (m_hoverPiece != sel) {
						m_hoverPiece = sel;
						Music_PlaySound(0x2134);
						HighlightPiece(sel, true);
						UpdateWindow(m_hwndPuzzle);
						return true;
					}
				} else if (m_hoverPiece != -1) {
					if (m_trays[m_tray].count((unsigned)m_hoverPiece)) HighlightPiece(m_hoverPiece, false);
					m_hoverPiece = -1;
				}
				UpdateWindow(m_hwndPuzzle);
				return true;
			}
		}
		return false;
	}
	if (m_hoverPiece != -1) {
		if (m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count((unsigned)m_hoverPiece)) HighlightPiece(m_hoverPiece, false);
		m_hoverPiece = -1;
	}
	return true;
}

int JesseStripsObject::TabAtPoint(int x, int y)   // 0x4b3830
{
	POINT pt{x, y};
	for (int k = 0; k < 5; k++) {
		if (!PtInRect(&kTab[k], pt)) continue;
		if (m_tray == k) return -1;
		if (m_dragging) StartTabHoverTimer();
		if (m_target) m_target->BitBlt(kTab[k].left, kTab[k].top, kTab[k].right - kTab[k].left, kTab[k].bottom - kTab[k].top, &m_tabs[2 * k + 1], 0, 0,
		                               kRopSrcCopy);   // the highlighted face
		InvalidateRect(m_hwndPuzzle, &kTab[k], 0);
		return k;
	}
	StopTabHoverTimer();
	return -1;
}

void JesseStripsObject::DrawTabNormal(int tab)   // 0x4b3b40: the shown tray's face, else the background under the tab
{
	if (tab < 0 || tab > 4) return;
	const RECT &r = kTab[tab];
	if (m_target) {
		if (m_tray == tab) m_target->BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_tabs[2 * tab], 0, 0, kRopSrcCopy);
		else m_target->BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_background, r.left, r.top, kRopSrcCopy);
	}
	InvalidateRect(m_hwndPuzzle, &r, 0);
}

void JesseStripsObject::CenterBoard(bool shift)   // 0x4b3df0 (equivalent row): the margins around the picture, unsigned as the exe
{
	unsigned s = (unsigned)m_cell;
	if (!s) return;   // PORT: the exe divided by zero
	int cols = m_cols, rows = m_rows;
	int dx = (int)(0x240u / s - (unsigned)cols), dy = (int)(0x1e0u / s - (unsigned)rows);
	m_marginCols = dx;
	m_cols = dx + cols;
	m_originX = (int)(((0x240u - (unsigned)(dx + cols) * s) >> 1) + 0x25);
	m_marginRows = dy;
	m_rows = dy + rows;
	m_originY = (int)(((0x1e0u - (unsigned)(dy + rows) * s) >> 1) + 0x2b);
	if (shift)
		for (Piece &p : m_pieces) {
			p.pos.x += m_marginCols / 2;
			p.pos.y += m_marginRows / 2;
			p.savePos.x += m_marginCols / 2;
			p.savePos.y += m_marginRows / 2;
			p.targetPos.x += m_marginCols / 2;
			p.targetPos.y += m_marginRows / 2;
		}
	m_boardRect = Rect{m_originX, m_originY, m_cell * m_cols + m_originX, m_cell * m_rows + m_originY};
}

// M35 (PORT-JS2): THE DRAWING from the exe's code (TU 79). Every colour operation is pb::Surface's port of CDIBSurface's (AddColor
// 0x481780 -> Add16 0x486640, Grey 0x481820 -> Grey16 0x486f90, Wrap 0x4816e0 = AlphaBlend -> Blend16 0x485a20, RotBlt 0x47fe00); the
// tables g_005adf80 / g_005adfa8 / g_005adfd0 are read from the exe (Tables()). PORT: without a readable exe (Tables().ok false) the
// pieces are drawn unturned and untinted (the exe's tables are not in the port). Integer code only (no float in TU 79's drawing).
void JesseStripsObject::RedrawBackground(int tray)   // 0x4b3f40 (equivalent row)
{
	if (!m_target) return;
	m_target->BitBlt(0, 0, 0x289, 0x21b, &m_background, 0, 0, kRopSrcCopy);
	const ExeTables &tb = Tables();
	// the unplaced pieces' home rectangles of the background tinted with the shown tray's colour (g_005adfa8[tray]); PORT: a tray
	// outside 0 .. 4 (the exe read past its table: not reached, the callers pass -1 or m_tray) draws no tint
	if (tray != -1 && m_pieceCount != 0 && tb.ok && tray >= 0 && tray < 5) {
		const ExeTables::Tint &c = tb.backTint[tray];
		for (unsigned i = 0; i < (unsigned)m_pieceCount && i < m_pieces.size(); i++) {
			const Piece &r = m_pieces[i];
			if (r.placed == 0) {
				int s = m_cell;
				int x = (m_marginCols / 2) * s + m_originX + r.src[0];
				int y = (m_marginRows / 2) * s + m_originY + r.src[1];
				m_target->AddColor(x, y, r.src[2] - r.src[0], r.src[3] - r.src[1], &m_background, x, y, c.v, c.r, c.g, c.b, nullptr);
			}
		}
	}
}

void JesseStripsObject::DrawFinishedPicture()   // 0x4b4070: the picture's cells (Grey in tray 0, else tinted), then the placed pieces
{
	if (!m_target || !m_havePicture || !m_cell) return;
	const ExeTables &tb = Tables();
	bool tint = tb.ok && m_tray >= 1 && m_tray < 5;   // PORT: no table (or a tray outside 0 .. 4): a plain copy
	unsigned cols = (unsigned)m_picture.Width() / (unsigned)m_cell, rows = (unsigned)m_picture.Height() / (unsigned)m_cell;
	for (int col = 0; col < (int)cols && col < 45; col++)
		for (int row = 0; row < (int)rows && row < 45; row++) {
			if (m_cellMask[col][row] == 0) continue;
			Cell p = CellOrigin(col, row);
			int x = (m_marginCols / 2) * m_cell + p.x, y = (m_marginRows / 2) * m_cell + p.y;
			if (m_tray == 0) m_target->Grey(x, y, m_cell, m_cell, &m_picture, p.x - m_originX, p.y - m_originY, nullptr);
			else if (tint) {
				const ExeTables::Tint &c = tb.pieceTint[m_tray];
				m_target->AddColor(x, y, m_cell, m_cell, &m_picture, p.x - m_originX, p.y - m_originY, c.v, c.r, c.g, c.b, nullptr);
			} else m_target->BitBlt(x, y, m_cell, m_cell, &m_picture, p.x - m_originX, p.y - m_originY, kRopSrcCopy);
		}
	for (unsigned b = 0; b < (unsigned)m_pieceCount && b < m_pieces.size(); b++) {
		const Piece &p = m_pieces[b];
		if (p.placed == 0) continue;
		int x = (m_marginCols / 2) * m_cell + m_originX + p.src[0], y = (m_marginRows / 2) * m_cell + m_originY + p.src[1];
		int w = p.src[2] - p.src[0], h = p.src[3] - p.src[1];
		if (m_tray == 0) m_target->Grey(x, y, w, h, &m_picture, p.src[0], p.src[1], nullptr);
		else if (tint) {
			const ExeTables::Tint &c = tb.pieceTint[m_tray];
			m_target->AddColor(x, y, w, h, &m_picture, p.src[0], p.src[1], c.v, c.r, c.g, c.b, nullptr);
		} else m_target->BitBlt(x, y, w, h, &m_picture, p.src[0], p.src[1], kRopSrcCopy);
	}
}

void JesseStripsObject::RedrawTray(int tray, int keep)   // 0x4b4330
{
	if (!keep) DrawFinishedPicture();
	DrawShadowsAndPieces();
	if (tray < 0 || tray > 4) return;   // PORT: the exe indexed m_trays[tray] (not reached: the callers pass m_tray)
	for (unsigned id : m_trays[tray])
		if (!m_selection.count(id)) DrawPiece(id);
	if (m_gridOverlay) DrawGridOverlay();
	if (m_target == &m_work) DrawSelection();
}

void JesseStripsObject::DrawShadowsAndPieces()   // 0x4b4410: the shadow tile under every occupied cell of the shown tray, then the
{                                                // selected pieces' own shadows (none while dragging: the selection is skipped)
	if (!m_target || m_tray < 0 || m_tray > 4) return;   // PORT: as RedrawTray
	for (int i = 0; i < m_cols && i < 45; i++)
		for (int j = 0; j < m_rows && j < 45; j++)
			if (!Stack(m_tray, i, j).empty()) {
				Cell p = CellOrigin(i, j);
				if (m_haveTiles) m_target->AlphaBlend(p.x + 6, p.y + 6, m_cell, m_cell, &m_tile16, &m_tile8, 0, 0, -1, -1);   // Wrap_004816e0
			}
	for (unsigned id : m_selection) {
		if (!m_trays[m_tray].count(id)) continue;
		if (m_dragging && m_selection.count(id)) continue;   // (always true while dragging: the exe looks the id up in the selection again)
		DrawPieceShadow((int)id);
	}
}

void JesseStripsObject::DrawPieceShadow(int idx)   // 0x4b45a0: the tile under each cell of the piece, 6 px right and down
{
	if (!m_target || idx < 0 || (size_t)idx >= m_pieces.size() || !m_haveTiles) return;
	const Piece &e = m_pieces[(size_t)idx];
	Cell p = CellOrigin(e.pos.x, e.pos.y);
	int x = p.x, y = p.y;
	for (unsigned i = 0; i < (unsigned)e.length; i++) {
		m_target->AlphaBlend(x + 6, y + 6, m_cell, m_cell, &m_tile16, &m_tile8, 0, 0, -1, -1);
		switch (e.kind) {
		case 1: case 3: y += m_cell; break;
		case 0: case 2: x += m_cell; break;
		}
	}
}

void JesseStripsObject::DrawSelection()   // 0x4b4670 (equivalent row): each selected piece of the shown tray drawn again with a 2 px blue frame
{
	if (!m_target) return;
	HDC dc = CreateSurfaceDC(*m_target);   // m_target->GetDC()
	HPEN pen = CreatePen(PS_SOLID, 2, 0xff0000);
	HGDIOBJ op = SelectObject(dc, pen);
	HGDIOBJ ob = SelectObject(dc, GetStockGdiObject(NULL_BRUSH));
	for (unsigned id : m_selection)
		if (m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count(id)) {
			DrawPiece(id);
			DrawPieceFrame(dc, (int)id);
		}
	SelectObject(dc, op);
	SelectObject(dc, ob);
	DeleteDC(dc);   // m_target->ReleaseDC(dc)
	DeleteObject(pen);
}

void JesseStripsObject::DrawPiece(unsigned idx)   // 0x4b47a0: at its place, in the tray's look (Grey in tray 0, else the tray's tint);
{                                                 // a piece whose kind is not its target direction is drawn cell by cell, turned
	if (!m_target || !m_havePicture || idx >= m_pieces.size()) return;
	const Piece &p = m_pieces[idx];
	const ExeTables &tb = Tables();
	int r = RotationDegrees(p.kind, p.targetDir);
	if (r == 0) {
		int x = m_cell * p.pos.x + m_originX, y = p.pos.y * m_cell + m_originY, w = p.src[2] - p.src[0], h = p.src[3] - p.src[1];
		int sel = m_tray;
		if (sel == 0) m_target->Grey(x, y, w, h, &m_picture, p.src[0], p.src[1], nullptr);
		else if (tb.ok && sel >= 1 && sel < 5) {
			const ExeTables::Tint &c = tb.pieceTint[sel];
			m_target->AddColor(x, y, w, h, &m_picture, p.src[0], p.src[1], c.v, c.r, c.g, c.b, nullptr);
		} else m_target->BitBlt(x, y, w, h, &m_picture, p.src[0], p.src[1], kRopSrcCopy);   // PORT: no table
	} else {
		DrawRotatedPiece((int)idx, r);
	}
}

int JesseStripsObject::RotationDegrees(int kind, int dir) const   // 0x4b48c0: g_005adfd0[dir + kind * 4]
{
	const ExeTables &tb = Tables();
	int i = dir + kind * 4;
	if (!tb.ok || i < 0 || i > 15) return 0;   // PORT: no table / an index outside it (the shipped files: kinds 0 .. 3, dirs 1 / 2)
	return tb.rotDeg[i];
}

void JesseStripsObject::DrawGridOverlay()   // 0x4b48e0: a magenta grid of 2 px lines over the whole board, then its invalidation
{
	if (!m_havePicture || !m_target) return;
	HDC dc = CreateSurfaceDC(*m_target);
	HPEN pen = CreatePen(PS_SOLID, 2, 0xff00ff);
	HGDIOBJ old = SelectObject(dc, pen);
	unsigned i;
	if (m_cell > 0) {   // PORT: the exe looped forever with a cell of 0 (not reached)
		for (i = 0; i <= (unsigned)(m_cell * m_cols); i += (unsigned)m_cell) {
			MoveToEx(dc, m_originX + (int)i, m_originY, nullptr);
			// GDI1 begin (pbwin's LineTo draws the width-2 pen: docs/GDI_M1.md rule 1)
			LineTo(dc, m_originX + (int)i, m_rows * m_cell + m_originY);
			// GDI1 end
		}
		for (i = 0; i <= (unsigned)(m_cell * m_rows); i += (unsigned)m_cell) {
			MoveToEx(dc, m_originX, m_originY + (int)i, nullptr);
			// GDI1 begin
			LineTo(dc, m_cols * m_cell + m_originX, m_originY + (int)i);
			// GDI1 end
		}
	}
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(pen);
	InvalidateR(m_hwndPuzzle, m_originX, m_originY, m_cols * m_cell + m_originX, m_rows * m_cell + m_originY);
}

void JesseStripsObject::ToggleGridOverlay()   // 0x4b4a50
{
	m_gridOverlay = m_gridOverlay == 0;
	SelectTray(m_tray, 0);
}

void JesseStripsObject::BlitFinishedPicture(bool flag)   // 0x4b4a70 (equivalent row)
{
	int a = 0, b = 0;
	if (flag) {
		a = m_marginCols / 2 * m_cell;
		b = m_marginRows / 2 * m_cell;
	}
	int w = m_havePicture ? m_picture.Width() : 0, h = m_havePicture ? m_picture.Height() : 0;
	if (m_target && m_havePicture) m_target->BitBlt(m_originX + a, m_originY + b, w, h, &m_picture, 0, 0, kRopSrcCopy);
	InvalidateR(m_hwndPuzzle, a + m_originX, b + m_originY, m_marginCols / 2 * m_cell + w + m_originX, m_marginRows / 2 * m_cell + h + m_originY);
}

void JesseStripsObject::DrawPieceFrame(HDC dc, int idx)   // 0x4b4b70: Rectangle with the DC's pen (DrawSelection's 2 px blue) inside the piece
{
	if (idx < 0 || (size_t)idx >= m_pieces.size()) return;
	const Piece &e = m_pieces[(size_t)idx];
	int C = m_cell;
	int l = C * e.pos.x + 1 + m_originX;
	int t = e.pos.y * C + 1 + m_originY;
	int r = l, b = t;   // (the exe left them unset for a kind outside 0 .. 3: not reached)
	switch (e.kind) {
	case 1: case 3: r = C - 1 + l; b = e.length * C - 1 + t; break;
	case 0: case 2: r = e.length * C - 1 + l; b = C - 1 + t; break;
	}
	// GDI1 begin (pbwin's Rectangle with the width-2 pen: docs/GDI_M1.md rule 1)
	Rectangle(dc, l, t, r, b);
	// GDI1 end
}

void JesseStripsObject::HighlightPiece(int idx, bool on)   // 0x4b4c30: on = the 1 px green frame on the piece's outer pixels; off = the
{                                                          // piece drawn again, the grid overlay, the selection; then the invalidation
	if (idx < 0 || (size_t)idx >= m_pieces.size() || !m_target) return;
	HDC hdc = CreateSurfaceDC(*m_target);
	HPEN pen = CreatePen(PS_SOLID, 1, 0xff00);
	HGDIOBJ oldPen = SelectObject(hdc, pen);
	HGDIOBJ oldBr = SelectObject(hdc, GetStockGdiObject(NULL_BRUSH));
	const Piece &e = m_pieces[(size_t)idx];
	int left = e.pos.x * m_cell + m_originX, top = e.pos.y * m_cell + m_originY, right = left, bottom = top;
	switch (e.kind) {
	case 1: case 3: right = m_cell + left; bottom = e.length * m_cell + top; break;
	case 0: case 2: right = e.length * m_cell + left; bottom = m_cell + top; break;
	}
	if (on) {
		// GDI1 begin (pbwin's Rectangle: docs/GDI_M1.md)
		Rectangle(hdc, left, top, right, bottom);
		// GDI1 end
	} else {
		DrawPiece((unsigned)idx);
		if (m_gridOverlay) DrawGridOverlay();
		DrawSelection();
	}
	InvalidateR(m_hwndPuzzle, left, top, right, bottom);
	SelectObject(hdc, oldPen);
	SelectObject(hdc, oldBr);
	DeleteDC(hdc);
	DeleteObject(pen);
}

void JesseStripsObject::RedrawDragRegion()   // 0x4b4da0: the offscreen tray copied back, the selection's shadows and frames over it
{
	// SelectClipRgn(dc, m_dirtyRgn) around the copy has NO EFFECT on it: CDIBSurface::BitBlt 0x47cfc0 copies two surfaces of the same depth
	// in software (0x4824e0, src_tu/tu046_dibsurface.cpp), not through the DC: the WHOLE offscreen copy comes back (read, not measured)
	m_work.BitBlt(0, 0, m_work.Width(), m_work.Height(), &m_offscreen, 0, 0, kRopSrcCopy);
	for (unsigned id : m_selection)
		if (m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count(id)) DrawPieceShadow((int)id);
	DrawSelection();
	for (unsigned id : m_selection) InvalidatePieceCells((int)id, true);
	InvalidateRegion(m_hwndPuzzle, m_dirtyRgn, 0);   // InvalidateRgn(m_hwndPuzzle, m_dirtyRgn, FALSE)
}

void JesseStripsObject::PieceRect(int idx, RECT *r) const   // 0x4b5490: the piece's cells 1 px bigger left / up and 6 + 1 px right / down
{
	const Piece &e = m_pieces[(size_t)idx];
	int x = m_cell * e.pos.x + m_originX - 1;
	int y = e.pos.y * m_cell + m_originY - 1;
	SetRectEmpty(r);
	int x2 = x, y2 = y;
	switch (e.kind) {
	case 1: case 3: x2 = m_cell + x; y2 = e.length * m_cell + y; break;
	case 0: case 2: x2 = e.length * m_cell + x; y2 = m_cell + y; break;
	}
	SetRect(r, x, y, x2 + 7, y2 + 7);
}

bool JesseStripsObject::DrawRotatedPiece(int idx, int rot)   // 0x4b6200: cell by cell, each cell of the picture at the piece's TARGET
{                                                            // turned by ROT degrees (RotBlt into a cell-sized 16-bit surface), then drawn
	if (!m_target || !m_havePicture || idx < 0 || (size_t)idx >= m_pieces.size() || m_cell <= 0) return false;
	const Piece &E = m_pieces[(size_t)idx];
	int xs = 1, ys = 1, xo = 0, yo = 0;
	Surface tmp(m_cell, m_cell, 0x10);
	int cx = 0, cy = 0;   // (the exe left them unset for a kind outside 0 .. 3: not reached)
	switch (E.kind) {
	case 0: cx = m_cell; cy = 0; xo = E.length - 1; xs = -1; break;
	case 2: cx = m_cell; cy = 0; break;
	case 3: cy = m_cell; cx = 0; yo = E.length - 1; ys = -1; break;
	case 1: cx = 0; cy = m_cell; break;
	}
	int sx, sy;
	switch (E.targetDir) {
	case 1: sx = 0; sy = m_cell; break;
	case 2: sy = 0; sx = m_cell; break;
	default: return false;
	}
	const ExeTables &tb = Tables();
	unsigned i = 0;
	if (i < (unsigned)E.length) do {
		int c = m_cell;
		tmp.RotBlt(0, 0, c, c, &m_picture, (E.targetPos.x - m_marginCols / 2) * c + (int)i * sx, (E.targetPos.y - m_marginRows / 2) * c + (int)i * sy, rot);
		int x = E.pos.x * m_cell + m_originX + cx * xo, y = E.pos.y * m_cell + m_originY + cy * yo;
		if (m_tray == 0) m_target->Grey(x, y, m_cell, m_cell, &tmp, 0, 0, nullptr);
		else if (tb.ok && m_tray >= 1 && m_tray < 5) {
			const ExeTables::Tint &t = tb.pieceTint[m_tray];
			m_target->AddColor(x, y, m_cell, m_cell, &tmp, 0, 0, t.v, t.r, t.g, t.b, nullptr);
		} else m_target->BitBlt(x, y, m_cell, m_cell, &tmp, 0, 0, kRopSrcCopy);   // PORT: no table
		xo += xs;
		yo += ys;
	} while (++i < (unsigned)E.length);
	return true;
}

void JesseStripsObject::InvalidatePieceCells(int i, bool big)   // 0x4b53d0
{
	if (i < 0 || (size_t)i >= m_pieces.size()) return;
	const Piece &p = m_pieces[(size_t)i];
	int x = m_cell * p.pos.x + m_originX, y = p.pos.y * m_cell + m_originY, x2 = x, y2 = y;
	switch (p.kind) {
	case 1: case 3: x2 = m_cell + x; y2 = p.length * m_cell + y; break;
	case 0: case 2: x2 = p.length * m_cell + x; y2 = m_cell + y; break;
	}
	if (big) { x2 += 6; y2 += 6; }
	InvalidateR(m_hwndPuzzle, x, y, x2, y2);
}

bool JesseStripsObject::OnLButtonDown(int px, int py, bool flag)   // 0x4b4ec0 (equivalent row)
{
	POINT pt{px, py};
	if (PtInRect(&kTabStrip, pt)) {
		int r = TabAtPoint(px, py);
		if (r != -1 && r != m_tray) {
			SelectTray(r, 0);
			UpdateWindow(m_hwndPuzzle);
			return true;
		}
	} else {
		RECT br{m_boardRect.left, m_boardRect.top, m_boardRect.right, m_boardRect.bottom};
		if (!PtInRect(&br, pt)) return false;
		Cell c = CellFromPoint(px, py);
		int cx = c.x, cy = c.y;
		if (cx == -1) return false;
		if (cy < 0 || cx >= 45 || cy >= 45) return false;   // PORT: not reached (the board rectangle holds whole cells only)
		int sel = Stack(m_tray, cx, cy).empty() ? -1 : Stack(m_tray, cx, cy).back();
		if (sel != -1) {
			if (m_selection.count((unsigned)sel) && flag) {
				DeselectPiece((unsigned)sel);
				UpdateWindow(m_hwndPuzzle);
				return true;
			}
			if (m_selection.count((unsigned)sel) && !flag) {
				if (m_selection.size() < 2) {
					DragBeginOrEnd(true, Cell{cx, cy});
					return true;
				}
				m_pendingCell.x = cx;
				m_pendingSingle = true;
				m_pendingCell.y = cy;
				return true;
			}
			if (m_hintMode) {
				ClearSelection();
				m_host->AfterHintUsed(true);
				ShowPrompt("", kPrompt, 0x235);
				PlacePiece(m_tray, (unsigned)sel);
				SelectTray(m_tray, 0);
				UpdateWindow(m_hwndPuzzle);
				m_hintMode = false;
				return true;
			}
			SelectPiece(sel, flag);
			if (m_gridOverlay) DrawGridOverlay();
			DrawSelection();
			DragBeginOrEnd(true, Cell{cx, cy});
			UpdateWindow(m_hwndPuzzle);
			return true;
		}
		if (!m_hintMode) RubberBand(true, c);
	}
	return false;
}

bool JesseStripsObject::SelectPiece(int idx, bool add)   // 0x4b51e0
{
	m_pieces[(size_t)idx].savePos = m_pieces[(size_t)idx].pos;
	m_pieces[(size_t)idx].saveKind = m_pieces[(size_t)idx].kind;
	Music_PlaySound(0x2135);
	if (!add) {
		for (auto it = m_selection.begin(); it != m_selection.end();) {
			DrawPiece(*it);
			InvalidatePieceCells((int)*it, false);
			it = m_selection.erase(it);
		}
	}
	m_selection.insert((unsigned)idx);
	DrawPiece((unsigned)idx);
	InvalidatePieceCells(idx, false);
	return true;
}

bool JesseStripsObject::DeselectPiece(unsigned id)   // 0x4b52b0
{
	if (!m_selection.count(id)) return false;
	m_selection.erase(id);
	return true;
}

void JesseStripsObject::CommitPositions()   // 0x4b5360
{
	for (unsigned id : m_selection) {
		Piece &p = m_pieces[id];
		p.savePos = p.pos;
		p.saveKind = p.kind;
	}
}

Cell JesseStripsObject::CellFromPoint(int px, int py) const   // 0x4b5550 (unsigned division; the index cols / rows is ACCEPTED: `> cols`, an original quirk)
{
	if ((unsigned)m_cell == 0) return Cell{-1, -1};
	int cx = (int)((unsigned)(px - m_originX) / (unsigned)m_cell);
	if (cx < 0 || cx > m_cols) cx = -1;
	int cy = (int)((unsigned)(py - m_originY) / (unsigned)m_cell);
	if (cy < 0 || cy > m_rows) cy = -1;
	return Cell{cx, cy};
}

Cell JesseStripsObject::CellOrigin(int x, int y) const { return Cell{m_cell * x + m_originX, m_cell * y + m_originY}; }   // 0x4b55e0

Cell JesseStripsObject::CellFromPointClamped(int px, int py) const   // 0x4b5620
{
	Cell r;
	if (m_originX >= px) r.x = 0;
	else {
		r.x = m_cell ? (int)((unsigned)(px - m_originX) / (unsigned)m_cell) : 0;   // PORT: the exe divided by zero
		if (r.x < 0) r.x = 0;
		if (r.x > m_cols - 1) r.x = m_cols - 1;
	}
	if (m_originY >= py) r.y = 0;
	else {
		r.y = m_cell ? (int)((unsigned)(py - m_originY) / (unsigned)m_cell) : 0;
		if (r.y < 0) r.y = 0;
		if (r.y > m_rows - 1) r.y = m_rows - 1;
	}
	return r;
}

void JesseStripsObject::RegisterSelectionInGrid(bool add, int tray)   // 0x4b56a0
{
	for (unsigned id : m_selection) {
		if (tray == -1) tray = m_tray;
		UpdateGrid(tray, (int)id, add);
	}
}

bool JesseStripsObject::UpdateGrid(int t, int idx, bool add)   // 0x4b5700
{
	if (t < 0 || t > 4 || idx < 0 || (size_t)idx >= m_pieces.size()) return false;   // PORT: the exe indexed out of range
	const Piece &p = m_pieces[(size_t)idx];
	int x = p.pos.x, y = p.pos.y;
	for (unsigned i = 0; i < (unsigned)p.length; i++) {
		if (x >= 0 && x < 45 && y >= 0 && y < 45) {   // PORT: a cell outside m_grid is skipped (the exe wrote out of range; not reached)
			std::vector<int> &v = Stack(t, x, y);
			if (add) v.push_back(idx);
			else
				for (auto it = v.begin(); it != v.end(); ++it)
					if (*it == idx) { v.erase(it); break; }
		}
		switch (p.kind) {
		case 1: case 3: y++; break;
		case 0: case 2: x++; break;
		default: return false;
		}
	}
	return true;
}

bool JesseStripsObject::OnRButtonDown(int, int)   // 0x4b58c0
{
	size_t s = m_selection.size();
	if (s != 1) {
		if (s > 1) Music_PlaySound(0x213d);
		return false;
	}
	int id = (int)*m_selection.begin();
	bool up = (GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0;   // ~((unsigned)GetAsyncKeyState(VK_SHIFT) >> 15) & 1
	// CanRotate 0x4b5d00 is `return true`
	Music_PlaySound(0x213a);
	RotatePiece(id, up);
	LockCorrectPieces();
	if (g_solved) return true;
	SelectTray(m_tray, 0);
	return true;
}

void JesseStripsObject::LockCorrectPieces()   // 0x4b5960
{
	for (auto it = m_selection.begin(); it != m_selection.end();) {
		unsigned id = *it;
		++it;   // (the iterator moves on before PlacePiece erases the id: VC6's tree keeps the next node valid)
		if (m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count(id) && IsPieceInPlace((int)id)) {
			PlacePiece(m_tray, id);
			if (g_solved) return;
		}
	}
}

bool JesseStripsObject::IsPieceInPlace(int i) const   // 0x4b5a20
{
	const Piece &e = m_pieces[(size_t)i];
	return e.pos.x == e.targetPos.x && e.pos.y == e.targetPos.y && e.kind == e.targetDir;
}

bool JesseStripsObject::PlacePiece(int t, unsigned id)   // 0x4b5a60
{
	Music_PlaySound(0x2138);
	if (t >= 0 && t < 5) m_trays[t].erase(id);
	m_selection.erase(id);
	UpdateGrid(t, (int)id, false);
	if (id < m_pieces.size()) m_pieces[id].placed = 1;
	size_t n4 = m_trays[4].size(), n3 = m_trays[3].size(), n2 = m_trays[2].size(), n1 = m_trays[1].size(), n0 = m_trays[0].size();
	if (n4 + n2 + n0 + n1 + n3 == 0) {
		WinSequence();
		return true;
	}
	if (m_lessonMode) {
		int st = m_coachState;
		if (st == 4) {
			if (n3 == 0) CoachEvent(8);
		} else if (st == 7) {
			if (n1 == 0) CoachEvent(st);
		} else {
			CoachEvent(5);
		}
	}
	return true;
}

void JesseStripsObject::RotateSelected(bool cw)   // 0x4b5bc0
{
	if (m_selection.empty() || m_dragging) return;
	for (unsigned id : m_selection)
		if (!(m_tray >= 0 && m_tray < 5 && m_trays[m_tray].count(id))) {   // (CanRotate is `return true`)
			Music_PlaySound(0x213d);
			return;
		}
	Music_PlaySound(0x213a);
	for (unsigned id : m_selection) RotatePiece((int)id, cw);
	LockCorrectPieces();
	SelectTray(m_tray, 0);
}

bool JesseStripsObject::RotatePiece(int idx, bool cw)   // 0x4b5d10
{
	int ccw = cw ? 0 : 1;
	if (!m_dragging) UpdateGrid(m_tray, idx, false);
	Piece &e = m_pieces[(size_t)idx];
	const ExeTables &tb = Tables();
	if (e.kind >= 0 && e.kind < 4) e.kind = tb.ok ? tb.nextKind[ccw][e.kind] : (ccw ? (e.kind + 1) & 3 : (e.kind + 3) & 3);
	int dx, dy;   // (PORT: without the exe's table the kinds turn as the table does: g_005ae010 = {3,0,1,2} / {1,2,3,0})
	switch (e.kind) {
	case 0: case 2: dx = -1; dy = 1; break;
	case 1: case 3: dx = 1; dy = -1; break;
	default: return false;   // (the exe read a kind outside 0 .. 3 out of its table first: not reached by the shipped files)
	}
	// FLOAT: (int)(0.5 - (unsigned)len * 0.5) at 53 bits, __ftol truncation (exact values)
	int h = FtoL(0.5 - (double)(uint32_t)e.length * 0.5);
	e.pos.x -= h * dx;
	e.pos.y -= h * dy;
	int k = e.kind;
	if (k == 0 || k == 2) {
		if (e.pos.x < 0) e.pos.x = 0;
		else if ((unsigned)(e.pos.x + e.length) > (unsigned)m_cols) e.pos.x += (int)((unsigned)m_cols - (unsigned)e.pos.x - (unsigned)e.length);
	} else if (k == 3 || k == 1) {
		if (e.pos.y < 0) e.pos.y = 0;
		else if ((unsigned)(e.pos.y + e.length) > (unsigned)m_rows) e.pos.y += (int)((unsigned)m_rows - (unsigned)e.pos.y - (unsigned)e.length);
	}
	e.savePos = e.pos;   // QUIRK (kept): saveKind is NOT set (SelectPiece / CommitPositions set both)
	if (!m_dragging) UpdateGrid(m_tray, idx, true);
	return true;
}

void JesseStripsObject::WinSequence()   // 0x4b5ee0
{
	if (m_winPending) m_winPending = false;
	if (CButton *b = FindButton(kRotateKey)) b->Disable();   // PORT: a missing button is skipped (the exe dereferenced it)
	if (m_lessonMode) CoachEvent(0xb);
	m_host->SetMode(0);
	RedrawBackground(-1);
	// five tinted pictures (tray 0 grey, 1 .. 4 g_005adf80), each with InvalidateRect, UpdateWindow and Sleep(333) of REAL time: the
	// event log's virtual clock does not move inside (the hook does not hook Sleep; pb_evt's platform Sleep is empty)
	int a = m_marginCols / 2 * m_cell, b = m_marginRows / 2 * m_cell;
	const ExeTables &tb = Tables();
	for (int i = 0; i < 5; i++) {
		if (m_target && m_havePicture) {
			int w = m_picture.Width(), h = m_picture.Height();
			if (i == 0) m_target->Grey(m_originX + a, m_originY + b, w, h, &m_picture, 0, 0, nullptr);
			else if (tb.ok) {
				const ExeTables::Tint &c = tb.pieceTint[i];
				m_target->AddColor(m_originX + a, m_originY + b, w, h, &m_picture, 0, 0, c.v, c.r, c.g, c.b, nullptr);
			} else m_target->BitBlt(m_originX + a, m_originY + b, w, h, &m_picture, 0, 0, kRopSrcCopy);   // PORT: no table
		}
		InvalidateRect(m_hwndPuzzle, nullptr, 0);
		UpdateWindow(m_hwndPuzzle);
		Sleep(0x14d);
	}
	RedrawBackground(-1);
	BlitFinishedPicture(true);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	UpdateWindow(m_hwndPuzzle);
	Sleep(500);
	g_solved = true;
	if (m_host->NotifyFinish()) {
		RedrawBackground(-1);
		BlitFinishedPicture(true);
		InvalidateRect(m_hwndPuzzle, nullptr, 0);
		UpdateWindow(m_hwndPuzzle);
	}
}

void JesseStripsObject::MovePieceTo(int idx, Cell pos)   // 0x4b6180
{
	if (!m_dragging) UpdateGrid(m_tray, idx, false);
	Piece &p = m_pieces[(size_t)idx];
	if (p.pos.x != pos.x || p.pos.y != pos.y) p.pos = pos;
	if (!m_dragging) UpdateGrid(m_tray, idx, true);
	if (m_lessonMode) CoachEvent(6);
}

void JesseStripsObject::DragBeginOrEnd(bool down, Cell pt)   // 0x4b64e0
{
	if (down) {
		m_dragging = true;
		SetCapture(m_hwndPuzzle);
		m_anchor = pt;
		const std::vector<int> &v = Stack(m_tray, m_anchor.x, m_anchor.y);
		m_grabbed = v.empty() ? -1 : v.back();   // PORT: an empty stack (not reached: the clicked cell holds the piece) gives -1
		RegisterSelectionInGrid(false, -1);
		m_target = &m_offscreen;
		SelectTray(m_tray, 0);
		m_work.BitBlt(0, 0, m_work.Width(), m_work.Width(), &m_offscreen, 0, 0, kRopSrcCopy);   // (the width for both sides: the exe's)
		m_target = &m_work;
		RedrawDragRegion();
		InvalidateRect(m_hwndPuzzle, nullptr, 0);
		UpdateWindow(m_hwndPuzzle);
		return;
	}
	if (!m_dragging) return;
	POINT p{pt.x, pt.y};
	if (PtInRect(&kTabStrip, p)) {
		int t = -1;
		for (int k = 0; k < 5 && t < 0; k++)
			if (PtInRect(&kTab[k], p)) t = k;
		if (t >= 0 && t != m_tray) {
			MoveSelectionToTray(m_tray, t);
			ReleaseCapture();
			m_dragging = false;
			Music_PlaySound(0x2136);
			CommitPositions();
			LockCorrectPieces();
			RegisterSelectionInGrid(true, t);
			ClearSelection();
			SelectTray(m_tray, 0);
			return;
		}
	}
	ReleaseCapture();
	m_dragging = false;
	Music_PlaySound(0x2136);
	CommitPositions();
	LockCorrectPieces();
	if (!g_solved) {
		RegisterSelectionInGrid(true, -1);
		SelectTray(m_tray, 0);
	}
}

bool JesseStripsObject::DragUpdate(int px, int py)   // 0x4b6710
{
	if (m_grabbed < 0 || (size_t)m_grabbed >= m_pieces.size()) return false;   // PORT: not reached
	Cell pt = CellFromPointClamped(px, py);
	int gx = pt.x - m_anchor.x, gy = pt.y - m_anchor.y;
	const Piece &e = m_pieces[(size_t)m_grabbed];
	int mx = e.pos.x - e.savePos.x, my = e.pos.y - e.savePos.y;
	int dx = gx - mx, dy = gy - my;
	if (dx != 0 || dy != 0) {
		MoveSelection(dx, dy);
		return true;
	}
	return false;
}

bool JesseStripsObject::MoveSelection(int dx, int dy)   // 0x4b67a0
{
	bool moved = false;
	if (m_selection.empty()) return false;
	for (unsigned id : m_selection) {
		Cell d = ClampMove((int)id, Cell{dx, dy});
		if (d.x != dx) dx = d.x;
		if (d.y != dy) dy = d.y;
	}
	if (dx != 0 || dy != 0) {   // the dirty region = the union of the selected pieces' PieceRect 0x4b5490 at their places BEFORE the move
		RECT r{0, 0, 0, 0};
		auto it = m_selection.begin();
		if (it != m_selection.end()) {
			PieceRect((int)*it, &r);
			if (!IsRectEmpty(&r)) {   // SetRectRgn(m_dirtyRgn, ...)
				m_dirtyRgn.Clear();
				m_dirtyRgn.Add(r);
			}
			for (++it; it != m_selection.end(); ++it) {
				PieceRect((int)*it, &r);
				if (!IsRectEmpty(&r)) m_dirtyRgn.Add(r);   // CreateRectRgn + CombineRgn(RGN_OR)
			}
		}
	}
	for (unsigned id : m_selection) {
		Cell d = ClampMove((int)id, Cell{dx, dy});
		if (d.x != 0 || d.y != 0) {
			MovePieceTo((int)id, Cell{m_pieces[id].pos.x + d.x, m_pieces[id].pos.y + d.y});
			moved = true;
		}
	}
	return moved;
}

Cell JesseStripsObject::ClampMove(int idx, Cell d) const   // 0x4b69a0 (signed and unsigned compares as the exe)
{
	Cell p = d;
	const Piece &r = m_pieces[(size_t)idx];
	switch (r.kind) {
	case 1: case 3:
		if (d.x + r.pos.x < 0) p.x = -r.pos.x;
		else if (d.x + r.pos.x >= m_cols) p.x = m_cols - r.pos.x - 1;
		if (r.pos.y + d.y < 0) p.y = -r.pos.y;
		else if ((unsigned)(r.length + r.pos.y + d.y) > (unsigned)m_rows) p.y = m_rows - r.length - r.pos.y;
		break;
	case 0: case 2:
		if (r.pos.x + d.x < 0) p.x = -r.pos.x;
		else if ((unsigned)(r.length + r.pos.x + d.x) > (unsigned)m_cols) p.x = m_cols - r.length - r.pos.x;
		if (r.pos.y + d.y < 0) p.y = -r.pos.y;
		else if (r.pos.y + d.y >= m_rows) p.y = m_rows - r.pos.y - 1;
		break;
	}
	return p;
}

void JesseStripsObject::RubberBand(bool down, Cell p)   // 0x4b6aa0
{
	if (down) {
		SetCapture(m_hwndPuzzle);
		m_anchor = p;
		m_banding = true;
		return;
	}
	ReleaseCapture();
	int x0, x1, y0, y1;
	if (m_anchor.x <= p.x) { x0 = m_anchor.x; x1 = p.x; } else { x0 = p.x; x1 = m_anchor.x; }
	if (m_anchor.y <= p.y) { y0 = m_anchor.y; y1 = p.y; } else { y0 = p.y; y1 = m_anchor.y; }
	if (!m_selection.empty()) Music_PlaySound(0x2137);
	ClearSelection();
	for (int i = x0; i <= x1; i++)
		for (int j = y0; j <= y1; j++) {
			if (i < 0 || j < 0 || i >= 45 || j >= 45) continue;   // PORT: outside m_grid (the anchor's `> cols` quirk at 45; not reached)
			const std::vector<int> &c = Stack(m_tray, i, j);
			if (!c.empty() && c.back() != -1) SelectPiece(c.back(), true);   // QUIRK (kept): one select sound per cell of the rectangle
		}
	m_banding = false;
	SelectTray(m_tray, 0);
	StopTabHoverTimer();
}

void JesseStripsObject::DrawRubberBandFrame(Cell c)   // 0x4b6bd0: the tray redrawn, then the band's 1 px green frame (FrameRect, m_frameBrush)
{
	Surface *tgt = m_target;   // hdc = m_target->GetDC() before SelectTray (the same surface: m_target is m_work while banding)
	SelectTray(m_tray, 0);
	int l = m_anchor.x * m_cell + m_originX, t = m_anchor.y * m_cell + m_originY;
	int r = m_cell * c.x + m_originX, b = m_cell * c.y + m_originY;
	RECT rc{l, t, r, b};
	if (r >= l) {
		r += m_cell;
		if ((unsigned)r <= (unsigned)(m_cols * m_cell + m_originX)) rc.right = r;
	} else {
		rc.left = l + m_cell;
	}
	if (rc.bottom >= t) {
		if ((unsigned)(m_cell + rc.bottom) <= (unsigned)(m_rows * m_cell + m_originY)) rc.bottom = m_cell + rc.bottom;
	} else {
		rc.top = t + m_cell;
	}
	if (rc.left > rc.right) std::swap(rc.left, rc.right);   // Rect4::Normalize 0x514480
	if (rc.top > rc.bottom) std::swap(rc.top, rc.bottom);
	if (tgt) {
		HDC hdc = CreateSurfaceDC(*tgt);
		// GDI1 begin (USER32 FrameRect, now pbwin's: docs/GDI_M1.md)
		FrameRect(hdc, &rc, m_frameBrush);
		// GDI1 end
		DeleteDC(hdc);
	}
	InvalidateRect(m_hwndPuzzle, &rc, 0);
	UpdateWindow(m_hwndPuzzle);
}

void JesseStripsObject::StartTabHoverTimer()   // 0x4b6d10
{
	StopTabHoverTimer();
	SetTimer(m_hwndPuzzle, kTimer, 500, nullptr);
}

void JesseStripsObject::StopTabHoverTimer()   // 0x4b6d40
{
	KillTimer(m_hwndPuzzle, kTimer);
}

void JesseStripsObject::MoveSelectionToTray(int from, int to)   // 0x4b6d60
{
	for (unsigned id : m_selection) {
		if (from >= 0 && from < 5) m_trays[from].erase(id);
		if (to >= 0 && to < 5) m_trays[to].insert(id);
	}
}

unsigned JesseStripsObject::NextTray() const   // 0x4b6e20
{
	unsigned n = (unsigned)m_tray + 1;
	if (n >= 5) n = 0;
	return n;
}

bool JesseStripsObject::LoadPuzzleFile(Directory *dir, const std::string &name)   // 0x4b6e30
{
	MultiFile f;
	m_puzzleDir = dir;
	std::vector<uint8_t> b;
	bool open = dir && f.Open(name, dir, true);
	if (open) {
		uint32_t n = f.Size();
		b.resize(n);
		if (n && !f.Read(b.data(), n)) b.clear();
		f.Close();
	}
	if (!open) {
		std::string msg, cap;
		if (!LangText(0x1f43, msg)) return false;
		msg += name;
		if (!LangText(0x1f42, cap)) return false;
		ShowMessage(msg, cap);
		return false;
	}
	ResetState(true);
	FileData d;
	if (!ParsePuzzleFile(b, d)) return false;   // PORT: a short file (the exe read past its end)
	return ApplyFile(d);
}

bool JesseStripsObject::ApplyFile(const FileData &d, Surface *picture)   // 0x4b6e30 after its ResetState(1)
{
	m_cell = d.cell;
	m_v44 = d.v44;
	m_v48 = d.v48;
	m_v4c = d.v4c;
	m_cols = d.cols;
	m_rows = d.rows;
	m_pieceCount = d.count;
	m_tray = d.tray;
	m_gridOverlay = d.grid;
	m_fileName = d.fileName;
	m_pictureName = d.pictureName;
	for (int i = 0; i < 5; i++)
		for (uint32_t v : d.trays[i]) m_trays[i].insert(v);
	m_pieces = d.pieces;
	for (const Cell &q : d.cells)
		if (q.x >= 0 && q.x < 45 && q.y >= 0 && q.y < 45) m_cellMask[q.x][q.y] = 1;   // PORT: the exe wrote any index
	if (picture) UsePicture(*picture, m_pictureName);   // (the test program's decoded picture)
	else LoadPicture(m_pictureName);
	CenterBoard(d.version == 1);
	for (int u = 0; u < 5; u++)
		for (unsigned id : m_trays[u]) UpdateGrid(u, (int)id, true);
	SelectTray(m_tray, 0);
	return true;
}

void JesseStripsObject::ResetState(bool clearCells)   // 0x4b7b90
{
	m_picture.Destroy();
	m_havePicture = false;
	m_hoverPiece = -1;
	m_pieces.clear();
	m_selection.clear();
	for (auto &t : m_trays) t.clear();
	for (auto &v : m_grid) v.clear();
	if (clearCells) std::memset(m_cellMask, 0, sizeof m_cellMask);
}

bool JesseStripsObject::LoadPicture(const std::string &path)   // 0x4b7cc0 (equivalent row)
{
	Surface s;
	bool ok = s.Load(path, m_puzzleDir, 0, 0, 1);   // (m_pictureFromFile is always 0: LoadFile by path not taken)
	if (!ok) {
		m_havePicture = false;
		return false;   // (cols / rows stay the file's; the exe's later drawing would read a null picture: PORT, nothing is drawn)
	}
	return UsePicture(s, path);
}

bool JesseStripsObject::UsePicture(Surface &s, const std::string &path)   // 0x4b7cc0 after the picture's Load
{
	size_t k = path.rfind('\\');
	m_pictureName = k == std::string::npos ? path : path.substr(k + 1);
	unsigned w = (unsigned)s.Width(), h = (unsigned)s.Height();
	PictureGeometry(w, h);
	unsigned cw = w > 0x240 ? 0x240 : w, ch = h > 0x1e0 ? 0x1e0 : h;
	unsigned cell = (unsigned)m_cell;
	bool clipped = cw != w || ch != h;
	if (cell && cw % cell) { cw = cw / cell * cell; clipped = true; }
	if (cell && ch % cell) { ch = ch / cell * cell; clipped = true; }
	if (clipped) {
		m_picture = Surface();
		m_picture.Create((int)cw, (int)ch, 0x10);
		m_picture.BitBlt(0, 0, (int)cw, (int)ch, &s, 0, 0, kRopSrcCopy);
	} else {
		s.SetBitDepth(0x10);
		m_picture = s;
	}
	m_havePicture = true;
	// the shadow tiles (M35): m_tile16 a cell of the colour 0x0d0d0d (Clear 0x47fcb0 = FillRect: Windows 98's brush on a 16-bit DIB),
	// m_tile8 an 8-bit grey-ramp cell filled with 0xa3a3a3 = the alpha 163 of AlphaBlend 0x4816e0
	m_tile16 = Surface();
	m_tile8 = Surface();
	m_rect240 = Rect{0, 0, m_cell, m_cell};
	m_haveTiles = m_cell > 0 && m_tile16.Create(m_cell, m_cell, 0x10) && m_tile8.Create(m_cell, m_cell, 8);   // PORT: no tiles for a cell of 0
	if (m_haveTiles) {
		m_tile16.Clear(0xd0d0d);
		m_tile8.SetGrayPalette();
		m_tile8.FillRect(&m_rect240, 0xa3a3a3);
	}
	m_boardRect = Rect{m_originX, m_originY, m_picture.Width() + m_originX, m_originY + m_picture.Height()};
	return true;
}

void JesseStripsObject::PictureGeometry(unsigned w, unsigned h)   // 0x4b7cc0's arithmetic (unsigned as the exe)
{
	if (w > 0x240) w = 0x240;
	if (h > 0x1e0) h = 0x1e0;
	unsigned cell = (unsigned)m_cell;
	m_originX = (int)(((0x240u - w) >> 1) + 0x25);
	m_originY = (int)(((0x1e0u - h) >> 1) + 0x2b);
	if (!cell) return;   // PORT: the exe divided by zero
	m_cols = (int)(w / cell);
	m_rows = (int)(h / cell);
}

void JesseStripsObject::PlayNoSound() { Music_PlaySound(0x213d); }   // 0x4b8070

void JesseStripsObject::ShowHint(bool on)   // v25 0x4b8080
{
	if (on) {
		m_hintMode = true;
		ClearSelection();
		SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f)));
		ShowPrompt(m_hintPrompt, kPrompt, 0x235);
		SelectTray(m_tray, 0);
		UpdateWindow(m_hwndPuzzle);
	} else {
		m_hintMode = false;
		ShowPrompt("", kPrompt, 0x235);
		SelectTray(m_tray, 0);
		UpdateWindow(m_hwndPuzzle);
	}
}

bool JesseStripsObject::IsOverTab(POINT p) const   // 0x4b8160
{
	for (const RECT &r : kTab)
		if (PtInRect(&r, p)) return true;
	return false;
}

void JesseStripsObject::CoachEvent(int p)   // 0x4b81d0
{
	if (g_solved) return;
	if (m_coachState == 10 && p != 10) return;
	if (p == 10 && m_coachState == 10) m_coachState = 0;
	else if (p == 11) {
		ShowTip(m_s1d4, kPrompt, 0x235, 0);
		return;
	} else {
		const ExeTables &tb = Tables();
		if (!tb.ok || m_coachState < 0 || m_coachState > 9 || p < 0 || p > 9) return;   // PORT: the table is the exe's (unreadable: no lesson step)
		int n = tb.lesson[m_coachState][p];
		if (m_coachState == n) return;
		m_coachState = n;
	}
	switch (m_coachState) {
	case 0: case 1: ShowTip(m_lesson[0], kPrompt, 0x235, 1); return;
	case 2: case 3: case 4: case 5: case 6: case 7: case 8: case 9: ShowTip(m_lesson[m_coachState - 1], kPrompt, 0x235, 0xfa); return;
	default: ShowTip(m_s1d4, kPrompt, 0x235, 0); return;
	}
}

void JesseStripsObject::CancelPendingSingle()   // HandleMsg's inline helper
{
	if (m_pendingSingle) {
		m_pendingSingle = false;
		DragBeginOrEnd(true, m_pendingCell);
		m_pendingCell = Cell{-1, -1};
	}
}

void JesseStripsObject::RedrawAfterTrayChange()   // HandleMsg's inline helper
{
	m_target = &m_offscreen;
	SelectTray(m_tray, 0);
	m_work.BitBlt(0, 0, m_work.Width(), m_work.Width(), &m_offscreen, 0, 0, kRopSrcCopy);
	m_target = &m_work;
	RedrawDragRegion();
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	UpdateWindow(m_hwndPuzzle);
}

void JesseStripsObject::OnPause()   // v12 0x4afe90
{
	if (CButton *b = FindButton(kRotateKey)) b->Disable();
	m_paused = true;
}

void JesseStripsObject::OnResume()   // v13 0x4b0060
{
	m_paused = false;
	if (g_solved) {
		RedrawBackground(-1);
		BlitFinishedPicture(true);
		InvalidateRect(m_hwndPuzzle, nullptr, 0);
		UpdateWindow(m_hwndPuzzle);
	} else {
		if (CButton *b = FindButton(kRotateKey)) b->Enable();   // QUIRK (kept): enabled whatever m_rotateEnabled says
		SelectTray(m_tray, 0);
		if (m_rotateEnabled)
			if (CButton *b = FindButton(kRotateKey)) b->Enable();
	}
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void JesseStripsObject::AutoSolve()   // v22 0x4b0290
{
	for (auto &t : m_trays) t.clear();
	m_selection.clear();
	for (Piece &p : m_pieces) {
		p.placed = 1;
		p.pos = p.targetPos;
		p.kind = p.targetDir;
	}
	m_winPending = true;
}

void JesseStripsObject::OnButton(int)   // v20 0x4b0330
{
	if (m_selection.size() != 1) {
		PlayNoSound();
		return;
	}
	RotateSelected((GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0);
}

std::vector<uint8_t> JesseStripsObject::PuzzleFileBytes() const   // SavePuzzleFile 0x4b7600's writes
{
	int cnt = 0;
	for (int i = 0; i < m_cols && i < 45; i++)
		for (int j = 0; j < m_rows && j < 45; j++)
			if (m_cellMask[i][j]) cnt++;
	int size = 4;
	size += (int)m_fileName.size() + 1;
	size += (int)m_pictureName.size() + 0x4e + (cnt + m_pieceCount * 8) * 8;
	std::vector<uint8_t> b;
	Put32(b, (uint32_t)size);
	Put32(b, 2);   // g_0058a114: the format version
	for (int v : {m_cell, m_v44, m_v48, m_v4c, m_cols, m_rows, m_pieceCount, m_tray}) Put32(b, (uint32_t)v);
	b.push_back(m_gridOverlay);
	// strcpy into a 256-byte buffer, then strlen + 1 bytes (PORT: a name of 256 bytes or more overflowed the exe's buffer)
	for (const std::string *s : {&m_fileName, &m_pictureName}) {
		std::string t = s->substr(0, 255);
		b.insert(b.end(), t.begin(), t.end());
		b.push_back(0);
	}
	for (int i = 0; i < 5; i++) Put32(b, (uint32_t)m_trays[i].size());
	for (int i = 0; i < 5; i++)
		for (unsigned id : m_trays[i]) Put32(b, id);
	for (unsigned k = 0; k < (unsigned)m_pieceCount && k < m_pieces.size(); k++) {
		const Piece &p = m_pieces[k];
		for (int v : {p.pos.x, p.pos.y, p.kind, p.savePos.x, p.savePos.y, p.saveKind, p.targetPos.x, p.targetPos.y, p.targetDir}) Put32(b, (uint32_t)v);
		b.push_back(p.placed);
		for (int v : {p.length, p.src[0], p.src[1], p.src[2], p.src[3]}) Put32(b, (uint32_t)v);
	}
	Put32(b, (uint32_t)cnt);
	for (int i = 0; i < m_cols && i < 45; i++)
		for (int j = 0; j < m_rows && j < 45; j++)
			if (m_cellMask[i][j]) {
				Put32(b, (uint32_t)i);
				Put32(b, (uint32_t)j);
			}
	return b;
}

bool JesseStripsObject::SaveState(Directory *dir)   // v26 0x4b7600 SavePuzzleFile (equivalent row)
{
	MultiFile f;
	if (!f.Create(kFile, dir)) return false;   // Open_0048a2d0(name, dir); !f.v18()
	std::vector<uint8_t> b = PuzzleFileBytes();
	f.Write(b.data(), (uint32_t)b.size());
	f.Close();
	return true;
}

LRESULT JesseStripsObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4b04a0 (equivalent row)
{
	switch (msg) {
	case WM_SETCURSOR:
		if (m_hintMode)
			if (HCURSOR c = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f))) {
				SetCursor(c);
				return 1;
			}
		break;
	case WM_PAINT: {
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		RECT rc = ps.rcPaint;
		Surface *t = m_target ? m_target : &m_work;
		if (m_paused) {
			PaintBackdrop(t);
			HDC src = CreateSurfaceDC(*t);
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
		} else if (t->HasPixels()) {
			HDC src = CreateSurfaceDC(*t);
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
		}
		PaintOverlays(ps.hdc);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_KEYDOWN:
		if (m_paused) break;
		switch (wp) {
		case 0x31: case 0x32: case 0x33: case 0x34: case 0x35:
			CancelPendingSingle();
			SelectTray((int)wp - 0x31, 0);
			if (m_dragging) RedrawAfterTrayChange();
			break;
		case 0x61: case 0x62: case 0x63: case 0x64: case 0x65:
			CancelPendingSingle();
			SelectTray((int)wp - 0x61, 0);
			if (m_dragging) RedrawAfterTrayChange();
			break;
		case 0x47:
			if (GetAsyncKeyState(VK_CONTROL) & 0x8000) ToggleGridOverlay();
			break;
		case 0x21:
			if (!m_dragging) {
				if (!m_rotateEnabled) PlayNoSound();
				else RotateSelected(true);
			}
			break;
		case 0x22:
			if (!m_dragging) {
				if (!m_rotateEnabled) PlayNoSound();
				else RotateSelected(false);
			}
			break;
		case 9: {
			int k = (int)NextTray();
			CancelPendingSingle();
			if (m_dragging) MoveSelectionToTray(m_tray, k);
			SelectTray(k, 0);
			if (m_dragging) RedrawAfterTrayChange();
			break;
		}
		}
		break;
	case WM_TIMER:   // (any timer of the window: the type has only 8999)
		if (m_dragging && m_hoverTab != -1) {
			MoveSelectionToTray(m_tray, m_hoverTab);
			SelectTray(m_hoverTab, 0);
			if (m_dragging) RedrawAfterTrayChange();
		}
		StopTabHoverTimer();
		break;
	case WM_MOUSEMOVE:
		if (!m_paused) {
			CancelPendingSingle();
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			if (m_dragging) {
				if (DragUpdate(x, y)) {
					RedrawDragRegion();
					UpdateWindow(m_hwndPuzzle);
				}
				UpdateTabHover(x, y);
				if (IsOverTab(POINT{x, y})) {
					if (!m_tabCursorOn) {
						if (m_tabCursor) PushCursor(m_tabCursor);
						m_tabCursorOn = true;
					}
				} else if (m_tabCursorOn) {
					if (m_tabCursor) PopCursor();
					m_tabCursorOn = false;
				}
			} else {
				if (m_tabCursorOn) {
					if (m_tabCursor) PopCursor();
					m_tabCursorOn = false;
				}
				UpdateTabHover(x, y);
				UpdatePieceHover(POINT{x, y});
				if (m_banding) DrawRubberBandFrame(CellFromPointClamped(x, y));
			}
		}
		break;
	case WM_RBUTTONDOWN:
		if (!m_paused && !m_dragging) OnRButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
		break;
	case WM_LBUTTONUP:
		if (!m_paused) {
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			if (m_pendingSingle) {
				m_pendingSingle = false;
				m_selection.clear();
				const std::vector<int> &v = Stack(m_tray, m_pendingCell.x, m_pendingCell.y);
				if (!v.empty()) m_selection.insert((unsigned)v.back());   // PORT: an empty stack is not reached
				SelectTray(m_tray, 0);
				m_pendingCell = Cell{-1, -1};
			}
			if (m_dragging) DragBeginOrEnd(false, Cell{x, y});
			else if (m_banding) RubberBand(false, CellFromPointClamped(x, y));
		}
		break;
	case WM_LBUTTONDOWN:
		if (!m_paused) {
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			if (m_dragging || m_banding) return 0;
			OnLButtonDown(x, y, (wp & MK_SHIFT) || (wp & MK_CONTROL));
		}
		break;
	default:
		break;
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

// ================================================================ the hook's texts (th_jstext, th_jspoint, th_jstrays)
int HookTrayOf(const JesseStripsObject &o, int id)
{
	int r = -1;
	for (int t = 0; t < 5; t++)
		if (o.m_trays[t].count((unsigned)id)) r = t;   // (th_jstrays: the last tray that holds it)
	return r;
}

bool HookPoint(const JesseStripsObject &o, int i, int tray, int &ox, int &oy, int *cellk)
{
	if (i < 0 || (size_t)i >= o.m_pieces.size() || tray < 0 || tray > 4 || o.m_cell <= 0) return false;
	const Piece &e = o.m_pieces[(size_t)i];
	int x = e.pos.x, y = e.pos.y;
	for (int k = 0; k < e.length && k < 45; k++) {
		if (x >= 0 && x < 45 && y >= 0 && y < 45) {
			const std::vector<int> &v = o.Stack(tray, x, y);
			if (!v.empty() && v.back() == i) {
				ox = o.m_originX + x * o.m_cell + o.m_cell / 2;
				oy = o.m_originY + y * o.m_cell + o.m_cell / 2;
				if (cellk) *cellk = k;
				return true;
			}
		}
		if (e.kind == 1 || e.kind == 3) y++;
		else x++;
	}
	return false;
}

std::string HookText(const JesseStripsObject &o, bool dump, int wx, int wy)
{
	char line[900];
	std::string t;
	int np = (int)o.m_pieces.size();
	std::snprintf(line, sizeof line, "jesse: pieces %d tray %d selected %d ", np, o.m_tray, (int)o.m_selection.size());
	std::string l = line;
	if (o.m_selection.empty()) l += "-";
	bool first = true;
	for (unsigned id : o.m_selection) {
		l += (first ? "" : ",") + std::to_string(id);
		first = false;
	}
	std::string grabbed = o.m_dragging ? std::to_string(o.m_grabbed) : std::string("-");
	std::snprintf(line, sizeof line, " hover %d hovertab %d paused %d hint %d drag %d band %d rotate %d pending %d %d,%d anchor %d,%d grabbed %s winpending %d "
	              "solved %d grid %d tabcursor %d coach %d lesson %d", o.m_hoverPiece, o.m_hoverTab, (int)o.m_paused, (int)o.m_hintMode, (int)o.m_dragging,
	              (int)o.m_banding, (int)o.m_rotateEnabled, (int)o.m_pendingSingle, o.m_pendingCell.x, o.m_pendingCell.y, o.m_anchor.x, o.m_anchor.y,
	              grabbed.c_str(), (int)o.m_winPending, (int)g_solved, (int)o.m_gridOverlay, (int)o.m_tabCursorOn, o.m_coachState, (int)o.m_lessonMode);
	l += line;
	if (dump) {
		std::snprintf(line, sizeof line, " window origin %d,%d", wx, wy);
		l += line;
	}
	t += l + "\n";
	const Rect &br = o.m_boardRect;
	std::snprintf(line, sizeof line, " board cell %d cols %d rows %d origin %d,%d margin %d,%d rect %d,%d,%d,%d count %d", o.m_cell, o.m_cols, o.m_rows, o.m_originX,
	              o.m_originY, o.m_marginCols, o.m_marginRows, (int)br.left, (int)br.top, (int)br.right, (int)br.bottom, o.m_pieceCount);
	t += line;
	if (dump) {
		std::snprintf(line, sizeof line, " v44 %d v48 %d v4c %d", o.m_v44, o.m_v48, o.m_v4c);
		t += line;
	}
	t += "\n";
	for (int k = 0; k < 5; k++) {
		std::snprintf(line, sizeof line, " tray %d count %d ids ", k, (int)o.m_trays[k].size());
		l = line;
		if (o.m_trays[k].empty()) l += "-";
		first = true;
		for (unsigned id : o.m_trays[k]) {
			l += (first ? "" : ",") + std::to_string(id);
			first = false;
		}
		t += l + "\n";
	}
	int placed = 0;
	for (int i = 0; i < np && i < 512; i++) {
		const Piece &e = o.m_pieces[(size_t)i];
		placed += e.placed != 0;
		int tr = HookTrayOf(o, i);
		std::snprintf(line, sizeof line, " piece %d tray %d pos %d,%d kind %d save %d,%d %d target %d,%d %d placed %d len %d", i, tr, e.pos.x, e.pos.y, e.kind,
		              e.savePos.x, e.savePos.y, e.saveKind, e.targetPos.x, e.targetPos.y, e.targetDir, (int)e.placed, e.length);
		t += line;
		if (dump) {
			int cx = -1, cy = -1;
			if (tr >= 0 && HookPoint(o, i, tr, cx, cy)) {
				POINT q{cx, cy};
				if (o.m_hwndPuzzle) ClientToScreen(o.m_hwndPuzzle, &q);   // (screen = the main window's client: script coordinates)
				cx = q.x;
				cy = q.y;
			}
			std::snprintf(line, sizeof line, " src %d,%d,%d,%d click %d,%d", e.src[0], e.src[1], e.src[2], e.src[3], cx, cy);
			t += line;
		}
		t += "\n";
	}
	for (int k = 0; k < 5; k++)
		for (int y = 0; y < 45; y++) {
			std::snprintf(line, sizeof line, " grid %d row %d:", k, y);
			l = line;
			bool any = false;
			for (int x = 0; x < 45; x++) {
				const std::vector<int> &v = o.Stack(k, x, y);
				if (v.empty()) continue;
				any = true;
				l += " " + std::to_string(x) + "=";
				for (size_t j = 0; j < v.size() && j < 32; j++) l += (j ? "." : "") + std::to_string(v[j]);
			}
			if (any) t += l + "\n";
		}
	std::snprintf(line, sizeof line, "jesse: %d of %d pieces placed\n", placed, np);
	t += line;
	return t;
}

} // namespace js
} // namespace pb
