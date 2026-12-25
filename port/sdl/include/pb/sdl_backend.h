// pb/sdl_backend.h -- pb_sdl: the SDL3 back end of pbwin (milestone M4, docs/PORT_M4.md).
//
// It is the only code that sees SDL. It feeds SDL events into pbwin (mouse front end, touch front end through
// pb::TouchMapper, keyboard, text input, lifecycle) and presents pbwin's 16-bit frame surface, scaled and letterboxed
// (pb/frame.h), to an SDL renderer: a window's renderer, or any renderer given to it (tests use a software renderer
// on an off-screen SDL_Surface). The core (pb_core) stays free of SDL.
//
// Event mapping (defaults; owner decisions are marked):
//   mouse motion / buttons   -> InputMouseMove / InputMouseButton, window pixels -> frame pixels, clamped to the frame
//                               (the original's full-screen cursor never left 800 x 600); SDL's touch-synthesised
//                               mouse events are ignored (touch has its own front end)
//   mouse wheel              -> WM_MOUSEWHEEL in multiples of 120 (fractions accumulate)
//   finger down / move / up  -> pb::TouchMapper (tap = click, drag = drag, long press = right button)
//   key down / up            -> WM_KEYDOWN / WM_SYSKEYDOWN ... with the Win32 virtual key of the key's position
//                               (letters and digits by the layout's character); Android Back = VK_ESCAPE (owner)
//   text input               -> WM_CHAR, UTF-8 converted to the language build's code page (Windows-1252);
//                               characters without a code are dropped
//   focus gained / lost, foreground / background  -> pbwin::SetAppActive (WM_ACTIVATEAPP: the game pauses)
//   minimized / restored     -> pbwin::SetMinimized
//   Alt+Enter                -> full screen on / off (APP1; the game does not see that Enter)
//   render targets / device reset, device lost -> the texture (the renderer) is made again and the whole frame drawn (APP1)
//   WIDE (Options::wide + OpenWide; sdl_wide.cpp, docs/PORT_WIDE.md): the housing's panels beside the frame, the small buttons it replaces
//                               covered in the texture (never in the game's own surface), presses there kept from the game
//   quit request, close button -> pbwin::RequestClose (WM_SYSCOMMAND SC_CLOSE: the game asks its quit question)
//   terminating (Android), low memory -> the callbacks of Options (save on terminate is milestone M6's decision)
#ifndef PB_SDL_BACKEND_H
#define PB_SDL_BACKEND_H
#include "pb/cursors.h"
#include "pb/frame.h"
#include "pb/movie.h"
#include "pb/touch.h"
#include "pb/win.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
class Directory;
namespace housing {
class HdUi;
class SharpView;
class Housing;
struct Cover;
struct Arrow;
struct Picture;
class TextView;
} // namespace housing
} // namespace pb
struct SDL_Rect;
struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
struct SDL_Cursor;
union SDL_Event;

namespace pbsdl {

struct Options {
	pb::ScaleMode scale = pb::ScaleMode::Fit;   // owner decision (PORT_REQUIREMENTS 5.3 item 5, 6.3)
	bool smoothWhenNotInteger = true;           // linear filtering for non-whole factors, nearest for whole ones
	bool textInputAlways = true;                // desktop: WM_CHAR always flows; Android: only when a text field asks
	bool androidBackIsEscape = true;            // owner decision (PORT_REQUIREMENTS 5.1: Esc = Back)
	pb::TouchConfig touch;                      // owner decisions (pb/touch.h)
	std::function<void()> onTerminating;        // Android: the process is about to be killed
	std::function<void()> onLowMemory;
	const pb::CursorSet *cursors = nullptr;     // APP1: the game's cursor pictures (not owned); null = the system's arrow
	bool altEnterFullscreen = true;             // APP1
	uint32_t wholeScenes = 0;                   // SNP1: another screen or box is shown when it is complete: the picture before it stays so many ms at most; 0: never
	std::string woodDir, woodStamp;             // SNP5: Housing::KeepWood
	std::string sharpMemory;                    // SNP4: SharpView::Remember's file; empty: nothing is unpacked ahead
	bool viewer = false;                     // SNP2: a finger holds a piece: the place under it is shown on the left side at the size it has, without the magnifier
	bool wide = false;                          // WID2: the window keeps 16:9; the housing comes with OpenWide. false: nothing of it exists
	// owner, 2026-12-24: on a PC the game goes on (clock, music, movies) when another window is clicked and stands only while it is
	// minimized. The original stops whenever another program is in front: true (pandora.ini, PauseInBackground=1). Android: always
#ifdef __ANDROID__
	bool pauseInBackground = true;
#else
	bool pauseInBackground = false;
#endif
};

// APP1: false when nothing may appear on the desktop (the dummy or offscreen video driver, or no video at all). A system message box
// would be a real window even then, so message boxes go to the error output and answer with their default button.
bool CanShowWindows();
// a message box before or after the game's window exists (UTF-8)
void ShowNotice(const std::string &title, const std::string &text);

// Hints that must be set before SDL_Init (touch and mouse events are not synthesised from each other).
void SetHints();

struct Wide;                                    // sdl_wide.cpp

class Backend : public pbwin::Platform, public pb::MovieView {
public:
	explicit Backend(const Options &o = Options());
	~Backend() override;

	// a real (or, with SDL_VIDEODRIVER=dummy, invisible) window with its renderer
	bool OpenWindow(const char *title, int w, int h, bool fullscreen);
	// WID2: builds the housing from the disc's pictures (SCREENS; null: plain panels). LABELS: the names under its buttons at the start; CHANGED is
	// called when the player switches them. Then WideTick once a round of the game's loops, dialogs too
	// SHARP: the file hdui (HDU1), null: none
	void OpenWide(pb::Directory *screens, bool labels, std::function<void(bool)> changed, std::shared_ptr<const pb::housing::HdUi> sharp = nullptr,
		bool hd = true, std::function<void(bool)> hdChanged = nullptr);   // (HD: the sharper pictures are shown; HDCHANGED: the person switched them)
	void NewSharp(std::shared_ptr<const pb::housing::HdUi> sharp, pb::Directory *screens);   // HDP1: the file has just been made, or has grown
	void OfferPack(std::function<void()> pages);          // PACK1: the menu's row "Load HD Pack": PAGES has the window to itself until it returns
	void WideTick();
	pb::housing::Housing *TheHousing() const;             // null in ORIGINAL
	SDL_Texture *SideTexture(bool left) const;            // (tests)
	const std::vector<pb::housing::Cover> &CoveredNow() const;   // (tests)
	const std::vector<pb::housing::Arrow> &ArrowsNow() const;     // (tests)
	struct { int x = 0, y = 0, w = 0, h = 0; } WideSafe;  // (tests) the output's part without a cut-out, in pixels, in place of what the system says
	pb::housing::SharpView *SharpMaker() const;           // (tests) whoever makes it, null: no file
	const pb::housing::Picture *SharpNow() const;         // (tests) the sharper layer as it is drawn, null: none
	pb::housing::TextView *TextNow() const;                // (tests) TXT1: the texts as they are drawn, null: ORIGINAL
	const pb::housing::Picture *LettersNow(bool field = false) const;       // (tests) the layer with them, null: none; FIELD: that over the enlarged field
	const std::vector<uint16_t> &TextureNow() const;      // (tests) the pixels of the frame's texture
	pbwin::POINT PressDue() const { return pbwin::POINT{m_touch.DownX(), m_touch.DownY()}; }   // (tests) SlidesNow: where the press will be that comes with the lift
	bool SwipesNow() const;                                // (tests) LST1: a list or text that was swiped still runs on
	bool SlidesNow() const { return m_touch.Slides(); }    // (tests) the finger in the picture moves it, or will
	struct FingersState { bool picture = false, housing = false, enlarged = false, two = false; };   // (TWO: two fingers enlarge the picture)
	bool ViewerPlain() const;                                 // (tests, SNP3) the place under the finger is shown, as large as it is
	int WoodRead() const;
	int AheadUsed() const;                                    // (tests, SNP4) SharpView::AheadUsed
	int Firsts() const { return m_firsts; }               // (tests, SNP1) screens and boxes that came to the window, and those that came with HD pictures missing
	int FirstsInParts() const { return m_firstsInParts; }
	uint64_t Redraws() const { return m_redraws; }        // (tests)
	FingersState FingersNow() const;                      // (tests) a finger the game's picture has, one on a large button; the enlarged part is shown
	bool StripOn() const;                                 // (tests) LST2: a long text is shown by its strip
	void StripNever(bool on);                             // (tests) all of it anew at every step, as every other text
	int WidePlant = 0;                                    // (tests) 1 .. : planted errors, sdl_wide.cpp
	bool IsFullscreen() const;
	void SetFullscreen(bool on);
	// any renderer; `outW` x `outH` its output size in pixels; `window` (may be null) receives text input / capture
	void AttachRenderer(SDL_Renderer *r, int outW, int outH, SDL_Window *window = nullptr);
	// window size in the units of SDL's event coordinates and the output size in pixels (high-DPI)
	void SetGeometry(int windowW, int windowH, int pixelW, int pixelH);
	const pb::Viewport &CurrentViewport() const { return m_zoom > 1 ? m_zoomed : m_view; }   // where the frame's 800 x 600 pixels are drawn
	double ZoomNow() const { return m_zoom; }              // (TCH3, WIDE) 1 .. 3: more than 1: only a part of it is seen, in the picture's own place
	// PAN1: only the puzzle's field is enlarged (pb::housing::FieldOf); the rest of the picture stays at M_VIEW. Where the output's point PX, PY and the
	// frame's pixel X, Y are drawn, and the field's place on the output
	const pb::Viewport &LookAt(double px, double py) const;
	const pb::Viewport &LookOf(int x, int y) const;
	SDL_Rect FieldSeen() const;
	bool CarriedApart() const;                             // (tests) a piece is drawn on its own
	SDL_Window *Window() const { return m_window; }
	SDL_Renderer *Renderer() const { return m_renderer; }
	SDL_Texture *Texture() const { return m_texture; }   // (tests)
	int CursorId() const { return m_cursorId; }           // the shape the game asked for last
	bool CursorVisible() const { return m_cursorVisible; }
	SDL_Cursor *GameCursor() const { auto it = m_cursorCache.find(m_cursorId); return it == m_cursorCache.end() ? nullptr : it->second; }   // made from the game's picture, or null
	double CursorScale() const;                           // the frame's factor in window units
	Options &Opts() { return m_opt; }

	// VID1 (pb::MovieView): the movie's picture over the frame, in full colour, scaled with it. The parts of the frame named by the function of
	// SetMovieCovers (the game's open dialogs) stay above it
	void ShowMovie(const std::vector<uint32_t> &xrgb, int w, int h, const pb::Rect &place) override;
	void HideMovie() override;
	const std::vector<uint32_t> &MoviePixels() const { return m_movie; }   // (tests) empty: no movie
	void SetMovieCovers(std::function<std::vector<pb::Rect>()> f) { m_covers = std::move(f); }

	void HandleEvent(const SDL_Event &e);   // one SDL event into pbwin (Pump calls it)

	// pbwin::Platform
	uint64_t NowMs() override;
	void Sleep(uint32_t ms) override;
	void Pump() override;
	void Wait(uint32_t timeoutMs) override;
	void Wake() override;
	void Present(const pb::Surface &screen, const pb::Rect &dirty) override;
	void CursorChanged(int resourceId, bool visible) override;
	void MouseCaptureChanged(bool captured) override;
	void WarpMouse(int x, int y) override;
	void Minimize() override;
	void TextInputWanted(bool on) override;
	int MessageBox(const std::string &text, const std::string &caption, pbwin::UINT type) override;
	uint32_t NextDeadline() override;
	bool RealClock() override { return true; }   // EVT2: real time passes while a window repaints itself (no paint step)

private:
	bool ToFrame(double wx, double wy, int *fx, int *fy) const;
	// PAN1: the fingers' rules (m_touch) reckon in the pixels of the picture as it is when nothing is enlarged; on its way to the game a place is
	// that of what is SEEN there: in the field the enlarged picture's, elsewhere the same
	class SeenSink : public pb::PointerSink {
	public:
		explicit SeenSink(Backend &b) : m_b(b) {}
		void Move(int x, int y) override;
		void Button(int button, bool down, int x, int y) override;
		void Neutral(int x, int y) override { pb::PbwinPointerSink().Neutral(x, y); }
	private:
		Backend &m_b;
	};
	void SeenAt(int *x, int *y, bool carried) const;       // from the picture not enlarged to the game's pixel seen there; CARRIED: it stays over the puzzle
	void UnseenAt(int *x, int *y) const;                   // the other way
	void WideSlide(double px, double py, bool lands);      // one finger moves the enlarged picture
	bool WideSwipe(const SDL_Event &e, int fx, int fy);    // (LST1) one finger swipes a list or a text; false: this event is none of it
	void WideCarry(const pb::Surface &screen);             // the piece on the pointer taken out of the picture, to be drawn on its own
	void WideCarried();
	void Redraw();
	void UpdateGeometryFromWindow();
	bool Upload(const pb::Surface &screen, const pb::Rect &dirty);   // false: no texture could be made
	void RestoreRenderer(bool newRenderer);
	void ApplyCursor();
	void DrawMovie(bool nearest);
	void DropCursors();
	bool WidePointer(const SDL_Event &e);                 // true: the housing's, the game must not get it
	void WideShow(bool draw);
	void WideGeometry();
	void WideCovers(const pb::Surface &screen, const pb::Rect &fresh, bool all);
	void WideDraw();
	void WideSharp(bool field);                            // HDU1: the sharper layer, right over the game's picture; FIELD: the enlarged part
	bool m_noStrip = false, m_backTaken = false;
	bool WideBack(bool down, bool repeat);
	void WideStrip();                                       // LST2: is a long text scrolled: which rows of the frame its strip shows
	void WideStripDraw(bool ground);                        // its ground (over the HD layer), its letters
	void WideWhole() const;                                 // (tests) every layer as it would be without the strip; the next picture has it again
	bool WideHdWanted() const;
	void WideHdAhead();                                // (SNP1)
	void WideSharpNow();                                    // the HD layer brought up to date
	void WideText();                                        // TXT1: the texts of the game looked for anew, their old letters taken out of the texture
	void WideLetters(const pb::Rect *part, bool field = false);   // and drawn; PART: only what lies there (pixels of the frame), over a movie
	bool WideSends() const;
	void WideShown(const SDL_Rect &r, const uint16_t *px, int stride, bool sent = true);   // R of the frame's texture has got these pixels (STRIDE: from line to line)
	bool WideSeeArrows(const pb::Surface &screen);
	void WideMark();
	void WideMenu();                                         // ALN1: the menu's box
	uint16_t WidePixel(const pb::Surface &screen, int x, int y) const;   // the frame's, without the game's small drop-down
	void WideHideMenu();
	void WideArrows();                                       // ALN1: the tray arrows, large
	void WideAim(int *x, int *y, bool press) const;          // a place near a tray arrow -> the arrow
	bool WideZone(double px, double py, int64_t finger);     // ZON1: a finger lands at an output pixel: it counts for something near it (Wide::zone)
	bool WideZoned(double px, double py, int64_t finger, bool down, int *fx, int *fy);   // the place the game gets for it; false: not such a finger
	void WideLetGo();
	void LetFingerGo();
	void Forget(int64_t finger);
	pb::TouchConfig WideTouch() const;                    // the touch rules of the WIDE view (pb/touch.h)
	void WideLoupe();
	void WideZoom(double zoom, double x, double y, double outX, double outY);   // the frame's point X, Y comes to OUTX, OUTY
	void WideClip(bool on);                               // draw only in the field's place
	void WideReturn();                                    // the app was away in the midst of a drag
	void WidePark();
	void WideDropTextures();
	void WidePages();                                      // PACK1
	std::unique_ptr<Wide> m_wide;
	std::map<int, SDL_Cursor *> m_cursorCache;   // by resource id, for the present scale
	double m_cursorCacheScale = 0;
	int m_cursorId = 0;
	bool m_cursorVisible = true;
	int m_swallowUp = -1;   // the scancode of the Enter that switched the full screen
	Options m_opt;
	SDL_Window *m_window = nullptr;
	SDL_Renderer *m_renderer = nullptr;
	SDL_Texture *m_texture = nullptr;
	SDL_Texture *m_movieTexture = nullptr;
	std::vector<uint32_t> m_movie;                  // the picture itself: a new texture gets it again
	int m_movieW = 0, m_movieH = 0;                 // 0: no movie
	pb::Rect m_moviePlace{};
	std::function<std::vector<pb::Rect>()> m_covers;
	bool m_ownWindow = false;
	int m_winW = 0, m_winH = 0, m_pixW = 0, m_pixH = 0;
	pb::Viewport m_view, m_zoomed;
	double m_zoom = 1;
	SeenSink m_seen{*this};
	pb::TouchMapper m_touch;
	void ShowAgain();
	bool Holding();                                           // SNP1 (Options::wholeScenes)
	void EndHold();
	std::pair<int, size_t> m_scene{-1, 0};
	uint64_t m_holdFrom = 0;                                  // 0: nothing is held back
	int m_holdDrawn = 0, m_holdQuiet = 0, m_still = 0;       // (STILL: turns without a new picture)
	bool m_ahead = false, m_aheadStart = false;
	std::pair<int, size_t> m_seenScene{-1, 0};
	int m_firsts = 0, m_firstsInParts = 0;
	int m_againLeft = 0;                                      // back in front: the picture is shown some more times
	uint64_t m_againAt = 0, m_redraws = 0;
	float m_wheelAcc = 0;
	uint32_t m_wakeEvent = 0;
	bool m_textOn = false;
	bool m_textWanted = false;
	int m_frameW = 800, m_frameH = 600;
};

// Win32 virtual key for an SDL scancode (letters and digits through the layout's key code); side 0 / 1 / 2;
// extended = the Win32 extended-key flag (bit 24 of the key lParam). 0 = no virtual key.
unsigned VirtualKey(int scancode, int keycode, int *side, bool *extended);
// UTF-8 -> bytes of Windows-1252 (characters without a code are dropped)
std::string Utf8ToCp1252(const char *utf8);

} // namespace pbsdl
#endif
