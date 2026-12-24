// pb/evlog.h -- EVT1: the event log (docs/EVENT_LOG.md), the port's writer. The rebuilt exe's test hook
// (src_test/testhook.cpp) writes the same lines; tools/BLD5/evcmp.py compares the two.
//
// One writer for every screen and puzzle type: the emit points sit in the functions that mirror the original ones (each names
// the original address it stands for, the same address the hook's line carries), the idle-frame comparison (controls, watched
// files, the game state, the open puzzle's state) runs from the runner's frame (PollIdle).
// OFF BY DEFAULT: g_level == 0; every emit point is `if (evlog::On())`, one integer compare, and builds no string when off.
// PORT test hook: not part of the game's behaviour; nothing here changes a value the game reads.
#ifndef PB_EVLOG_H
#define PB_EVLOG_H
#include "pb/win.h"

#include <cstdint>
#include <string>

namespace pb {
class CButton;
namespace evlog {

extern int g_level;                                   // 0 off, 1 flow, 2 + game / puzzle state, 3 + drawing calls
inline bool On(int level = 1) { return g_level >= level; }

bool Open(const std::string &path, int level);        // starts a log (the file is replaced)
void Close();
void Frame();                                         // one idle frame of the runner (the log's time = frames x 10 ms)
void Start();                                         // the first `waitscreen` reached: t = 0 from here
void Anchor(int scriptLine);                          // a script command starts (the line's anchor sLINE+REL)

// one line: KIND@WHERE ARGS (WHERE = six hex digits of the original address, an API name, `idle` or `script`)
void Emit(const char *kind, uint32_t addr, const std::string &args);
void EmitAt(const char *kind, const char *where, const std::string &args);

// fixed spellings (docs/EVENT_LOG.md section 4)
std::string Q(const std::string &s);                  // "text" with \xHH escapes
std::string Rc(const pbwin::RECT &r);                 // l,t,r,b
std::string Role(pbwin::HWND h);                      // main / dialog / child / popup
// PORT26 (docs/EVENT_LOG.md v8): the `tip` line's text: `LEN "TEXT"` (LEN = the length in bytes, TEXT = its first 300 bytes as Q spells them)
std::string TipText(const std::string &s);

// the idle-frame comparison: controls (ctl), watched files (file), level 2 the game state (game) and the open puzzle (pz)
void PollIdle();
// PORT13: the entry of CButton::Draw 0x501310 (the radio buttons' strips: `strip` start / end lines)
void StripDraw(const CButton *b);
// PORT14 (docs/EVENT_LOG.md v5): the city's reward fly-outs. FlyoutCall at the entry of StartRewardFlyout 0x406a40 / _b 0x406c60
// (`flyout@ADDR SLOT FLY`); FlyoutTick at the entry of CCityScreen::Tick 0x406e80 with the queue's state and the two sprites (token
// +0x53c, hint +0x4d4) and m_8c4: `flyout@406e80 start KIND X,Y VX,VY US` / `end KIND X,Y REPAINTS` (the hook's th_evflytick)
struct FlySprite { float x, y, vx, vy; };
void FlyoutCall(uint32_t addr, int slot, bool fly, const void *screen, const FlySprite &sprite);   // (an open flight of that kind ends)
void FlyoutTick(const void *screen, int ev, const FlySprite &token, const FlySprite &hint, float secs);
// the open puzzle's state text (the hook's `dump` lines of that type); set by the type while it is open, nullptr when none
using StateWriter = std::string (*)();
void SetPuzzleWriter(StateWriter w);
// the hook's `dump` text of each ported type (src_test/testhook.cpp th_dumprings / th_dumpfocal / th_dumpoverlap; "" when that type is
// not open) and of whichever is open; also the dumps the M11 / M12 reference replays compare
std::string RingsText();
std::string FocalText();
std::string OverlapText();
std::string SlicesText();   // PORT21 (v7): th_slstate of the open Slices puzzle (pb/lambchops.h HookStateText), "" when none
std::string ImageHoleText();   // PORT27 (v8): th_ihstate of the open Image Hole puzzle (pb/imagehole.h HookStateText), "" when none
// ---- LANE JS (PORT-JS, M31) BEGIN
std::string JesseText();   // v9 draft (docs/EVENT_LOG_V9_DRAFT_REF28.md): th_jstext(.., 0) of the open Jesse's Strips puzzle, "" when none
// ---- LANE JS END
// PORT-OL begin
std::string OuterLayerText();   // M30 (v9 draft 2.1): th_olstate of the open Outer Layer puzzle (pb/outerlayer.h HookStateText), "" when none
// PORT-OL end
std::string PuzzleText();

} // namespace evlog
} // namespace pb
#endif
