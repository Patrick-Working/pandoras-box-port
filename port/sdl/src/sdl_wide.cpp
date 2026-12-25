// sdl_wide.cpp -- WID2 (docs/PORT_WIDE.md), version 1: the WIDE view in the SDL back end: the housing's two panels beside the game's picture, the
// small buttons it replaces covered, the mouse (and a finger) on it. The housing itself (pb/housing.h) knows nothing of SDL.
//
// The game's own 800 x 600 surface is never touched: covers are laid into the back end's texture only. The panels are painted at the output's real
// size, only when something on them changed, in WideTick, after a resize and with a press; never while the game draws its own picture (Present).
#include "pb/sdl_backend.h"
#include "sdl_wide.h"
#include "pb/text_notes.h"
#include "pb/wide_frames.h"
#include "pb/story.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace pbsdl {

using pb::housing::Cover;
using pb::housing::Housing;

namespace {
// Planted errors (Backend::WidePlant; tests/app_test.cpp proves that each is caught)
enum { kPlantNone, kPlantOldPaint, kPlantOldSize, kPlantNoCover, kPlantCoverHits, kPlantHoverHits, kPlantMovie, kPlantNoRestore,
	// (TCH2) touch and the magnifier
	kPlantNoLift, kPlantLongPress, kPlantParkHeld, kPlantNoPark, kPlantTwoFingers, kPlantDropLow, kPlantTapLift, kPlantNoLoupe, kPlantLoupeOff, kPlantNoAim,
	kPlantNoArrows, kPlantArrowMiss,     // (ALN1) the tray arrows small; a press beside the small one goes nowhere
	kPlantSmallMenu, kPlantMenuThrough,  // the game's small drop-down is seen beside the box; a press beside the box goes to the game
	kPlantUnheard,                         // (TCH2) a drag that the background ended is not let go
	kPlantSharpAll, kPlantSharpOld,     // (HDU1) the sharper layer also where something else is shown; it stays as it was
	kPlantHdStays,                      // the layer stays although the pictures are switched off
	kPlantSharpAside,                   // (HDG1) the sharper pictures lie beside their places
	kPlantTestColour,                   // (the test's own)
	kPlantThumb, kPlantLateLeave, kPlantNoEnter, kPlantPalm, kPlantNoWait, kPlantHangs, kPlantHidden, kPlantNoMark, kPlantFirstStack, kPlantNoTurn, kPlantTurnLost, kPlantOldLoupe,
	kPlantZoomMiss, kPlantPinchPress, kPlantZoomStays, kPlantZoomSpill, kPlantZoomCovers, kPlantZoomLayer, kPlantPinchAims, kPlantLiftLost,
	// (TXT1)
	kPlantTextOff,                      // the texts are not drawn anew at all: the look before
	kPlantTextStays, kPlantTextMissing, kPlantTextAside, kPlantTextThrough, kPlantTextDouble, kPlantTextTwice,   // (TextView::Plant, in its order)
	kPlantTextZoom, kPlantTextLoupe, kPlantTextFilm, kPlantSharpSeams,
	// (PAN1)
	kPlantLoupeHere,                    // the magnifier left on from another puzzle works in Image Hole and Rotascope, which have none
	kPlantFieldAll,                     // the whole picture is enlarged, as before
	kPlantFieldPress,                   // the column shows its normal size but a press there goes where the enlarged picture would have it
	kPlantCarryCut,                     // a carried piece is not drawn on its own: cut at the field's edge, there twice
	kPlantCarrySmall,                   // a carried piece keeps the column's size over the enlarged field
	kPlantSlideClicks,                  // a finger that slid the picture clicks when it is lifted
	kPlantSlidePress,                   // the press counts at once and the finger slides the picture as well: a click before every slide
	kPlantSlidePiece,                   // it slides wherever it lands, on a piece too
	kPlantSlideFar,                     // the picture can be slid past its edge
	// (LST1) the lists
	kPlantSwipeBack, kPlantSwipePast, kPlantSwipeForever, kPlantSwipeJump, kPlantSwipeNoCatch,   // (ListSwipe::Planted, in its order)
	kPlantSwipeSideways,                // sideways movement scrolls as well
	kPlantSwipePicks,                   // a finger that swiped the list picks a row when it is lifted
	kPlantSwipePress,                   // the press counts at once and the list is swiped as well
	kPlantSwipeNoTap,                   // a finger that stays picks nothing either
	kPlantSwipeTwo,                     // a second finger does not stop it
	// (LST2) a scrolled text: its lines are not in their texture; they lie a pixel lower; there are none; it is taken for whole where something lies over it
	kPlantStripLate, kPlantStripOff, kPlantStripNone, kPlantStripThrough,
	// the Back key is Esc over a box too; it goes on closing (and asks to quit) while it is held
	kPlantBackEsc, kPlantBackHeld,
	// the sharp ground of a scrolled text lies a pixel beside its place
	kPlantGroundOff };
	                                    // (TCH3) a finger on the housing blocks the picture; the late move away takes the pointer
	                                    // from a finger; a finger that comes into the picture is not seen; a resting one stays; the press goes into the midst of a click;
	                                    // a press on one of several strips is let go beside the puzzle, which does not hear it;
	                                    // a finger that aims presses the game's small Back, which is not to be seen, by its lift there;
	                                    // no frame round the stack that Rotate turns; always the first stack; a second finger turns nothing; the pointer stays where
	                                    // the turn left it; the enlarged part is of the game's own pixels where the sharper ones lie;
	                                    // enlarged by two fingers: a press goes where it would go otherwise (sdl_backend.cpp ToFrame); the first of the two presses; it
	                                    // stays so behind a box; it lies over the bars; hidden buttons are felt where they are not; the sharper pictures stay small;
	                                    // the last of the two fingers aims; a quick lift beside the picture is lost
constexpr int kEdge = 80;                                      // (TCH3) so near the picture's edge a finger that does not move is a hand that holds the phone
const uint64_t kTickMs = 15;                                   // the game's state is read at most so often
SDL_Texture *LettersTexture(SDL_Renderer *renderer, pb::housing::TextView &text, pb::housing::TextView::Canvas &c, SDL_Texture *&t, const pb::housing::TextView::Eye &eye, const pb::housing::Middle &middle = pb::housing::Middle());   // (TXT1)
} // namespace

SDL_Texture *NewTexture(SDL_Renderer *renderer, SDL_PixelFormat format, SDL_TextureAccess access, int w, int h)
{
	pb::cost::now.made++;
	return SDL_CreateTexture(renderer, format, access, w, h);
}

bool PutTexture(SDL_Texture *t, const SDL_Rect *r, const void *px, int pitch)
{
	pb::cost::now.puts++;
	pb::cost::now.bytes += (uint64_t)(r ? r->h : t->h) * (uint64_t)(r ? r->w : t->w) * SDL_BYTESPERPIXEL(t->format);
	return SDL_UpdateTexture(t, r, px, pitch);
}

void Backend::OpenWide(pb::Directory *screens, bool labels, std::function<void(bool)> changed, std::shared_ptr<const pb::housing::HdUi> sharp, bool hd, std::function<void(bool)> hdChanged)
{
	m_wide.reset(new Wide);
	if (sharp) m_wide->sharp.reset(new pb::housing::SharpView(sharp, [this] { Wake(); }));
	if (sharp && !m_opt.sharpMemory.empty()) m_wide->sharp->Remember(m_opt.sharpMemory);
	m_wide->shown.assign((size_t)pb::housing::SharpView::kW * pb::housing::SharpView::kH, 0x8000);   // (nothing the game has)
	m_wide->inTexture = m_wide->shown;
	pb::textnotes::SetOn(true);
	pb::g_wideScreens = true;                                   // UIX1: the screens' larger places
	m_wide->h.Pictures().UseSharp(std::move(sharp));
	m_wide->h.LoadArt(screens);
	m_wide->h.SetLabels(labels);
	m_wide->h.SetViewer(m_opt.viewer);
	m_wide->h.KeepWood(m_opt.woodDir, m_opt.woodStamp);
	m_wide->labels = labels;
	m_wide->labelsChanged = std::move(changed);
	m_wide->h.SetHd(hd);
	m_wide->hd = m_wide->h.HdOn();
	m_wide->hdChanged = std::move(hdChanged);
	WideGeometry();
	Redraw();
}

void Backend::NewSharp(std::shared_ptr<const pb::housing::HdUi> sharp, pb::Directory *screens)
{
	if (!m_wide || !sharp) return;
	Wide &w = *m_wide;
	w.sharp.reset(new pb::housing::SharpView(sharp, [this] { Wake(); }));
	if (!m_opt.sharpMemory.empty()) w.sharp->Remember(m_opt.sharpMemory);
	w.h.NewSharp(std::move(sharp), screens);
	w.hd = w.h.HdOn();                                         // (nothing the person has switched)
	for (Wide::ArrowTexture &a : w.arrowTextures) if (a.t) SDL_DestroyTexture(a.t);
	w.arrowTextures.clear();
	WideDropTextures();
	w.look = true;
	WideShow(false);
	Redraw();
}

void Backend::OfferPack(std::function<void()> pages)
{
	if (!m_wide) return;
	m_wide->packPages = std::move(pages);
	m_wide->h.OfferPack(!!m_wide->packPages);
}

// PACK1: the pages of the program in the game's window: the game stands still as if another program were in front, then the window is made whole again
void Backend::WidePages()
{
	if (!m_window || !m_renderer) return;
	pbwin::SetAppActive(false);
	const std::function<void()> f = m_wide->packPages;
	f();
	UpdateGeometryFromWindow();                                // (it may have another size now; nothing of this came here)
	RestoreRenderer(false);
	pbwin::SetAppActive(true);
	m_textOn = SDL_TextInputActive(m_window);
	TextInputWanted(m_textWanted);
	const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window);
	SDL_Event e;
	SDL_zero(e);
	e.type = flags & SDL_WINDOW_MINIMIZED ? SDL_EVENT_WINDOW_MINIMIZED : SDL_EVENT_WINDOW_FOCUS_LOST;
	e.window.windowID = SDL_GetWindowID(m_window);
	if (flags & SDL_WINDOW_MINIMIZED || !(flags & SDL_WINDOW_INPUT_FOCUS)) SDL_PushEvent(&e);
}

Housing *Backend::TheHousing() const { return m_wide ? &m_wide->h : nullptr; }
SDL_Texture *Backend::SideTexture(bool left) const { return m_wide ? m_wide->side[left ? 0 : 1] : nullptr; }
const std::vector<Cover> &Backend::CoveredNow() const
{
	static const std::vector<Cover> none;
	return m_wide ? m_wide->covers : none;
}

const std::vector<pb::housing::Arrow> &Backend::ArrowsNow() const
{
	static const std::vector<pb::housing::Arrow> none;
	return m_wide ? m_wide->arrows : none;
}

Backend::FingersState Backend::FingersNow() const
{
	FingersState s;
	s.picture = m_touch.Active();
	s.housing = m_wide && m_wide->fingerOn;
	s.enlarged = m_wide && m_wide->loupe;
	s.two = m_wide && m_wide->pinch.on;
	return s;
}

void Backend::WideGeometry()
{
	Wide &w = *m_wide;
	if (WidePlant == kPlantOldSize && w.painted[0].w) return;
	const int W = std::max(1, m_pixW), H = std::max(1, m_pixH);
	Housing::Box free{0, 0, W, H};                             // (a phone's cut-out: nothing of the game under it)
	SDL_Rect safe;
	if (WideSafe.w > 0) free = Housing::Box{WideSafe.x, WideSafe.y, WideSafe.w, WideSafe.h};
	else if (m_window && m_winW > 0 && m_winH > 0 && SDL_GetWindowSafeArea(m_window, &safe)) {   // (in window units)
		const double kx = (double)W / m_winW, ky = (double)H / m_winH;
		free.x = (int)std::ceil(safe.x * kx - 1e-6);
		free.y = (int)std::ceil(safe.y * ky - 1e-6);
		free.w = (int)std::floor((safe.x + safe.w) * kx + 1e-6) - free.x;
		free.h = (int)std::floor((safe.y + safe.h) * ky + 1e-6) - free.y;
	}
	w.h.SetSize(W, H, free);
	const Housing::Box f = w.h.Frame();
	m_view.x = f.x;
	m_view.y = f.y;
	m_view.w = f.w;
	m_view.h = f.h;
	m_zoom = 1;
	w.pinch.on = false;
	m_view.integer = f.w % m_frameW == 0 && f.h % m_frameH == 0;
	WideShow(false);
}

void Backend::WideDropTextures()
{
	if (!m_wide) return;
	for (int i = 0; i < 2; i++) {
		if (m_wide->side[i]) SDL_DestroyTexture(m_wide->side[i]);
		m_wide->side[i] = nullptr;
		m_wide->stale[i] = true;
	}
	if (m_wide->menu) SDL_DestroyTexture(m_wide->menu);
	m_wide->menu = nullptr;
	m_wide->menuStale = true;
	for (Wide::ArrowTexture &a : m_wide->arrowTextures) if (a.t) SDL_DestroyTexture(a.t);
	m_wide->arrowTextures.clear();
	if (m_wide->layer) SDL_DestroyTexture(m_wide->layer);
	m_wide->layer = nullptr;
	for (SDL_Texture **t : {&m_wide->lettersTexture, &m_wide->loupeTexture, &m_wide->fieldTexture, &m_wide->apart.t, &m_wide->lines}) {
		if (*t) SDL_DestroyTexture(*t);
		*t = nullptr;
	}
	m_wide->linesAt.clear();
	m_wide->linesNext = 0;
	for (Wide::GroundTexture &g : m_wide->grounds) if (g.t) SDL_DestroyTexture(g.t);
	m_wide->grounds.clear();
	m_wide->textLook = true;
	m_wide->covers.clear();                                    // (the frame's texture goes too)
}

// the housing as the game stands now; a side is painted only when it looks different. DRAW: and shown at once
void Backend::WideShow(bool draw)
{
	Wide &w = *m_wide;
	bool any = false;
	w.h.Update();
	for (int i = 0; i < 2; i++) {
		const Housing::Box b = w.h.Side(!i);
		if (w.drawn[i] == w.h.Revision(!i) && w.painted[i].w == b.w && w.painted[i].h == b.h) continue;
		if (WidePlant == kPlantOldPaint && w.painted[i].w == b.w && w.painted[i].h == b.h) continue;
		w.painted[i] = w.h.Paint(!i);
		w.drawn[i] = w.h.Revision(!i);
		w.stale[i] = any = true;
	}
	const Housing::Box mb = w.h.MenuPlace();
	if (w.h.MenuOpen() != w.menuOpen || (w.h.MenuOpen() && (w.menuDrawn != w.h.MenuRevision() || w.menuPainted.w != mb.w || w.menuPainted.h != mb.h))) {
		w.menuOpen = w.h.MenuOpen();
		w.menuPainted = w.h.PaintMenu();
		w.menuDrawn = w.h.MenuRevision();
		w.menuStale = any = true;
	}
	if (w.h.LabelsOn() != w.labels) {
		w.labels = w.h.LabelsOn();
		if (w.labelsChanged) w.labelsChanged(w.labels);
	}
	if (w.h.HdOn() != w.hd) {
		w.hd = w.h.HdOn();
		w.look = w.textLook = any = true;
		if (!w.hd && w.sharp && WidePlant != kPlantHdStays) w.sharp->Drop();                  // (HDG1: nothing of them is kept)
		for (Wide::ArrowTexture &a : w.arrowTextures) if (a.t) SDL_DestroyTexture(a.t);   // (drawn from the other pictures)
		w.arrowTextures.clear();
		if (w.hdChanged) w.hdChanged(w.hd);
	}
	if (any && draw) Redraw();
}

void Backend::WideTick()
{
	if (!m_wide) return;
	Wide &w = *m_wide;
	WidePark();
	WideReturn();
	const uint64_t now = NowMs();
	w.swipe.Tick(now);
	if (w.swipe.Held() && m_touch.Active() && !w.swipe.There()) LetFingerGo();        // (LST1: another window is in front; the lift is not for it)
	if (now - w.last < kTickMs && !w.h.Pending()) return;
	w.last = now;
	// after a click of the housing's own the game's pointer goes away again (else the small button stays lit and shows its name beside its cover)
	if (w.h.Pending() || (w.parked && w.h.Now().box)) w.leave = true;
	else if (w.leave && !pbwin::InputPending() && !w.h.Now().box) {   // (behind a box or the menu the button would not hear it)
		w.leave = false;
		w.parked = true;
		if (!w.game && (!m_touch.Active() || WidePlant == kPlantLateLeave) && !pb::housing::PieceInHand()) {               // (twice: a move to the place where the pointer already is would be none)
			pbwin::InputNeutralMove(-2, -1);
			pbwin::InputNeutralMove(-1, -1);
		}
	}
	const bool turned = w.h.Pending();
	w.h.Pump();
	if (turned && !w.h.Pending() && m_touch.Active() && WidePlant != kPlantTurnLost) m_touch.Again();
	if (w.h.Work() && now - w.asked >= 1000) {
		w.asked = now;
		w.h.Work()->Tick();
	}
	WideShow(true);
	if (w.h.TakePack() && w.packPages) return WidePages();
	pb::housing::g_turnPlant = WidePlant == kPlantFirstStack ? 1 : 0;
	Housing::Box ma;
	const bool mark = pb::housing::TurnMark(ma.x, ma.y, ma.w, ma.h) && WidePlant != kPlantNoMark;
	if (mark != w.mark || ma.x != w.markAt.x || ma.y != w.markAt.y || ma.w != w.markAt.w) {
		w.mark = mark;
		w.markAt = ma;
		Redraw();
	}
	if (m_touch.Waiting() && w.h.Now().box) LetFingerGo();       // (what it was to press is behind a box now)
	if (w.sharp && w.h.HdOn() && w.sharp->Arrived()) {          // (HDG1: a picture is ready)
		w.look = true;
		Redraw();
	}
	if (m_texture && w.covers != w.h.Covers()) {                // (it changed without the game drawing there)
		WideCovers(pbwin::Screen(), pb::Rect{0, 0, 0, 0}, true);
		Redraw();
	}
	if (m_texture && WideSeeArrows(pbwin::Screen())) Redraw();
	// (TCH3) a box, the menu, a film or another screen: the whole picture again
	if (m_zoom > 1 && WidePlant != kPlantZoomStays && (!pb::housing::ZoomHere() || w.zoomIn != pb::housing::ZoomHere())) WideZoom(1, 0, 0, 0, 0);
	if (pb::housing::Field f; m_zoom > 1 && WidePlant != kPlantFieldAll && pb::housing::FieldOf(f) && !(f == w.field)) {   // (it is of another size now)
		const SDL_Rect r = FieldSeen();
		const double x = r.x + r.w / 2.0, y = r.y + r.h / 2.0;
		WideZoom(m_zoom, (x - m_zoomed.x) * m_frameW / m_zoomed.w, (y - m_zoomed.y) * m_frameH / m_zoomed.h, x, y);
	}
	if (w.pinch.on && !pb::housing::ZoomHere()) w.pinch.on = false;
	if (w.zoomDraw) Redraw();
	pbwin::POINT p{-1, -1};
	const bool held = (m_touch.Active() && !m_touch.Slides()) || (w.game & 1u << SDL_BUTTON_LEFT);
	if (held) pbwin::GetCursorPos(&p);
	const bool on = held && (!m_opt.viewer || m_touch.Active()) && (w.h.Magnifies() || (WidePlant == kPlantLoupeHere && w.h.MagnifierOn())) && p.x >= 0 && p.y >= 0 && p.x < m_frameW && p.y < m_frameH && WidePlant != kPlantNoLoupe;
	const bool plain = held && !on && m_opt.viewer && m_touch.Active() && !w.pinch.on && pb::housing::ZoomHere() && p.x >= 0 && p.y >= 0 && p.x < m_frameW && p.y < m_frameH
		&& pb::housing::DragLift(1) > 0;                           // (SNP2)
	if (plain != w.plain) { w.plain = plain; w.loupe = !on && !plain; }
	if ((on || plain) != w.loupe || ((on || plain) && (p.x != w.loupeX || p.y != w.loupeY))) {
		w.loupe = on || plain;
		w.loupeX = (int)p.x;
		w.loupeY = (int)p.y;
		Redraw();
	}
}

int Backend::WoodRead() const { return m_wide ? m_wide->h.WoodRead() : 0; }
int Backend::AheadUsed() const { return m_wide && m_wide->sharp ? m_wide->sharp->AheadUsed() : 0; }
bool Backend::ViewerPlain() const { return m_wide && m_wide->loupe && m_wide->plain; }

// ---- TCH2: fingers in the game's picture
pb::TouchConfig Backend::WideTouch() const
{
	pb::TouchConfig c = m_opt.touch;
	if (WidePlant == kPlantLongPress) return c;
	c.wide = true;
	c.longPressRight = false;
	if (WidePlant != kPlantNoLift) c.lift = [this] { return pb::housing::DragLift(m_wide->inField ? m_zoom : 1); };
	if (WidePlant != kPlantNoAim) c.aim = [this] { return pb::housing::AimsFirst() && (m_wide->h.Magnifies() || pb::housing::ZoomHere()); };   // (Find and Fill: the click is the lift, so two fingers never fill)
	c.scan = [this] { return m_wide->h.Magnifies() && !(m_opt.viewer && m_zoom > 1); };   // (SNP3: in the enlarged picture one finger slides it, a tap fills)
	if (pb::housing::ZoomHere() && WidePlant != kPlantPinchPress) c.hold = 80;
	c.taken = [] { return pbwin::GetCapture() != nullptr; };
	if (WidePlant != kPlantLiftLost) c.deaf = pb::housing::LiftDeaf;
	c.settle = WidePlant == kPlantLiftLost ? 0 : 40;
	if (WidePlant != kPlantHangs) c.open = [] { return !pbwin::InputPending() && pb::housing::PressOpen(); };
	if (WidePlant != kPlantNoWait) c.wait = [this] { return m_wide->h.Pending(); };
	if (WidePlant == kPlantTapLift) c.slop = -c.ramp - 1;
	return c;
}

// the game's pointer goes away after the lift, once the game has read it: a piece of Overlap taken by it hangs on the pointer until it is put down
void Backend::WidePark()
{
	if (!m_touch.ParkDue() || pbwin::InputPending() || m_wide->h.Pending() || WidePlant == kPlantNoPark) return;
	if (pb::housing::PieceInHand() && WidePlant != kPlantParkHeld) return;
	m_touch.Parked();
	pbwin::InputNeutralMove(-1, -1);
}

// the part of the picture round the game's pointer, enlarged on the left side, and a cross where the pointer is
void Backend::WideLoupe()
{
	Wide &w = *m_wide;
	const Housing::Box b = w.h.Loupe();
	const double s = w.h.Scale(), k = w.plain ? (double)m_view.w / m_frameW * m_zoom : Housing::kLoupe * m_view.w / m_frameW * std::sqrt(m_zoom);   // (a pixel of the frame in the loupe; always larger than in the picture)
	if (!m_texture || b.w < 8 || b.h < 8) return;
	auto fill = [&](double x, double y, double fw, double fh, int r, int g, int bl) {
		const SDL_FRect q{(float)x, (float)y, (float)fw, (float)fh};
		SDL_SetRenderDrawColor(m_renderer, (Uint8)r, (Uint8)g, (Uint8)bl, 255);
		SDL_RenderFillRect(m_renderer, &q);
	};
	const int e = std::max(1, (int)(2 * s));
	fill(b.x, b.y, b.w, b.h, 206, 126, 58);
	fill(b.x + e, b.y + e, b.w - 2 * e, b.h - 2 * e, 24, 8, 3);
	// the picture's part, cut at its edges (beyond them the dark ground)
	const double cx = b.x + b.w / 2.0, cy = b.y + b.h / 2.0, hw = b.w / 2.0 - e, hh = b.h / 2.0 - e;
	const double px = w.loupeX + .5 + (WidePlant == kPlantLoupeOff ? 6 : 0), py = w.loupeY + .5;
	// (whole pixels of the frame, the rest cut off at the loupe's edge: SDL's software renderer knows no parts of a pixel)
	const double x0 = std::max(0.0, std::floor(px - hw / k)), y0 = std::max(0.0, std::floor(py - hh / k));
	const double x1 = std::min((double)m_frameW, std::ceil(px + hw / k)), y1 = std::min((double)m_frameH, std::ceil(py + hh / k));
	if (x1 > x0 && y1 > y0) {
		const SDL_FRect from{(float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0)};
		const SDL_FRect to{(float)(cx + (x0 - px) * k), (float)(cy + (y0 - py) * k), (float)((x1 - x0) * k), (float)((y1 - y0) * k)};
		SDL_SetTextureScaleMode(m_texture, SDL_SCALEMODE_LINEAR);   // (Redraw sets the mode for the picture itself each time)
		const SDL_Rect inside{b.x + e, b.y + e, b.w - 2 * e, b.h - 2 * e};
		SDL_SetRenderClipRect(m_renderer, &inside);
		SDL_RenderTexture(m_renderer, m_texture, &from, &to);
		if (const Wide::Apart &a = w.apart; a.on && a.t) {       // (PAN1)
			const SDL_FRect d{(float)(cx + (a.c.x - px) * k), (float)(cy + (a.c.y - py) * k), (float)(a.c.w * k), (float)(a.c.h * k)};
			SDL_RenderTexture(m_renderer, a.t, nullptr, &d);
		}
		// (TCH3) where the sharper pictures lie, theirs: the layer has more pixels than the game's picture
		if (SharpNow() && WidePlant != kPlantOldLoupe) {
			const double f = (double)m_view.w / m_frameW, q = k / f, lx = px * f, ly = py * f;
			const double u0 = std::max(0.0, std::floor(lx - hw / q)), v0 = std::max(0.0, std::floor(ly - hh / q));
			const double u1 = std::min((double)m_view.w, std::ceil(lx + hw / q)), v1 = std::min((double)m_view.h, std::ceil(ly + hh / q));
			const SDL_FRect part{(float)u0, (float)v0, (float)(u1 - u0), (float)(v1 - v0)};
			const SDL_FRect there{(float)(cx + (u0 - lx) * q), (float)(cy + (v0 - ly) * q), (float)((u1 - u0) * q), (float)((v1 - v0) * q)};
			SDL_SetTextureScaleMode(w.layer, SDL_SCALEMODE_LINEAR);
			if (u1 > u0 && v1 > v0) SDL_RenderTexture(m_renderer, w.layer, &part, &there);
			SDL_SetTextureScaleMode(w.layer, SDL_SCALEMODE_NEAREST);
		}
		if (WidePlant != kPlantTextLoupe) {                      // (TXT1) the letters at the size they have here
			pb::housing::TextView::Eye eye;
			eye.w = inside.w;
			eye.h = inside.h;
			eye.kx = eye.ky = k;
			eye.ox = px * k - (cx - inside.x);
			eye.oy = py * k - (cy - inside.y);
			if (SDL_Texture *t = LettersTexture(m_renderer, w.text, w.loupeLetters, w.loupeTexture, eye)) {
				const SDL_FRect d{(float)inside.x, (float)inside.y, (float)inside.w, (float)inside.h};
				SDL_RenderTexture(m_renderer, t, nullptr, &d);
			}
		}
		SDL_SetRenderClipRect(m_renderer, nullptr);
	}
	if (w.plain) return;                                       // (the piece itself shows where)
	const double gap = 5 * s, len = 8 * s, t = std::max(1.0, 1.2 * s);
	for (int i = 0; i < 2; i++) {                              // dark, then bright on it
		const double o = i ? 0 : t;
		const int r = i ? 255 : 0, g = i ? 214 : 0, bl = i ? 140 : 0;
		for (double d : {-gap - len, gap}) {
			fill(cx + d - o, cy - t / 2 - o, len + 2 * o, t + 2 * o, r, g, bl);
			fill(cx - t / 2 - o, cy + d - o, t + 2 * o, len + 2 * o, r, g, bl);
		}
	}
}

// FRESH: the part of the texture that has just come from the game's picture. Covers that went get the picture back, covers that are there are laid
// over it again. A box or the menu over one: the picture there
void Backend::WideCovers(const pb::Surface &screen, const pb::Rect &fresh, bool all)
{
	Wide &w = *m_wide;
	if (!m_texture || !screen.HasPixels() || WidePlant == kPlantNoCover) return;
	std::vector<Cover> now = w.h.Covers();
	const bool changed = now != w.covers;
	std::vector<uint16_t> px;
	auto put = [&](const Cover &c, bool wood) {
		const int W = c.right - c.left, H = c.bottom - c.top;
		if (c.left < 0 || c.top < 0 || c.right > screen.Width() || c.bottom > screen.Height() || W < 1 || H < 1) return;
		if (!wood || !pb::housing::CoverPixels(c, px)) px.assign((size_t)W * (size_t)H, 0x8000);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++) {
				uint16_t &p = px[(size_t)y * (size_t)W + (size_t)x];
				if (p & 0x8000) p = WidePixel(screen, c.left + x, c.top + y);
			}
		const SDL_Rect r{c.left, c.top, W, H};
		PutTexture(m_texture, &r, px.data(), W * 2);
		WideShown(r, px.data(), W);
	};
	if (changed)
		for (const Cover &c : w.covers)
			if (std::find(now.begin(), now.end(), c) == now.end()) put(c, false);
	for (const Cover &c : now)
		if (all || changed || !pb::RectEmpty(pb::RectIntersect(fresh, pb::Rect{c.left, c.top, c.right, c.bottom}))) put(c, true);
	w.covers = std::move(now);
}

// the tray arrows of the picture as it stands now; true = they look different
bool Backend::WideSeeArrows(const pb::Surface &screen)
{
	std::vector<pb::housing::Arrow> now;
	if (WidePlant != kPlantNoArrows) m_wide->h.Arrows(screen, now);
	auto put = [&](const pb::housing::Arrow &a, bool wood) {     // the small one's place: bare, or as the game's picture has it
		if (!m_texture || a.bareX < 0 || a.bareY < 0 || a.bareX + a.bareW > screen.Width() || a.bareY + a.bareH > screen.Height()) return;
		std::vector<uint16_t> px = a.bare;
		for (size_t i = 0; i < px.size(); i++)
			if (!wood || px[i] & 0x8000) px[i] = WidePixel(screen, a.bareX + (int)i % a.bareW, a.bareY + (int)i / a.bareW);
		const SDL_Rect r{a.bareX, a.bareY, a.bareW, a.bareH};
		PutTexture(m_texture, &r, px.data(), a.bareW * 2);
		WideShown(r, px.data(), a.bareW);
	};
	const bool changed = now != m_wide->arrows;
	if (changed)
		for (const pb::housing::Arrow &a : m_wide->arrows) put(a, false);
	for (const pb::housing::Arrow &a : now) put(a, true);      // (always: the game may have drawn there anew)
	m_wide->arrows = std::move(now);
	return changed;
}

// the frame's texture gets its pixels from WideText alone, as they are without the texts
bool Backend::WideSends() const { return m_wide && m_frameW == pb::housing::SharpView::kW && m_frameH == pb::housing::SharpView::kH && WidePlant != kPlantTextOff; }

void Backend::WideShown(const SDL_Rect &r, const uint16_t *px, int stride, bool sent)
{
	Wide &w = *m_wide;
	const int W = pb::housing::SharpView::kW;
	if (m_frameW != W || m_frameH != pb::housing::SharpView::kH) return;
	for (int y = 0; y < r.h; y++)
		for (int x = 0; x < r.w; x++) {
			const size_t i = (size_t)(r.y + y) * (size_t)W + (size_t)(r.x + x);
			w.shown[i] = (uint16_t)(px[(ptrdiff_t)y * stride + x] & 0x7fff);
			if (sent) w.inTexture[i] = w.shown[i];
		}
	w.look = w.textLook = true;
}

// ---- TXT1 (docs/PORT_TEXT.md)
pb::housing::TextView *Backend::TextNow() const { WideWhole(); return m_wide ? &m_wide->text : nullptr; }
const pb::housing::Picture *Backend::LettersNow(bool field) const { WideWhole(); return !m_wide ? nullptr : field ? (m_zoom > 1 && m_wide->fieldTexture ? &m_wide->fieldLetters.px : nullptr) : m_wide->lettersTexture ? &m_wide->letters.px : nullptr; }
const std::vector<uint16_t> &Backend::TextureNow() const
{
	static const std::vector<uint16_t> none;
	WideWhole();
	return m_wide ? m_wide->inTexture : none;
}

// ---- LST2 (pb/text_strip.h, docs/PORT_TEXT.md): a long text that is scrolled
// a phone's Back key: over a box it presses the button that changes nothing (pb/ui.h); that press does nothing else, however long it is held.
// false: nothing is open: it is Esc
bool Backend::WideBack(bool down, bool repeat)
{
	if (WidePlant == kPlantBackEsc) return false;
	if (down && (!repeat || WidePlant == kPlantBackHeld)) m_backTaken = pb::BackKey();
	return m_backTaken;
}

void Backend::StripNever(bool on)
{
	m_noStrip = on;
	if (m_wide) m_wide->textLook = true;
}

bool Backend::StripOn() const { return m_wide && m_wide->middle.Any(); }

void Backend::WideWhole() const
{
	if (!StripOn()) return;
	Backend &b = const_cast<Backend &>(*this);
	Wide &w = *m_wide;
	w.stripWhole = w.textLook = true;
	b.WideText();
	LettersTexture(m_renderer, w.text, w.letters, w.lettersTexture, w.stripEye);
	w.stripWhole = false;
	w.textLook = true;
}

void Backend::WideStrip()
{
	Wide &w = *m_wide;
	w.middle = pb::housing::Middle();
	pb::housing::TextStrip::Text t;
	const bool plants = WidePlant && !(WidePlant >= kPlantStripLate && WidePlant <= kPlantGroundOff);   // (the others are for the ways all other texts go)
	if (m_noStrip || w.stripWhole || plants || m_zoom > 1 || m_movieW || w.loupe || w.apart.on || pb::g_menuUnder.w || w.h.MenuOpen() || pb::housing::ZoomHere() || !pb::housing::TextStrip::InFront(t)) {
		if (w.stripWhole || m_noStrip) return;
		w.strip.Forget();
		w.stripText = nullptr;
		return;
	}
	if (w.stripText != t.text) w.strips = false;
	else if (w.stripAt != t.off) w.strips = true;               // (a box whose text nobody scrolls needs none)
	w.stripText = t.text;
	w.stripAt = t.off;
	if (!w.strips) return;
	pb::cost::Span took(pb::cost::now.strip);
	w.strip.PlantThrough = WidePlant == kPlantStripThrough;
	if (w.strip.Look(t, w.shown, w.stripEye, w.text)) w.middle = w.strip.Now();
	if (!w.middle.Any()) return;
	// its lines' letters: those that are not in the texture yet
	const int width = (int)std::ceil((w.middle.right - w.middle.left) * w.stripEye.kx) + 4, most = std::max(1024, 3 * w.stripEye.h);
	float tw = 0, th = 0;
	if (w.lines && (!SDL_GetTextureSize(w.lines, &tw, &th) || (int)tw < width || (int)th != most)) {
		SDL_DestroyTexture(w.lines);
		w.lines = nullptr;
	}
	if (!w.lines) {
		w.lines = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, width, most);
		if (!w.lines) { w.middle = pb::housing::Middle(); return; }
		SDL_SetTextureBlendMode(w.lines, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(w.lines, SDL_SCALEMODE_NEAREST);
		w.linesOf = 0;
	}
	if (w.linesOf != w.strip.Made()) {
		w.linesOf = w.strip.Made();
		w.linesAt.clear();
		w.linesNext = 0;
	}
	for (const auto &p : w.strip.Puts()) {
		if (std::any_of(w.linesAt.begin(), w.linesAt.end(), [&](const Wide::LineAt &l) { return l.line == p.line; })) continue;
		const pb::housing::Picture &px = w.strip.At(p.line).px;
		if (px.Empty() || px.w > width || px.h > most) { w.middle = pb::housing::Middle(); return; }
		if (w.linesNext + px.h > most) w.linesNext = 0;
		const int y = w.linesNext;
		w.linesAt.erase(std::remove_if(w.linesAt.begin(), w.linesAt.end(), [&](const Wide::LineAt &l) { return l.y < y + px.h && y < l.y + l.h; }), w.linesAt.end());
		const SDL_Rect r{0, y, px.w, px.h};
		if (WidePlant != kPlantStripLate) PutTexture(w.lines, &r, px.px.data(), px.w * 4);
		w.linesAt.push_back(Wide::LineAt{p.line, y, px.h});
		w.linesNext = y + px.h;
	}
}

void Backend::WideStripDraw(bool ground)
{
	Wide &w = *m_wide;
	pb::cost::Span took(pb::cost::now.strip);
	if (!ground) {
		if (WidePlant == kPlantStripNone) return;
		for (const auto &p : w.strip.Puts())
			for (const Wide::LineAt &l : w.linesAt) {
				if (l.line != p.line) continue;
				const int W = w.strip.At(p.line).px.w, off = WidePlant == kPlantStripOff;
				const SDL_FRect from{0, (float)(l.y + p.from), (float)W, (float)(p.to - p.from)}, to{(float)(m_view.x + p.x), (float)(m_view.y + p.y + p.from + off), (float)W, (float)(p.to - p.from)};
				SDL_RenderTexture(m_renderer, w.lines, &from, &to);
				break;
			}
		return;
	}
	w.groundCount++;
	for (const auto &t : w.sharp->Ground()) {
		Wide::GroundTexture *g = nullptr;
		for (Wide::GroundTexture &o : w.grounds) if (o.id == t.id) g = &o;
		if (!g) {
			if (w.grounds.size() >= 8) {                           // (at 1080 rows there are five of them)
				size_t old = 0;
				for (size_t k = 0; k < w.grounds.size(); k++) if (w.grounds[k].used < w.grounds[old].used) old = k;
				SDL_DestroyTexture(w.grounds[old].t);
				w.grounds.erase(w.grounds.begin() + (ptrdiff_t)old);
			}
			Wide::GroundTexture n;
			n.id = t.id;
			n.t = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, t.w, t.h);
			if (!n.t) continue;
			SDL_SetTextureBlendMode(n.t, SDL_BLENDMODE_NONE);
			SDL_SetTextureScaleMode(n.t, SDL_SCALEMODE_NEAREST);
			PutTexture(n.t, nullptr, t.px, t.w * 4);
			w.grounds.push_back(n);
			g = &w.grounds.back();
		}
		g->used = w.groundCount;
		const pb::Rect &r = t.part;
		const SDL_FRect from{(float)(r.left - t.x), (float)(r.top - t.y + (WidePlant == kPlantGroundOff ? 1 : 0)), (float)(r.right - r.left), (float)(r.bottom - r.top)}, to{(float)(m_view.x + r.left), (float)(m_view.y + r.top), from.w, from.h};
		SDL_RenderTexture(m_renderer, g->t, &from, &to);
	}
}

// the frame's texture gets, where a text is drawn anew, what lies under it; the game's own surface keeps its letters
void Backend::WideText()
{
	Wide &w = *m_wide;
	const int W = pb::housing::SharpView::kW, H = pb::housing::SharpView::kH;
	if (!m_texture || m_frameW != W || m_frameH != H || WidePlant == kPlantTextOff) return;
	pb::housing::TextView::Eye eye;
	eye.w = m_view.w;
	eye.h = m_view.h;
	eye.kx = (double)m_view.w / W;
	eye.ky = (double)m_view.h / H;
	if (!(eye == w.stripEye)) w.textLook = true;
	w.stripEye = eye;
	if (w.middle.Any() && w.sharp && w.h.HdOn() && (w.look || w.sharp->Arrived())) w.textLook = true;   // (whether its ground is sharp now)
	if (!w.textLook) return;
	w.textLook = false;
	w.look = true;
	if (eye.w > 0 && eye.h > 0) WideStrip();
	{
		pb::cost::Span took(pb::cost::now.read);
		w.text.Plant = WidePlant >= kPlantTextStays && WidePlant <= kPlantTextTwice ? WidePlant - kPlantTextStays + 1 : 0;
		w.text.Read(w.shown, {pb::g_menuUnder.w ? pb::g_menuUnder.notes : nullptr, pbwin::Screen().Data().notes}, w.middle);
		if (w.middle.Any()) w.strip.Ground(w.text.PlainToFill());
	}
	WideSharpNow();
	// (what lies under the HD pictures of a scrolled text is not sent; two pixels less, for the smooth enlarging of what lies beside it)
	pb::cost::Span took(pb::cost::now.read);
	const pb::housing::Middle under = w.middle.Any() && w.sharp && w.h.HdOn() && !w.sharp->Ground().empty() ? w.sharp->GroundIn().Less(2) : pb::housing::Middle();
	const std::vector<uint16_t> &p = w.text.Plain();
	for (const pb::Rect &z : under.Beside(W, H)) {
		int top = -1, l = z.right, r = z.left;
		for (int y = z.top; y <= z.bottom; y++) {
			int a = z.left, b = z.right;
			if (y < z.bottom) {
				const uint16_t *now = &p[(size_t)y * (size_t)W], *had = &w.inTexture[(size_t)y * (size_t)W];
				if (std::equal(now + a, now + b, had + a)) a = b;
				while (a < b && now[a] == had[a]) a++;
				while (b > a && now[b - 1] == had[b - 1]) b--;
				if (a < b) std::copy(now + a, now + b, &w.inTexture[(size_t)y * (size_t)W + (size_t)a]);
			} else {
				a = b;
			}
			if (a < b) {
				if (top < 0) top = y;
				l = std::min(l, a);
				r = std::max(r, b);
				continue;
			}
			if (top < 0) continue;
			for (int k = top; k < y; k++) std::copy_n(&p[(size_t)k * (size_t)W + (size_t)l], r - l, &w.inTexture[(size_t)k * (size_t)W + (size_t)l]);
			const SDL_Rect q{l, top, r - l, y - top};
			PutTexture(m_texture, &q, &p[(size_t)top * (size_t)W + (size_t)l], W * 2);
			top = -1;
			l = z.right;
			r = z.left;
		}
	}
}

namespace {
// the letters as EYE sees them, in a texture of its size; null: there are none
SDL_Texture *LettersTexture(SDL_Renderer *renderer, pb::housing::TextView &text, pb::housing::TextView::Canvas &c, SDL_Texture *&t, const pb::housing::TextView::Eye &eye, const pb::housing::Middle &middle)
{
	if (text.Now().empty() && c.drawn.empty() && !c.middle.Any()) return nullptr;
	std::vector<pb::Rect> parts;
	text.Paint(c, eye, parts, middle);
	if (c.px.Empty()) return nullptr;
	float tw = 0, th = 0;
	if (t && (!SDL_GetTextureSize(t, &tw, &th) || (int)tw != c.px.w || (int)th != c.px.h)) {
		SDL_DestroyTexture(t);
		t = nullptr;
	}
	if (!t) {
		t = NewTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, c.px.w, c.px.h);
		if (!t) return nullptr;
		SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
		PutTexture(t, nullptr, c.px.px.data(), c.px.w * 4);
	} else {
		for (const pb::Rect &d : parts) {
			const SDL_Rect r{d.left, d.top, d.right - d.left, d.bottom - d.top};
			PutTexture(t, &r, c.px.At(d.left, d.top), c.px.w * 4);
		}
	}
	return text.Now().empty() ? nullptr : t;
}
} // namespace

void Backend::WideLetters(const pb::Rect *part, bool field)
{
	Wide &w = *m_wide;
	if (m_view.w < 1 || m_view.h < 1 || WidePlant == kPlantTextOff) return;
	pb::cost::Span took(pb::cost::now.letters);
	const pb::Viewport &v = !field || WidePlant == kPlantTextZoom ? m_view : m_zoomed;
	pb::housing::TextView::Eye eye;                            // (what is to be seen of the picture, also enlarged: always the output's own pixels)
	eye.w = m_view.w;
	eye.h = m_view.h;
	eye.kx = (double)v.w / m_frameW;
	eye.ky = (double)v.h / m_frameH;
	eye.ox = m_view.x - v.x;
	eye.oy = m_view.y - v.y;
	SDL_Texture *t = field ? LettersTexture(m_renderer, w.text, w.fieldLetters, w.fieldTexture, eye) : LettersTexture(m_renderer, w.text, w.letters, w.lettersTexture, eye, w.middle);
	if (w.middle.Any()) {                                       // (a scrolled text: beside its middle; there its lines)
		if (t)
			for (const pb::Rect &b : w.middle.Beside(m_frameW, m_frameH)) {
				const pb::Rect o = pb::housing::Middle::Out(b, eye.kx, eye.ky, eye.ox, eye.oy, eye.w, eye.h);
				const SDL_FRect from{(float)o.left, (float)o.top, (float)(o.right - o.left), (float)(o.bottom - o.top)}, to{from.x + (float)m_view.x, from.y + (float)m_view.y, from.w, from.h};
				if (from.w > 0 && from.h > 0) SDL_RenderTexture(m_renderer, t, &from, &to);
			}
		WideStripDraw(false);
		return;
	}
	if (!t) return;
	SDL_FRect from{0, 0, (float)eye.w, (float)eye.h};
	if (part) {
		const int x0 = (int)std::floor(part->left * eye.kx - eye.ox), y0 = (int)std::floor(part->top * eye.ky - eye.oy);
		from = SDL_FRect{(float)x0, (float)y0, (float)((int)std::ceil(part->right * eye.kx - eye.ox) - x0), (float)((int)std::ceil(part->bottom * eye.ky - eye.oy) - y0)};
	}
	const SDL_FRect to{(float)m_view.x + from.x, (float)m_view.y + from.y, from.w, from.h};
	SDL_RenderTexture(m_renderer, t, &from, &to);
}

pb::housing::SharpView *Backend::SharpMaker() const { return m_wide ? m_wide->sharp.get() : nullptr; }
const pb::housing::Picture *Backend::SharpNow() const { WideWhole(); return m_wide && m_wide->sharp && m_wide->h.HdOn() && m_wide->layer && m_wide->sharp->Any() ? &m_wide->sharp->Layer() : nullptr; }

bool Backend::WideHdWanted() const { return m_wide->sharp && m_wide->h.HdOn() && m_wide->sharp->Wanted(); }

void Backend::WideHdAhead() { if (m_wide->sharp && m_wide->h.HdOn()) m_wide->sharp->Ahead(); }

void Backend::WideSharpNow()
{
	Wide &w = *m_wide;
	if (!w.sharp || (!w.h.HdOn() && WidePlant != kPlantHdStays) || m_frameW != pb::housing::SharpView::kW || m_frameH != pb::housing::SharpView::kH || m_view.w < 1 || m_view.h < 1) return;
	pb::cost::Span took(pb::cost::now.sharp);
	float tw = 0, th = 0;
	if (w.layer && (!SDL_GetTextureSize(w.layer, &tw, &th) || (int)tw != m_view.w || (int)th != m_view.h)) {
		SDL_DestroyTexture(w.layer);
		w.layer = nullptr;
	}
	if (!w.layer) {
		w.layer = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, m_view.w, m_view.h);
		if (!w.layer) return;
		SDL_SetTextureBlendMode(w.layer, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(w.layer, SDL_SCALEMODE_NEAREST);
		w.sharp->Forget();
		w.look = true;
	}
	if (w.sharp->Arrived()) w.look = true;
	if (!w.look || (WidePlant == kPlantSharpOld && w.sharp->Any())) return;
	pb::ShownPictures there;
	pb::housing::PicturesShown(there);
	std::vector<pb::Rect> parts;
	w.sharp->PlantAll = WidePlant == kPlantSharpAll;
	w.sharp->PlantAside = WidePlant == kPlantSharpAside;
	w.sharp->PlantSeams = WidePlant == kPlantSharpSeams;
	w.sharp->Update(WidePlant == kPlantTextOff ? w.shown : w.text.Plain(), there, m_view.w, m_view.h, parts, w.middle);
	if (!m_aheadStart) { m_aheadStart = true; w.sharp->Ahead(); }   // (SNP4: the main menu, while the title stands)
	for (const pb::Rect &d : parts) {
		const SDL_Rect r{d.left, d.top, d.right - d.left, d.bottom - d.top};
		PutTexture(w.layer, &r, w.sharp->Layer().At(d.left, d.top), m_view.w * 4);
	}
	w.look = false;
}

void Backend::WideSharp(bool field)
{
	Wide &w = *m_wide;
	WideSharpNow();                                            // (it may have changed with nothing new in the frame: a picture has become ready)
	if (!w.sharp || !w.layer || (!w.h.HdOn() && WidePlant != kPlantHdStays) || !w.sharp->Any()) return;
	const pb::Viewport &v = !field || WidePlant == kPlantZoomLayer ? m_view : m_zoomed;
	const SDL_FRect d{(float)v.x, (float)v.y, (float)v.w, (float)v.h};
	SDL_SetTextureScaleMode(w.layer, field ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
	SDL_RenderTexture(m_renderer, w.layer, nullptr, &d);
	if (!field && !w.sharp->Ground().empty()) WideStripDraw(true);
}

void Backend::WideDraw()
{
	Wide &w = *m_wide;
	if (WidePlant == kPlantTextFilm) WideLetters(nullptr);
	for (int i = 0; i < 2; i++) {
		const pb::housing::Picture &p = w.painted[i];
		if (p.Empty()) continue;
		float tw = 0, th = 0;
		if (w.side[i] && (!SDL_GetTextureSize(w.side[i], &tw, &th) || (int)tw != p.w || (int)th != p.h)) {
			SDL_DestroyTexture(w.side[i]);
			w.side[i] = nullptr;
		}
		if (!w.side[i]) {
			w.side[i] = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
			if (!w.side[i]) continue;                             // (too large for this device: the panel stays black, the game goes on)
			SDL_SetTextureBlendMode(w.side[i], SDL_BLENDMODE_NONE);
			SDL_SetTextureScaleMode(w.side[i], SDL_SCALEMODE_NEAREST);
			w.stale[i] = WidePlant != kPlantNoRestore;
		}
		if (w.stale[i]) PutTexture(w.side[i], nullptr, p.px.data(), p.w * 4);
		w.stale[i] = false;
		const Housing::Box b = w.h.Side(!i);
		const SDL_FRect d{(float)b.x, (float)b.y, (float)p.w, (float)p.h};
		SDL_RenderTexture(m_renderer, w.side[i], nullptr, &d);
	}
	WideMark();
	WideArrows();
	if (w.apart.on) WideCarried();                             // (a piece carried over them)
	if (w.loupe) WideLoupe();
	WideMenu();
}

// TCH3: which piece Rotate turns in Overlap while nothing is held: a thin gold frame round its stack, a dark line on its outer side
void Backend::WideMark()
{
	const Wide &w = *m_wide;
	if (!w.mark) return;
	const pb::Viewport &v = LookOf(w.markAt.x, w.markAt.y);
	const double k = (double)v.w / m_frameW;
	auto ring = [&](double out, double in, int r, int g, int b) {
		auto at = [&](double v) { return (int)std::floor(v * k + .5); };
		const int x0 = at(w.markAt.x - out), y0 = at(w.markAt.y - out), x1 = at(w.markAt.x + w.markAt.w + out), y1 = at(w.markAt.y + w.markAt.h + out), t = std::max(1, at(out - in));
		SDL_SetRenderDrawColor(m_renderer, (Uint8)r, (Uint8)g, (Uint8)b, 255);
		const SDL_Rect bars[4] = {{x0, y0, x1 - x0, t}, {x0, y1 - t, x1 - x0, t}, {x0, y0 + t, t, y1 - y0 - 2 * t}, {x1 - t, y0 + t, t, y1 - y0 - 2 * t}};
		for (const SDL_Rect &q : bars) {
			const SDL_FRect d{(float)(v.x + q.x), (float)(v.y + q.y), (float)q.w, (float)q.h};
			SDL_RenderFillRect(m_renderer, &d);
		}
	};
	ring(5, 4, 60, 24, 8);
	ring(4, 2, 240, 190, 110);
}

void Backend::WideMenu()
{
	Wide &w = *m_wide;
	const pb::housing::Picture &p = w.menuPainted;
	if (!w.menuOpen || p.Empty()) return;
	float tw = 0, th = 0;
	if (w.menu && (!SDL_GetTextureSize(w.menu, &tw, &th) || (int)tw != p.w || (int)th != p.h)) {
		SDL_DestroyTexture(w.menu);
		w.menu = nullptr;
	}
	if (!w.menu) {
		w.menu = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
		if (!w.menu) return;
		SDL_SetTextureBlendMode(w.menu, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(w.menu, SDL_SCALEMODE_NEAREST);
		w.menuStale = true;
	}
	if (w.menuStale) PutTexture(w.menu, nullptr, p.px.data(), p.w * 4);
	w.menuStale = false;
	const Housing::Box b = w.h.MenuPlace();
	const SDL_FRect d{(float)b.x, (float)b.y, (float)p.w, (float)p.h};
	SDL_RenderTexture(m_renderer, w.menu, nullptr, &d);
}

uint16_t Backend::WidePixel(const pb::Surface &screen, int x, int y) const
{
	const pb::MenuUnder &u = pb::g_menuUnder;
	if (WidePlant != kPlantSmallMenu && x >= u.left && y >= u.top && x < u.left + u.w && y < u.top + u.h) return u.px[(size_t)(y - u.top) * (size_t)u.w + (size_t)(x - u.left)];
	return (uint16_t)(screen.RawPixel((uint32_t)x, y) & 0x7fff);
}

// the game's small drop-down is open (it takes the choice) but not to be seen: what was there before stands in its place
void Backend::WideHideMenu()
{
	const pb::MenuUnder &u = pb::g_menuUnder;
	if (!m_texture || !u.w || WidePlant == kPlantSmallMenu || u.left + u.w > m_frameW || u.top + u.h > m_frameH) return;
	const SDL_Rect r{u.left, u.top, u.w, u.h};
	PutTexture(m_texture, &r, u.px.data(), u.w * 2);
	WideShown(r, u.px.data(), u.w);
	m_wide->covers.clear();                                    // (laid over it again)
}

void Backend::WideArrows()
{
	Wide &w = *m_wide;
	const double k = (double)m_view.w / m_frameW;
	for (const pb::housing::Arrow &a : w.arrows) {
		const pb::Viewport &v = LookOf(a.x, a.y);
		const bool field = &v == &m_zoomed;
		const double kz = (double)v.w / m_frameW;
		const float z = field ? (float)m_zoom : 1.f;
		const int W = (int)(a.w * k + .5), H = (int)(a.h * k + .5);
		Wide::ArrowTexture *t = nullptr;
		for (Wide::ArrowTexture &q : w.arrowTextures) if (q.key == a.key && q.state == a.state && q.w == W && q.h == H) t = &q;
		if (!t) {
			if (w.arrowTextures.size() > 40) {                    // (a window drawn larger and smaller)
				for (Wide::ArrowTexture &q : w.arrowTextures) if (q.t) SDL_DestroyTexture(q.t);
				w.arrowTextures.clear();
			}
			const pb::housing::Picture p = w.h.Pictures().Face(a.key, a.state, W, H, false, false);
			SDL_Texture *n = p.Empty() ? nullptr : NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.w, p.h);
			if (n) {
				PutTexture(n, nullptr, p.px.data(), p.w * 4);
				SDL_SetTextureBlendMode(n, SDL_BLENDMODE_BLEND);
				SDL_SetTextureScaleMode(n, SDL_SCALEMODE_NEAREST);
			}
			w.arrowTextures.push_back(Wide::ArrowTexture{a.key, a.state, W, H, n});
			t = &w.arrowTextures.back();
		}
		float tw = 0, th = 0;
		if (!t->t || !SDL_GetTextureSize(t->t, &tw, &th)) continue;   // (the small one stays to be seen)
		SDL_SetTextureScaleMode(t->t, field ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
		const SDL_FRect d{(float)std::floor(v.x + a.x * kz - tw * z / 2 + .5), (float)std::floor(v.y + a.y * kz - th * z / 2 + .5), tw * z, th * z};
		if (field) WideClip(true);
		SDL_RenderTexture(m_renderer, t->t, nullptr, &d);
		if (field) WideClip(false);
	}
}

void Backend::WideAim(int *x, int *y, bool press) const
{
	if (!m_wide || WidePlant == kPlantArrowMiss || (!press && pb::housing::PieceInHand())) return;
	for (const pb::housing::Arrow &a : m_wide->arrows)
		if (a.Has(*x, *y)) { *x = a.toX; *y = a.toY; return; }
}

// ---- ZON1 (pb/touch_zones.h): a finger that lands beside everything counts for what is near it
bool Backend::WideZone(double px, double py, int64_t finger)
{
	Wide &w = *m_wide;
	w.zone.on = false;
	if (m_view.w < 1 || m_view.h < 1 || &LookAt(px, py) == &m_zoomed) return false;   // (PAN1: what is enlarged is large enough)
	const double x = (px - m_view.x) * m_frameW / m_view.w, y = (py - m_view.y) * m_frameH / m_view.h;
	pb::zones::Thing t;
	if (!pb::zones::Pick(w.h.Covers(), x, y, t, w.zoneTo) || &LookOf((int)w.zoneTo.x, (int)w.zoneTo.y) == &m_zoomed) return false;
	w.zone = pb::zones::Hold{true, finger, t, (int)(w.zoneTo.x - (int)std::floor(x)), (int)(w.zoneTo.y - (int)std::floor(y))};
	return true;
}
bool Backend::WideZoned(double wx, double wy, int64_t finger, bool down, int *fx, int *fy)
{
	Wide &w = *m_wide;
	if (!w.zone.on || w.zone.finger != finger || m_view.w < 1 || m_view.h < 1) return false;
	if (down) {
		*fx = (int)w.zoneTo.x;
		*fy = (int)w.zoneTo.y;
		return true;
	}
	const double px = m_winW > 0 ? wx * m_pixW / m_winW : wx, py = m_winH > 0 ? wy * m_pixH / m_winH : wy;
	w.zone.Follow(w.h.Covers(), (px - m_view.x) * m_frameW / m_view.w, (py - m_view.y) * m_frameH / m_view.h, *fx, *fy);
	return true;
}

// the window lost the pointer (another program in front, the background): nothing is pressed any more. Presses that began on the housing stay its own
void Backend::WideLetGo()
{
	Wide &w = *m_wide;
	w.h.PointerCancel();
	w.swipe.Stop();
	if (m_touch.Active()) LetFingerGo();
	w.press = false;
	w.fingerOn = false;
	w.game = 0;
	w.pinch.on = false;
}

// (TCH3) the finger in the picture is no longer the game's, though it may still lie there: from then on it is one of those that do not count
void Backend::LetFingerGo()
{
	const int64_t id = m_touch.Finger();
	double x = 0, y = 0;
	pb::FrameToWindow(m_view, m_frameW, m_frameH, m_touch.DownX(), m_touch.DownY(), &x, &y);
	m_touch.Cancel(id, NowMs());
	m_wide->swipe.Stop();
	Forget(id);
	m_wide->keptFingers.push_back(Wide::Kept{id, x, y});
}
void Backend::Forget(int64_t id)
{
	auto &v = m_wide->keptFingers;
	v.erase(std::remove_if(v.begin(), v.end(), [&](const Wide::Kept &k) { return k.id == id; }), v.end());
}

// a paused puzzle hears no release: a strip carried when the app left would go on hanging on the pointer. So the release comes again once it plays on (TCH3:
// not at the moment of the return: the puzzle may still stand then)
void Backend::WideReturn()
{
	if (!m_wide || !m_wide->unheard || !pbwin::AppActive() || pbwin::InputPending() || !pb::housing::Listens() || m_touch.Active() || m_wide->game) return;
	m_wide->unheard = false;
	pbwin::InputMouseButton(0, false, m_wide->unheardX, m_wide->unheardY, pbwin::Source::Touch);
	if (!pb::housing::PieceInHand()) pbwin::InputNeutralMove(-1, -1);
}

// ---- TCH3: two fingers enlarge the picture, one to three times, round the point between them, and move it
void Backend::WideZoom(double zoom, double x, double y, double outX, double outY)
{
	Wide &w = *m_wide;
	zoom = std::min(3.0, zoom);
	if (zoom < 1.02) zoom = 1;
	if (zoom == 1 && m_zoom == 1) return;
	if (zoom > 1 && !pb::housing::FieldOf(w.field)) return;
	if (WidePlant == kPlantFieldAll) w.field.left = w.field.top = 0, w.field.right = m_frameW, w.field.bottom = m_frameH;
	m_zoom = zoom;
	w.zoomDraw = true;
	w.zoomIn = pb::housing::ZoomHere();
	if (m_texture) WideCarry(pbwin::Screen());
	if (zoom == 1) return;
	const SDL_Rect f = FieldSeen();
	pb::Viewport &v = m_zoomed;
	v.w = (int)std::floor(m_view.w * zoom + .5);
	v.h = (int)std::floor(m_view.h * zoom + .5);
	// (never beyond the field's edges)
	const double kx = (double)v.w / m_frameW, ky = (double)v.h / m_frameH;
	if (WidePlant == kPlantSlideFar) {
		v.x = (int)std::floor(outX - x * kx + .5);
		v.y = (int)std::floor(outY - y * ky + .5);
		v.integer = false;
		return;
	}
	v.x = std::min((int)std::floor(f.x - w.field.left * kx), std::max((int)std::ceil(f.x + f.w - w.field.right * kx), (int)std::floor(outX - x * kx + .5)));
	v.y = std::min((int)std::floor(f.y - w.field.top * ky), std::max((int)std::ceil(f.y + f.h - w.field.bottom * ky), (int)std::floor(outY - y * ky + .5)));
	v.integer = false;
}

// ---- PAN1 (docs/PORT_WIDE.md): only the puzzle's field is enlarged
SDL_Rect Backend::FieldSeen() const
{
	if (!m_wide || m_frameW < 1 || m_frameH < 1) return SDL_Rect{m_view.x, m_view.y, m_view.w, m_view.h};
	const pb::housing::Field &f = m_wide->field;
	auto x = [&](int v) { return m_view.x + (int)std::floor((double)v * m_view.w / m_frameW + .5); };
	auto y = [&](int v) { return m_view.y + (int)std::floor((double)v * m_view.h / m_frameH + .5); };
	return SDL_Rect{x(f.left), y(f.top), x(f.right) - x(f.left), y(f.bottom) - y(f.top)};
}

const pb::Viewport &Backend::LookAt(double px, double py) const
{
	if (m_zoom <= 1 || WidePlant == kPlantZoomMiss) return m_view;
	const SDL_Rect f = FieldSeen();
	return WidePlant == kPlantFieldPress || (px >= f.x && py >= f.y && px < f.x + f.w && py < f.y + f.h) ? m_zoomed : m_view;
}

const pb::Viewport &Backend::LookOf(int x, int y) const { return m_zoom > 1 && m_wide->field.Has(x, y) ? m_zoomed : m_view; }
bool Backend::CarriedApart() const { return m_wide && m_wide->apart.on; }

void Backend::SeenAt(int *x, int *y, bool carried) const
{
	if (m_zoom <= 1 || *x < 0 || *y < 0) return;
	const pb::housing::Field &f = m_wide->field;
	if (carried) {                                             // (beside the puzzle the piece stays at its edge, at the place that is seen there)
		*x = std::min(std::max(*x, f.winLeft), f.winRight - 1);
		*y = std::min(std::max(*y, f.winTop), f.winBottom - 1);
	}
	const double px = m_view.x + (*x + .5) * m_view.w / m_frameW, py = m_view.y + (*y + .5) * m_view.h / m_frameH;
	pb::WindowToFrame(LookAt(px, py), m_frameW, m_frameH, px, py, x, y, true);
}

void Backend::UnseenAt(int *x, int *y) const
{
	const pb::Viewport &v = LookOf(*x, *y);
	if (&v != &m_zoomed) return;
	*x = (int)std::floor((v.x + (*x + .5) * v.w / m_frameW - m_view.x) * m_frameW / m_view.w);
	*y = (int)std::floor((v.y + (*y + .5) * v.h / m_frameH - m_view.y) * m_frameH / m_view.h);
}

void Backend::SeenSink::Move(int x, int y)
{
	m_b.SeenAt(&x, &y, pb::housing::PieceInHand() || pb::housing::DragLift() > 0);
	pb::PbwinPointerSink().Move(x, y);
}
void Backend::SeenSink::Button(int button, bool down, int x, int y)
{
	if (m_b.m_zoom > 1) {
		const pb::housing::Field &f = m_b.m_wide->field;
		if (down) m_b.m_wide->pressIn = x >= f.winLeft && y >= f.winTop && x < f.winRight && y < f.winBottom;
		m_b.SeenAt(&x, &y, !down && m_b.m_wide->pressIn && (pb::housing::PieceInHand() || pb::housing::DragLift() > 0));
	}
	pb::PbwinPointerSink().Button(button, down, x, y);
}

// The piece on the pointer is out of the frame's texture while something is enlarged, so that it can be drawn whole across the field's edge, of the size
// the field has as soon as the pointer is over it. What the game shows over it (a tip of the lesson) stays where it is. A picture that is not yet that of
// the game's state (it paints a moment later): as it was
void Backend::WideCarry(const pb::Surface &screen)
{
	Wide &w = *m_wide;
	Wide::Apart &a = w.apart;
	auto put = [&](const pb::housing::Carried &c, const std::vector<uint16_t> *px) {
		std::vector<uint16_t> own;
		if (!px) {
			for (int y = 0; y < c.h; y++)
				for (int x = 0; x < c.w; x++) own.push_back(WidePixel(screen, c.x + x, c.y + y));
			px = &own;
		}
		const SDL_Rect r{c.x, c.y, c.w, c.h};
		PutTexture(m_texture, &r, px->data(), c.w * 2);
		WideShown(r, px->data(), c.w);
	};
	const bool was = a.on;
	if (was) put(a.c, nullptr);
	pb::housing::Carried c;
	if (m_zoom > 1 && WidePlant != kPlantCarryCut && m_texture && screen.Depth() == 16 && pb::housing::CarriedNow(c) && c.x + c.w <= screen.Width() && c.y + c.h <= screen.Height()) {
		long there = 0, all = 0;
		std::vector<uint16_t> cut = c.piece, under = c.under;
		for (size_t i = 0; i < cut.size(); i++) {
			const uint16_t seen = WidePixel(screen, c.x + (int)i % c.w, c.y + (int)i / c.w), want = cut[i] & 0x8000 ? under[i] : cut[i];
			all += !(cut[i] & 0x8000);
			there += !(cut[i] & 0x8000) && seen == want;
			if (seen != want) cut[i] = 0x8000, under[i] = seen;
		}
		if (all && there * 2 > all) {
			c.piece = std::move(cut);
			c.under = std::move(under);
			a.c = std::move(c);
			a.on = true;
			if (a.t) SDL_DestroyTexture(a.t);
			a.t = NewTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, a.c.w, a.c.h);
			std::vector<uint8_t> px;
			for (size_t i = 0; i < a.c.piece.size(); i++) {
				const uint16_t p = a.c.piece[i] & 0x8000 ? a.c.under[i] : a.c.piece[i];
				for (int s : {10, 5, 0}) { const int v = p >> s & 31; px.push_back((uint8_t)(v << 3 | v >> 2)); }
				px.push_back(a.c.piece[i] & 0x8000 ? 0 : 255);
			}
			if (a.t) {
				PutTexture(a.t, nullptr, px.data(), a.c.w * 4);
				SDL_SetTextureBlendMode(a.t, SDL_BLENDMODE_BLEND);
			}
		} else if (!all) a.on = false;
	} else {
		a.on = false;
	}
	if (a.on) put(a.c, &a.c.under);
	if (was || a.on) {                                         // (the large arrows of the column: the small ones came back with it)
		if (was) WideSeeArrows(screen);
		if (a.on) {
			std::vector<uint16_t> px = a.c.under;
			for (const pb::housing::Arrow &r : w.arrows)
				for (size_t i = 0; i < r.bare.size(); i++) {
					const int x = r.bareX + (int)i % r.bareW - a.c.x, y = r.bareY + (int)i / r.bareW - a.c.y;
					if (!(r.bare[i] & 0x8000) && x >= 0 && y >= 0 && x < a.c.w && y < a.c.h) px[(size_t)y * (size_t)a.c.w + (size_t)x] = r.bare[i];
				}
			put(a.c, &px);
		}
	}
}

void Backend::WideSlide(double px, double py, bool lands)
{
	Wide &w = *m_wide;
	const pb::Viewport &v = CurrentViewport();
	if (lands) {
		if (m_zoom <= 1 || &LookAt(px, py) != &m_zoomed || !pb::housing::ZoomHere()) return;
		int x = 0, y = 0;
		pb::WindowToFrame(v, m_frameW, m_frameH, px, py, &x, &y, true);
		if (!pb::housing::NothingToTake(x, y, w.h.Magnifies() && !(m_opt.viewer && m_zoom > 1) && WidePlant != kPlantLoupeHere) && WidePlant != kPlantSlidePiece) return;
		pb::TouchConfig c = WideTouch();
		c.slide = true;
		m_touch.SetConfig(c);
		w.slideX = (px - v.x) * m_frameW / v.w;
		w.slideY = (py - v.y) * m_frameH / v.h;
		if (WidePlant == kPlantSlidePress) {
			pb::PbwinPointerSink().Move(x, y);
			pb::PbwinPointerSink().Button(0, true, x, y);
			pb::PbwinPointerSink().Button(0, false, x, y);
		}
		return;
	}
	WideZoom(m_zoom, w.slideX, w.slideY, px, py);
}

// ---- LST1 (pb/list_swipe.h). FX, FY: the finger in the frame
bool Backend::SwipesNow() const { return m_wide && m_wide->swipe.Runs(); }

bool Backend::WideSwipe(const SDL_Event &e, int fx, int fy)
{
	Wide &w = *m_wide;
	const int64_t id = (int64_t)e.tfinger.fingerID;
	const uint64_t now = NowMs();
	if (m_view.w < 1 || m_view.h < 1) return false;
	const double x = ((double)e.tfinger.x * m_pixW - m_view.x) * m_frameW / m_view.w;
	const double y = (WidePlant == kPlantSwipeSideways && e.type != SDL_EVENT_FINGER_DOWN ? x - w.swipeFrom : 0) + ((double)e.tfinger.y * m_pixH - m_view.y) * m_frameH / m_view.h;
	if (e.type == SDL_EVENT_FINGER_DOWN) {
		const bool zone = w.zone.on && w.zone.finger == id;
		w.swipe.plant = WidePlant >= kPlantSwipeBack && WidePlant <= kPlantSwipeNoCatch ? WidePlant - kPlantSwipeBack + 1 : 0;
		if (m_touch.Active() || !w.swipe.Land(w.h.Covers(), x, y, zone ? &w.zone.t : nullptr, now)) return false;
		w.swipeFinger = id;
		w.swipeAt = y;
		w.swipeFrom = x;
		w.swipeX = zone ? (int)w.zoneTo.x - fx : 0;
		w.swipeY = zone ? (int)w.zoneTo.y - fy : 0;
		w.arrowPress = false;
		pb::TouchConfig c = WideTouch();
		c.slide = true;
		c.slop = pb::ListSwipe::kStart;
		c.aside = pb::ListSwipe::kAside;
		m_touch.SetConfig(c);
		m_touch.Down(id, fx + w.swipeX, fy + w.swipeY, now);
		if (WidePlant == kPlantSwipePress) {
			m_seen.Move(fx + w.swipeX, fy + w.swipeY);
			m_seen.Button(0, true, fx + w.swipeX, fy + w.swipeY);
			m_seen.Button(0, false, fx + w.swipeX, fy + w.swipeY);
		}
		return true;
	}
	if (!w.swipe.Held() || w.swipeFinger != id || !m_touch.Active() || m_touch.Finger() != id) return false;
	if (e.type == SDL_EVENT_FINGER_CANCELED) {
		w.swipe.Stop();
		m_touch.Cancel(id, now);
		return true;
	}
	const bool up = e.type == SDL_EVENT_FINGER_UP;
	m_touch.Move(id, fx + w.swipeX, fy + w.swipeY, now);
	const bool moved = m_touch.Sliding();
	// (its last place once more with the lift is no movement: a finger that rested before it throws nothing)
	if (!up || std::fabs(y - w.swipeAt) > .5) w.swipe.Move(y, now);
	w.swipeAt = y;
	if (!up) return true;
	const bool none = !moved && (w.swipe.Caught() || WidePlant == kPlantSwipeNoTap);   // (a touch that stopped it does no more)
	if (moved) w.swipe.Lift(now);
	else w.swipe.Stop();
	if (none) m_touch.Cancel(id, now);
	else m_touch.Up(id, fx + w.swipeX, fy + w.swipeY, now);
	if (moved && WidePlant == kPlantSwipePicks) {
		m_seen.Move(fx, fy);
		m_seen.Button(0, true, fx, fy);
		m_seen.Button(0, false, fx, fy);
	}
	return true;
}

void Backend::WideCarried()
{
	const Wide::Apart &a = m_wide->apart;
	if (!a.on || !a.t) return;
	const pb::Viewport &v = WidePlant == kPlantCarrySmall ? m_view : LookOf(a.c.atX, a.c.atY);
	const double kx = (double)v.w / m_frameW, ky = (double)v.h / m_frameH;
	const SDL_FRect d{(float)(v.x + a.c.x * kx), (float)(v.y + a.c.y * ky), (float)(a.c.w * kx), (float)(a.c.h * ky)};
	const SDL_Rect r{m_view.x, m_view.y, m_view.w, m_view.h};
	SDL_SetRenderClipRect(m_renderer, &r);
	SDL_SetTextureScaleMode(a.t, &v == &m_view && m_view.integer ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
	SDL_RenderTexture(m_renderer, a.t, nullptr, &d);
	SDL_SetRenderClipRect(m_renderer, nullptr);
}

void Backend::WideClip(bool on)
{
	const SDL_Rect r = FieldSeen();
	SDL_SetRenderClipRect(m_renderer, on && m_zoom > 1 && WidePlant != kPlantZoomSpill ? &r : nullptr);
}

bool Backend::WidePointer(const SDL_Event &e)
{
	Wide &w = *m_wide;
	Housing &h = w.h;
	const Housing::Box f = h.Frame();
	double px = 0, py = 0;
	int cx = 0, cy = 0;
	auto at = [&](double wx, double wy) {
		px = m_winW > 0 ? wx * m_pixW / m_winW : wx;
		py = m_winH > 0 ? wy * m_pixH / m_winH : wy;
	};
	// while the menu's box is open every place is the housing's;
	const bool menu = h.MenuOpen() && WidePlant != kPlantMenuThrough;
	// beside the game's picture (panel or bar); on a small button that is not to be seen
	auto beside = [&] { return menu || px < f.x || py < f.y || px >= f.x + f.w || py >= f.y + f.h; };
	auto covered = [&] {
		if (beside() || !pb::WindowToFrame(WidePlant == kPlantZoomCovers ? CurrentViewport() : LookAt(px, py), m_frameW, m_frameH, px, py, &cx, &cy, true) || WidePlant == kPlantCoverHits) return false;
		for (const Cover &c : h.Covers())
			if (!c.caption && c.Has(cx, cy) && !pb::housing::BoxOver(cx, cy)) return true;
		return false;
	};
	// (PAN1) the point two fingers or the wheel enlarge the field round
	auto round = [&](double &x, double &y, double &fx, double &fy) {
		pb::housing::Field fd;
		if (m_zoom <= 1 && pb::housing::FieldOf(fd)) w.field = fd;
		const SDL_Rect r = FieldSeen();
		const pb::Viewport &v = CurrentViewport();
		x = std::min(std::max(x, (double)r.x), r.x + r.w - 1.0);
		y = std::min(std::max(y, (double)r.y), r.y + r.h - 1.0);
		fx = (x - v.x) * m_frameW / v.w;
		fy = (y - v.y) * m_frameH / v.h;
	};
	const bool movie = pb::housing::MoviePlaying() && WidePlant != kPlantMovie;   // a click anywhere ends it, as in the original
	auto over = [&](bool on) {
		if (w.over == on) return;
		w.over = on;
		CursorChanged(m_cursorId, m_cursorVisible);
	};
	// the game's pointer leaves everything (no button stays lit), but not while a piece of Overlap hangs on it or the housing's own click is under way
	auto away = [&] {
		if (!pb::housing::PieceInHand() && !h.Pending()) pbwin::InputNeutralMove(-1, -1);
	};
	switch (e.type) {
	case SDL_EVENT_MOUSE_MOTION: {
		if (e.motion.which == SDL_TOUCH_MOUSEID) return false;
		at(e.motion.x, e.motion.y);
		m_touch.Parked();                                         // (a mouse has a place of its own)
		if (w.press) {
			h.PointerMove(px, py);
			WideShow(true);
			return true;
		}
		if (movie) { over(false); return false; }
		const bool on = covered();
		if (w.game) return on;                                    // the game holds a button: it gets every move, clamped, but none on a covered place
		h.Hover(px, py);
		if (WidePlant == kPlantHoverHits ? !beside() : !beside() && !on) {
			const bool was = w.over;
			w.leave = w.parked = false;
			over(false);
			if (was) WideShow(true);
			return false;
		}
		if (!w.over) away();
		over(true);
		WideShow(true);
		return true;
	}
	case SDL_EVENT_MOUSE_BUTTON_DOWN: {
		if (e.button.which == SDL_TOUCH_MOUSEID) return false;
		const unsigned bit = 1u << (e.button.button & 31);
		const bool left = e.button.button == SDL_BUTTON_LEFT;
		at(e.button.x, e.button.y);
		if (!w.swipe.Held()) w.swipe.Stop();                     // (LST1: a press ends the run-on)
		w.kept &= ~bit;
		if (movie || w.game || (!beside() && !covered())) { w.game |= bit; return false; }
		w.kept |= bit;
		if (left && beside() && !w.press && !w.fingerOn && h.PointerDown(px, py)) {
			w.press = true;
			WideShow(true);
		}
		return true;
	}
	case SDL_EVENT_MOUSE_BUTTON_UP: {
		if (e.button.which == SDL_TOUCH_MOUSEID) return false;
		const unsigned bit = 1u << (e.button.button & 31);
		w.game &= ~bit;
		if (!(w.kept & bit)) return false;
		w.kept &= ~bit;
		at(e.button.x, e.button.y);
		if (w.press && e.button.button == SDL_BUTTON_LEFT) {
			w.press = false;
			h.PointerUp(px, py);
			h.Hover(px, py);
			WideShow(true);
		}
		return true;
	}
	case SDL_EVENT_MOUSE_WHEEL:
		if (e.wheel.which == SDL_TOUCH_MOUSEID) return false;
		at(e.wheel.mouse_x, e.wheel.mouse_y);
		if (SDL_GetModState() & SDL_KMOD_CTRL && pb::housing::ZoomHere()) {   // (TCH3) Ctrl and the wheel: what two fingers do, round the pointer
			const double turn = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
			if (!w.game && !w.press && !m_touch.Active() && !beside() && m_view.w > 0 && m_view.h > 0) {
				double x = 0, y = 0;
				round(px, py, x, y);
				WideZoom(m_zoom * std::pow(1.2, turn), x, y, px, py);
			}
			return true;
		}
		return !movie && !w.game && (beside() || covered());
	case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: {
		const int64_t id = (int64_t)e.tfinger.fingerID;
		at((double)e.tfinger.x * m_winW, (double)e.tfinger.y * m_winH);
		auto last = std::find_if(w.fingers.begin(), w.fingers.end(), [&](const Wide::Kept &k) { return k.id == id; });
		const bool gone = e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED;
		if (last != w.fingers.end()) w.fingers.erase(last);
		if (!gone) w.fingers.push_back(Wide::Kept{id, px, py});
		if (Wide::Pinch &q = w.pinch; q.on) {
			const bool one = id == q.a || id == q.b;
			if (one && e.type == SDL_EVENT_FINGER_MOTION) {
				(id == q.a ? q.ax : q.bx) = px;
				(id == q.a ? q.ay : q.by) = py;
				const double apart = std::max(1.0, std::hypot(q.ax - q.bx, q.ay - q.by)), mx = (q.ax + q.bx) / 2, my = (q.ay + q.by) / 2;
				for (const Wide::Kept &k : w.keptFingers)
					if (k.id == id && std::max(std::fabs(px - k.x), std::fabs(py - k.y)) > 8 * h.Scale()) q.moved = true;
				if (q.moved) WideZoom(q.zoom * apart / q.apart, q.x, q.y, mx, my);
				return true;
			}
			if (one) {                                              // (a new landing with a number that is still here: its lift was never told)
				q.on = false;
				if (e.type == SDL_EVENT_FINGER_UP && !q.moved && NowMs() - q.ms < 350) WideZoom(1, 0, 0, 0, 0);   // a tap of two fingers
			}
		}
		if (e.type == SDL_EVENT_FINGER_DOWN) {
			m_touch.Hurry(NowMs());
			// a finger of the same number whose lift was never told (Android gives the numbers again and again)
			Forget(id);
			if (w.fingerOn && w.finger == id) { h.PointerCancel(); w.fingerOn = false; }
			if (m_touch.Active() && m_touch.Finger() == id) m_touch.Cancel(id, NowMs());
			if (!m_touch.Active()) w.swipe.Catch();                 // (LST1)
			if (WidePlant == kPlantTwoFingers && m_touch.Active()) m_touch.Cancel(m_touch.Finger(), NowMs());
			// one finger at a time, on the housing and in the picture together; a hand that rests on the bare wood does not count
			// (ZON1: also where a finger counts for something small in it)
			const bool inside = !beside() && !covered(), wood = !movie && !inside && beside() && (menu || h.HitTest(px, py, true) != pb::housing::Cmd::None);
			const bool zone = !movie && !menu && (!wood || h.Now().box) && WideZone(px, py, id);   // (behind a box the buttons on the wood do nothing)
			const bool picture = movie || inside || zone, button = !picture && wood;
			const uint64_t now = NowMs();
			// (TCH3) one finger carries a piece: a second one on Rotate, Rotate Back or Flip turns it at once, and the first goes on carrying
			const bool carries = m_touch.Active() && pb::housing::DragLift() > 0;
			if (carries && button && WidePlant != kPlantNoTurn && h.PressTurn(px, py)) {
				w.keptFingers.push_back(Wide::Kept{id, px, py});
				WideShow(true);
				return true;
			}
			// (TCH3) a second finger in the picture before the first one has pressed anything: the two enlarge it. Not when the first one is a hand that rests there
			double dx = 0, dy = 0;
			pb::FrameToWindow(m_view, m_frameW, m_frameH, m_touch.DownX(), m_touch.DownY(), &dx, &dy);
			const bool edge = std::min(std::min(dx - f.x, f.x + f.w - 1 - dx), std::min(dy - f.y, f.y + f.h - 1 - dy)) < kEdge * h.Scale();   // (it landed near the picture's edge)
			const int64_t first = m_touch.Finger();
			const auto one = std::find_if(w.fingers.begin(), w.fingers.end(), [&](const Wide::Kept &k) { return k.id == first; });
			if (m_touch.Unpressed() && first != id && one != w.fingers.end() && !beside() && !w.fingerOn && !w.press && !w.game && pb::housing::ZoomHere() && !(edge && m_touch.Resting(NowMs())) &&
			    WidePlant != kPlantPinchPress) {
				Wide::Pinch &q = w.pinch;
				q = Wide::Pinch{true, false, first, id, one->x, one->y, px, py, 1, m_zoom, 0, 0, NowMs()};
				q.apart = std::max(1.0, std::hypot(q.ax - q.bx, q.ay - q.by));
				double mx = (q.ax + q.bx) / 2, my = (q.ay + q.by) / 2;
				round(mx, my, q.x, q.y);
				m_touch.Cancel(first, NowMs());                         // (it has pressed nothing: nothing is let go)
				Forget(first);
				w.keptFingers.push_back(Wide::Kept{first, q.ax, q.ay, false, true});
				w.keptFingers.push_back(Wide::Kept{id, px, py, false, true});
				WideShow(true);
				return true;
			}
			// (TCH3) the hand that holds the phone: a finger that rests on a large button gives way to one in the picture (at once) or on another button; one
			// that rests at the picture's edge, or only looks, gives way to both. What it rests on is not pressed
			if (w.fingerOn && (picture || (button && now - w.fingerMs >= pb::TouchMapper::kRestMs)) && WidePlant != kPlantThumb) {
				h.PointerCancel();
				w.fingerOn = false;
				WideShow(true);
			}
			if ((picture || button) && m_touch.Active() && !carries && (m_touch.Looking() || (m_touch.Resting(now) && edge)) && WidePlant != kPlantPalm) LetFingerGo();
			// (LST1) a second finger ends the swipe, and neither does anything more
			if ((picture || button) && w.swipe.Held() && m_touch.Active() && m_touch.Finger() == w.swipeFinger && WidePlant != kPlantSwipeTwo) {
				LetFingerGo();
				w.keptFingers.push_back(Wide::Kept{id, px, py});
				return true;
			}
			const bool busy = w.pinch.on || m_touch.Active() || w.fingerOn || w.press || w.game;
			if (!busy && picture) {
				m_touch.SetConfig(WideTouch());
				return false;
			}
			w.keptFingers.push_back(Wide::Kept{id, px, py, false, w.pinch.on});
			if (!busy && button && h.PointerDown(px, py, true)) {
				w.fingerOn = true;
				w.finger = id;
				w.fingerMs = now;
				WideShow(true);
			}
			return true;
		}
		auto it = std::find_if(w.keptFingers.begin(), w.keptFingers.end(), [&](const Wide::Kept &k) { return k.id == id; });
		if (it == w.keptFingers.end()) {
			if (e.type == SDL_EVENT_FINGER_UP && m_touch.Active() && m_touch.Finger() == id) {
				if (m_touch.Aiming() && (beside() || (covered() && WidePlant != kPlantHidden))) {   // pointed at nothing, or where a small button of the game is not to be seen: no click
					m_touch.Cancel(id, NowMs());
					return true;
				}
				if (WidePlant == kPlantSlideClicks && m_touch.Sliding()) {
					m_touch.Cancel(id, NowMs());
					int x = 0, y = 0;
					pb::WindowToFrame(LookAt(px, py), m_frameW, m_frameH, px, py, &x, &y, true);
					pb::PbwinPointerSink().Move(x, y);
					pb::PbwinPointerSink().Button(0, true, x, y);
					pb::PbwinPointerSink().Button(0, false, x, y);
					return true;
				}
				if (WidePlant == kPlantDropLow) m_touch.SetConfig([this] { pb::TouchConfig c = WideTouch(); c.lift = nullptr; return c; }());
			}
			return false;
		}
		const bool own = w.fingerOn && w.finger == id;
		if (e.type == SDL_EVENT_FINGER_MOTION) {
			// (TCH3) the magnifier is on and nothing else is in the picture: a finger that landed elsewhere, or that did not count, comes in: it looks
			if (std::max(std::fabs(px - it->x), std::fabs(py - it->y)) > 8 * h.Scale()) it->moved = true;
			if (it->moved && !it->never && h.Magnifies() && !beside()) m_touch.Hurry(NowMs());   // (it comes in as soon as the one before it is gone)
			if ((!it->never || WidePlant == kPlantPinchAims) && !w.pinch.on && h.Magnifies() && !movie && !m_touch.Active() && !w.press && !w.game && !beside() && !covered() && WidePlant != kPlantNoEnter && !(w.fingerOn && WidePlant == kPlantThumb) &&
			    it->moved) {
				if (w.fingerOn) h.PointerCancel();
				w.fingerOn = false;
				w.keptFingers.erase(it);
				m_touch.SetConfig(WideTouch());
				pb::WindowToFrame(m_view, m_frameW, m_frameH, px, py, &cx, &cy, true);
				m_wide->arrowPress = false;
				m_touch.Enter(id, cx, cy, NowMs());
				WideShow(true);
				return true;
			}
			if (own) h.PointerMove(px, py);
		} else {
			w.keptFingers.erase(it);
			if (own) {
				w.fingerOn = false;
				if (e.type == SDL_EVENT_FINGER_UP) h.PointerUp(px, py);
				else h.PointerCancel();
				h.Hover(-1, -1);
			}
		}
		if (own) WideShow(true);
		return true;
	}
	case SDL_EVENT_WINDOW_MOUSE_LEAVE:
		if (!w.press) { h.Hover(-1, -1); WideShow(true); }
		return false;
	case SDL_EVENT_WINDOW_FOCUS_LOST: case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_DID_ENTER_BACKGROUND:
		WideLetGo();
		if ((e.type != SDL_EVENT_WINDOW_FOCUS_LOST || m_opt.pauseInBackground) && pbwin::InputPending() && WidePlant != kPlantUnheard) {
			pbwin::POINT p{-1, -1};
			pbwin::GetCursorPos(&p);
			w.unheard = true;
			w.unheardX = (int)p.x;
			w.unheardY = (int)p.y;
		}
		return false;
	default:
		return false;
	}
}

} // namespace pbsdl
