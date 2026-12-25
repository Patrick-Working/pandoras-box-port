// sdl_wide.cpp -- WID2 (docs/PORT_WIDE.md), version 1: the WIDE view in the SDL back end: the housing's two panels beside the game's picture, the
// small buttons it replaces covered, the mouse (and a finger) on it. The housing itself (pb/housing.h) knows nothing of SDL.
//
// The game's own 800 x 600 surface is never touched: covers are laid into the back end's texture only. The panels are painted at the output's real
// size, only when something on them changed, in WideTick, after a resize and with a press; never while the game draws its own picture (Present).
#include "pb/sdl_backend.h"
#include "sdl_wide.h"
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
	kPlantZoomMiss, kPlantPinchPress, kPlantZoomStays, kPlantZoomSpill, kPlantZoomCovers, kPlantZoomLayer, kPlantPinchAims, kPlantLiftLost };   // (TCH3) a finger on the housing blocks the picture; the late move away takes the pointer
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
} // namespace

void Backend::OpenWide(pb::Directory *screens, bool labels, std::function<void(bool)> changed, std::shared_ptr<const pb::housing::HdUi> sharp, bool hd, std::function<void(bool)> hdChanged)
{
	m_wide.reset(new Wide);
	if (sharp) {
		m_wide->sharp.reset(new pb::housing::SharpView(sharp, [this] { Wake(); }));
		m_wide->shown.assign((size_t)pb::housing::SharpView::kW * pb::housing::SharpView::kH, 0x8000);   // (nothing the game has)
	}
	m_wide->h.Pictures().UseSharp(std::move(sharp));
	m_wide->h.LoadArt(screens);
	m_wide->h.SetLabels(labels);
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
	w.shown.assign((size_t)pb::housing::SharpView::kW * pb::housing::SharpView::kH, 0x8000);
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
		w.look = any = true;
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
	if (w.pinch.on && !pb::housing::ZoomHere()) w.pinch.on = false;
	if (w.zoomDraw) Redraw();
	pbwin::POINT p{-1, -1};
	const bool held = m_touch.Active() || (w.game & 1u << SDL_BUTTON_LEFT);
	if (held) pbwin::GetCursorPos(&p);
	const bool on = held && w.h.Magnifies() && p.x >= 0 && p.y >= 0 && p.x < m_frameW && p.y < m_frameH && WidePlant != kPlantNoLoupe;
	if (on != w.loupe || (on && (p.x != w.loupeX || p.y != w.loupeY))) {
		w.loupe = on;
		w.loupeX = (int)p.x;
		w.loupeY = (int)p.y;
		Redraw();
	}
}

// ---- TCH2: fingers in the game's picture
pb::TouchConfig Backend::WideTouch() const
{
	pb::TouchConfig c = m_opt.touch;
	if (WidePlant == kPlantLongPress) return c;
	c.wide = true;
	c.longPressRight = false;
	if (WidePlant != kPlantNoLift) c.lift = [this] { return pb::housing::DragLift(m_zoom); };
	if (WidePlant != kPlantNoAim) c.aim = [this] { return pb::housing::AimsFirst() && (m_wide->h.Magnifies() || pb::housing::ZoomHere()); };   // (Find and Fill: the click is the lift, so two fingers never fill)
	c.scan = [this] { return m_wide->h.Magnifies(); };
	if (pb::housing::ZoomHere() && WidePlant != kPlantPinchPress) c.hold = 80;
	c.taken = [] { return pbwin::GetCapture() != nullptr; };
	if (WidePlant != kPlantLiftLost) c.deaf = pb::housing::LiftDeaf;
	c.settle = WidePlant == kPlantLiftLost ? 0 : 40;
	if (WidePlant != kPlantHangs) c.open = [] { return !pbwin::InputPending() && pb::housing::PressOpen(); };
	if (WidePlant != kPlantNoWait) c.wait = [this] { return m_wide->h.Pending(); };
	if (m_zoom > 1) {                                          // (in the picture's pixels: what is seen of it, and a finger's own size)
		c.slop = std::max(2, (int)(c.slop / m_zoom));
		c.ramp = std::max(4, (int)(c.ramp / m_zoom));
		c.topY = std::max(0, (int)((double)(m_view.y - m_zoomed.y) * m_frameH / m_zoomed.h));
		c.floorY = std::min(c.floorY, (int)((double)(m_view.y + m_view.h - m_zoomed.y) * m_frameH / m_zoomed.h - 18 / m_zoom));
	}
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
	const Wide &w = *m_wide;
	const Housing::Box b = w.h.Loupe();
	const double s = w.h.Scale(), k = Housing::kLoupe * m_view.w / m_frameW * std::sqrt(m_zoom);   // (a pixel of the frame in the loupe; always larger than in the picture)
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
		SDL_SetRenderClipRect(m_renderer, nullptr);
	}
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
		SDL_UpdateTexture(m_texture, &r, px.data(), W * 2);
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
		SDL_UpdateTexture(m_texture, &r, px.data(), a.bareW * 2);
		WideShown(r, px.data(), a.bareW);
	};
	const bool changed = now != m_wide->arrows;
	if (changed)
		for (const pb::housing::Arrow &a : m_wide->arrows) put(a, false);
	for (const pb::housing::Arrow &a : now) put(a, true);      // (always: the game may have drawn there anew)
	m_wide->arrows = std::move(now);
	return changed;
}

void Backend::WideShown(const SDL_Rect &r, const uint16_t *px, int stride)
{
	Wide &w = *m_wide;
	const int W = pb::housing::SharpView::kW;
	if (!w.sharp || m_frameW != W || m_frameH != pb::housing::SharpView::kH) return;
	for (int y = 0; y < r.h; y++)
		for (int x = 0; x < r.w; x++) w.shown[(size_t)(r.y + y) * (size_t)W + (size_t)(r.x + x)] = (uint16_t)(px[(ptrdiff_t)y * stride + x] & 0x7fff);
	w.look = true;
}

pb::housing::SharpView *Backend::SharpMaker() const { return m_wide ? m_wide->sharp.get() : nullptr; }
const pb::housing::Picture *Backend::SharpNow() const { return m_wide && m_wide->sharp && m_wide->h.HdOn() && m_wide->layer && m_wide->sharp->Any() ? &m_wide->sharp->Layer() : nullptr; }

void Backend::WideSharp()
{
	Wide &w = *m_wide;
	if (!w.sharp || (!w.h.HdOn() && WidePlant != kPlantHdStays) || m_frameW != pb::housing::SharpView::kW || m_frameH != pb::housing::SharpView::kH || m_view.w < 1 || m_view.h < 1) return;
	float tw = 0, th = 0;
	if (w.layer && (!SDL_GetTextureSize(w.layer, &tw, &th) || (int)tw != m_view.w || (int)th != m_view.h)) {
		SDL_DestroyTexture(w.layer);
		w.layer = nullptr;
	}
	if (!w.layer) {
		w.layer = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, m_view.w, m_view.h);
		if (!w.layer) return;
		SDL_SetTextureBlendMode(w.layer, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(w.layer, SDL_SCALEMODE_NEAREST);
		w.sharp->Forget();
		w.look = true;
	}
	if (w.sharp->Arrived()) w.look = true;
	if (w.look && !(WidePlant == kPlantSharpOld && w.sharp->Any())) {
		pb::ShownPictures there;
		pb::housing::PicturesShown(there);
		pb::Rect d;
		w.sharp->PlantAll = WidePlant == kPlantSharpAll;
		w.sharp->PlantAside = WidePlant == kPlantSharpAside;
		if (w.sharp->Update(w.shown, there, m_view.w, m_view.h, d)) {
			const SDL_Rect r{d.left, d.top, d.right - d.left, d.bottom - d.top};
			SDL_UpdateTexture(w.layer, &r, w.sharp->Layer().At(d.left, d.top), m_view.w * 4);
		}
		w.look = false;
	}
	if (!w.sharp->Any()) return;
	const pb::Viewport &v = WidePlant == kPlantZoomLayer ? m_view : CurrentViewport();
	const SDL_FRect d{(float)v.x, (float)v.y, (float)v.w, (float)v.h};
	SDL_SetTextureScaleMode(w.layer, m_zoom > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
	SDL_RenderTexture(m_renderer, w.layer, nullptr, &d);
}

void Backend::WideDraw()
{
	Wide &w = *m_wide;
	for (int i = 0; i < 2; i++) {
		const pb::housing::Picture &p = w.painted[i];
		if (p.Empty()) continue;
		float tw = 0, th = 0;
		if (w.side[i] && (!SDL_GetTextureSize(w.side[i], &tw, &th) || (int)tw != p.w || (int)th != p.h)) {
			SDL_DestroyTexture(w.side[i]);
			w.side[i] = nullptr;
		}
		if (!w.side[i]) {
			w.side[i] = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
			if (!w.side[i]) continue;                             // (too large for this device: the panel stays black, the game goes on)
			SDL_SetTextureBlendMode(w.side[i], SDL_BLENDMODE_NONE);
			SDL_SetTextureScaleMode(w.side[i], SDL_SCALEMODE_NEAREST);
			w.stale[i] = WidePlant != kPlantNoRestore;
		}
		if (w.stale[i]) SDL_UpdateTexture(w.side[i], nullptr, p.px.data(), p.w * 4);
		w.stale[i] = false;
		const Housing::Box b = w.h.Side(!i);
		const SDL_FRect d{(float)b.x, (float)b.y, (float)p.w, (float)p.h};
		SDL_RenderTexture(m_renderer, w.side[i], nullptr, &d);
	}
	WideClip(true);
	WideMark();
	WideArrows();
	WideClip(false);
	if (w.loupe) WideLoupe();
	WideMenu();
}

// TCH3: which piece Rotate turns in Overlap while nothing is held: a thin gold frame round its stack, a dark line on its outer side
void Backend::WideMark()
{
	const Wide &w = *m_wide;
	if (!w.mark) return;
	const pb::Viewport &v = CurrentViewport();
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
		w.menu = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
		if (!w.menu) return;
		SDL_SetTextureBlendMode(w.menu, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(w.menu, SDL_SCALEMODE_NEAREST);
		w.menuStale = true;
	}
	if (w.menuStale) SDL_UpdateTexture(w.menu, nullptr, p.px.data(), p.w * 4);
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
	SDL_UpdateTexture(m_texture, &r, u.px.data(), u.w * 2);
	WideShown(r, u.px.data(), u.w);
	m_wide->covers.clear();                                    // (laid over it again)
}

void Backend::WideArrows()
{
	Wide &w = *m_wide;
	const pb::Viewport &v = CurrentViewport();
	const double k = (double)m_view.w / m_frameW, kz = (double)v.w / m_frameW;
	const float z = (float)m_zoom;
	for (const pb::housing::Arrow &a : w.arrows) {
		const int W = (int)(a.w * k + .5), H = (int)(a.h * k + .5);
		Wide::ArrowTexture *t = nullptr;
		for (Wide::ArrowTexture &q : w.arrowTextures) if (q.key == a.key && q.state == a.state && q.w == W && q.h == H) t = &q;
		if (!t) {
			if (w.arrowTextures.size() > 40) {                    // (a window drawn larger and smaller)
				for (Wide::ArrowTexture &q : w.arrowTextures) if (q.t) SDL_DestroyTexture(q.t);
				w.arrowTextures.clear();
			}
			const pb::housing::Picture p = w.h.Pictures().Face(a.key, a.state, W, H, false, false);
			SDL_Texture *n = p.Empty() ? nullptr : SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.w, p.h);
			if (n) {
				SDL_UpdateTexture(n, nullptr, p.px.data(), p.w * 4);
				SDL_SetTextureBlendMode(n, SDL_BLENDMODE_BLEND);
				SDL_SetTextureScaleMode(n, SDL_SCALEMODE_NEAREST);
			}
			w.arrowTextures.push_back(Wide::ArrowTexture{a.key, a.state, W, H, n});
			t = &w.arrowTextures.back();
		}
		float tw = 0, th = 0;
		if (!t->t || !SDL_GetTextureSize(t->t, &tw, &th)) continue;   // (the small one stays to be seen)
		SDL_SetTextureScaleMode(t->t, m_zoom > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
		const SDL_FRect d{(float)std::floor(v.x + a.x * kz - tw * z / 2 + .5), (float)std::floor(v.y + a.y * kz - th * z / 2 + .5), tw * z, th * z};
		SDL_RenderTexture(m_renderer, t->t, nullptr, &d);
	}
}

void Backend::WideAim(int *x, int *y, bool press) const
{
	if (!m_wide || WidePlant == kPlantArrowMiss || (!press && pb::housing::PieceInHand())) return;
	for (const pb::housing::Arrow &a : m_wide->arrows)
		if (a.Has(*x, *y)) { *x = a.toX; *y = a.toY; return; }
}

// the window lost the pointer (another program in front, the background): nothing is pressed any more. Presses that began on the housing stay its own
void Backend::WideLetGo()
{
	Wide &w = *m_wide;
	w.h.PointerCancel();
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
	pb::FrameToWindow(CurrentViewport(), m_frameW, m_frameH, m_touch.DownX(), m_touch.DownY(), &x, &y);
	m_touch.Cancel(id, NowMs());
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
	m_zoom = zoom;
	w.zoomDraw = true;
	w.zoomIn = pb::housing::ZoomHere();
	if (zoom == 1) return;
	pb::Viewport &v = m_zoomed;
	v.w = (int)std::floor(m_view.w * zoom + .5);
	v.h = (int)std::floor(m_view.h * zoom + .5);
	v.x = std::min(m_view.x, std::max(m_view.x + m_view.w - v.w, (int)std::floor(outX - x * v.w / m_frameW + .5)));   // (never beyond its edges)
	v.y = std::min(m_view.y, std::max(m_view.y + m_view.h - v.h, (int)std::floor(outY - y * v.h / m_frameH + .5)));
	v.integer = false;
}

void Backend::WideClip(bool on)
{
	const SDL_Rect r{m_view.x, m_view.y, m_view.w, m_view.h};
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
		if (beside() || !pb::WindowToFrame(WidePlant == kPlantZoomCovers ? m_view : CurrentViewport(), m_frameW, m_frameH, px, py, &cx, &cy, true) || WidePlant == kPlantCoverHits) return false;
		for (const Cover &c : h.Covers())
			if (!c.caption && c.Has(cx, cy) && !pb::housing::BoxOver(cx, cy)) return true;
		return false;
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
			const pb::Viewport &v = CurrentViewport();
			const double turn = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
			if (!w.game && !w.press && !m_touch.Active() && !beside() && v.w > 0 && v.h > 0)
				WideZoom(m_zoom * std::pow(1.2, turn), (px - v.x) * m_frameW / v.w, (py - v.y) * m_frameH / v.h, px, py);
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
			if (WidePlant == kPlantTwoFingers && m_touch.Active()) m_touch.Cancel(m_touch.Finger(), NowMs());
			// one finger at a time, on the housing and in the picture together; a hand that rests on the bare wood does not count
			const bool picture = movie || (!beside() && !covered()), button = !picture && beside() && (menu || h.HitTest(px, py) != pb::housing::Cmd::None);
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
			pb::FrameToWindow(CurrentViewport(), m_frameW, m_frameH, m_touch.DownX(), m_touch.DownY(), &dx, &dy);
			const bool edge = std::min(std::min(dx - f.x, f.x + f.w - 1 - dx), std::min(dy - f.y, f.y + f.h - 1 - dy)) < kEdge * h.Scale();   // (it landed near the picture's edge)
			const int64_t first = m_touch.Finger();
			const auto one = std::find_if(w.fingers.begin(), w.fingers.end(), [&](const Wide::Kept &k) { return k.id == first; });
			if (m_touch.Unpressed() && first != id && one != w.fingers.end() && !beside() && !w.fingerOn && !w.press && !w.game && pb::housing::ZoomHere() && !(edge && m_touch.Resting(NowMs())) &&
			    WidePlant != kPlantPinchPress) {
				Wide::Pinch &q = w.pinch;
				q = Wide::Pinch{true, false, first, id, one->x, one->y, px, py, 1, m_zoom, 0, 0, NowMs()};
				const pb::Viewport &v = CurrentViewport();
				q.apart = std::max(1.0, std::hypot(q.ax - q.bx, q.ay - q.by));
				q.x = ((q.ax + q.bx) / 2 - v.x) * m_frameW / v.w;
				q.y = ((q.ay + q.by) / 2 - v.y) * m_frameH / v.h;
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
			const bool busy = w.pinch.on || m_touch.Active() || w.fingerOn || w.press || w.game;
			if (!busy && picture) {
				m_touch.SetConfig(WideTouch());
				return false;
			}
			w.keptFingers.push_back(Wide::Kept{id, px, py, false, w.pinch.on});
			if (!busy && button && h.PointerDown(px, py)) {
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
				pb::WindowToFrame(CurrentViewport(), m_frameW, m_frameH, px, py, &cx, &cy, true);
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
