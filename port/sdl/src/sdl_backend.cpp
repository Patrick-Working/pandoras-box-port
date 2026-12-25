// sdl_backend.cpp -- pb_sdl, the SDL3 back end of pbwin (pb/sdl_backend.h; milestone M4, docs/PORT_M4.md).
#include "pb/sdl_backend.h"
#include "sdl_wide.h"

#include "pb/text.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace pbsdl {

void SetHints()
{
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      // touch has its own front end (pb::TouchMapper)
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");   // the close button is WM_SYSCOMMAND SC_CLOSE, once
}

Backend::Backend(const Options &o) : m_opt(o), m_touch(m_seen, o.touch)
{
	m_wakeEvent = SDL_RegisterEvents(1);
}

Backend::~Backend()
{
	DropCursors();
	WideDropTextures();
	if (m_movieTexture) SDL_DestroyTexture(m_movieTexture);
	if (m_texture) SDL_DestroyTexture(m_texture);
	if (m_ownWindow) {
		if (m_renderer) SDL_DestroyRenderer(m_renderer);
		if (m_window) SDL_DestroyWindow(m_window);
	}
}

bool Backend::OpenWindow(const char *title, int w, int h, bool fullscreen)
{
	SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
	m_window = SDL_CreateWindow(title, w, h, flags);
	if (!m_window) return false;
	m_renderer = SDL_CreateRenderer(m_window, nullptr);
	if (!m_renderer) {
		SDL_DestroyWindow(m_window);
		m_window = nullptr;
		return false;
	}
	if (m_opt.wide) {                                           // the owner, 2026-12-24: the window keeps the shape the housing is made for
		SDL_SetWindowMinimumSize(m_window, 854, 480);
		SDL_SetWindowAspectRatio(m_window, 16 / 9.f, 16 / 9.f);
	} else SDL_SetWindowMinimumSize(m_window, 320, 240);
	m_ownWindow = true;
	UpdateGeometryFromWindow();
	TextInputWanted(m_textWanted);
	return true;
}

void Backend::AttachRenderer(SDL_Renderer *r, int outW, int outH, SDL_Window *window)
{
	WideDropTextures();
	if (m_movieTexture) SDL_DestroyTexture(m_movieTexture);
	m_movieTexture = nullptr;
	if (m_texture) SDL_DestroyTexture(m_texture);
	m_texture = nullptr;
	m_renderer = r;
	m_window = window;
	m_ownWindow = false;
	SetGeometry(outW, outH, outW, outH);
}

void Backend::SetGeometry(int windowW, int windowH, int pixelW, int pixelH)
{
	m_winW = windowW;
	m_winH = windowH;
	m_pixW = pixelW;
	m_pixH = pixelH;
	m_frameW = pbwin::GetConfig().frameWidth;
	m_frameH = pbwin::GetConfig().frameHeight;
	m_view = pb::ComputeViewport(pixelW, pixelH, m_frameW, m_frameH, m_opt.scale);
	if (m_wide) WideGeometry();
	if (!m_cursorCache.empty() && std::fabs(CursorScale() - m_cursorCacheScale) >= 0.01) ApplyCursor();
}

void Backend::UpdateGeometryFromWindow()
{
	if (!m_window) return;
	int w = 0, h = 0, pw = 0, ph = 0;
	SDL_GetWindowSize(m_window, &w, &h);
	if (!m_renderer || !SDL_GetRenderOutputSize(m_renderer, &pw, &ph)) SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
	SetGeometry(w, h, pw, ph);
}

bool Backend::ToFrame(double wx, double wy, int *fx, int *fy) const
{
	double px = m_winW > 0 ? wx * m_pixW / m_winW : wx;
	double py = m_winH > 0 ? wy * m_pixH / m_winH : wy;
	return pb::WindowToFrame(LookAt(px, py), m_frameW, m_frameH, px, py, fx, fy, true);
}

// ---------------------------------------------------------------- keys

unsigned VirtualKey(int sc, int keycode, int *side, bool *extended)
{
	*side = 0;
	*extended = false;
	if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
		// the layout's letter (AZERTY: the A key gives VK 'A' where it is), else the position's
		if (keycode >= 'a' && keycode <= 'z') return (unsigned)(keycode - 32);
		return 'A' + (unsigned)(sc - SDL_SCANCODE_A);
	}
	if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return '1' + (unsigned)(sc - SDL_SCANCODE_1);
	if (sc == SDL_SCANCODE_0) return '0';
	if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return pbwin::VK_F1 + (unsigned)(sc - SDL_SCANCODE_F1);
	bool num = (SDL_GetModState() & SDL_KMOD_NUM) != 0;
	switch (sc) {
	case SDL_SCANCODE_RETURN: return pbwin::VK_RETURN;
	case SDL_SCANCODE_ESCAPE: return pbwin::VK_ESCAPE;
	case SDL_SCANCODE_BACKSPACE: return pbwin::VK_BACK;
	case SDL_SCANCODE_TAB: return pbwin::VK_TAB;
	case SDL_SCANCODE_SPACE: return pbwin::VK_SPACE;
	case SDL_SCANCODE_MINUS: return pbwin::VK_OEM_MINUS;
	case SDL_SCANCODE_EQUALS: return pbwin::VK_OEM_PLUS;
	case SDL_SCANCODE_LEFTBRACKET: return pbwin::VK_OEM_4;
	case SDL_SCANCODE_RIGHTBRACKET: return pbwin::VK_OEM_6;
	case SDL_SCANCODE_BACKSLASH: return pbwin::VK_OEM_5;
	case SDL_SCANCODE_NONUSHASH: return pbwin::VK_OEM_5;
	case SDL_SCANCODE_SEMICOLON: return pbwin::VK_OEM_1;
	case SDL_SCANCODE_APOSTROPHE: return pbwin::VK_OEM_7;
	case SDL_SCANCODE_GRAVE: return pbwin::VK_OEM_3;
	case SDL_SCANCODE_COMMA: return pbwin::VK_OEM_COMMA;
	case SDL_SCANCODE_PERIOD: return pbwin::VK_OEM_PERIOD;
	case SDL_SCANCODE_SLASH: return pbwin::VK_OEM_2;
	case SDL_SCANCODE_NONUSBACKSLASH: return pbwin::VK_OEM_102;
	case SDL_SCANCODE_CAPSLOCK: return pbwin::VK_CAPITAL;
	case SDL_SCANCODE_PRINTSCREEN: *extended = true; return pbwin::VK_SNAPSHOT;
	case SDL_SCANCODE_SCROLLLOCK: return pbwin::VK_SCROLL;
	case SDL_SCANCODE_PAUSE: return pbwin::VK_PAUSE;
	case SDL_SCANCODE_INSERT: *extended = true; return pbwin::VK_INSERT;
	case SDL_SCANCODE_HOME: *extended = true; return pbwin::VK_HOME;
	case SDL_SCANCODE_PAGEUP: *extended = true; return pbwin::VK_PRIOR;
	case SDL_SCANCODE_DELETE: *extended = true; return pbwin::VK_DELETE;
	case SDL_SCANCODE_END: *extended = true; return pbwin::VK_END;
	case SDL_SCANCODE_PAGEDOWN: *extended = true; return pbwin::VK_NEXT;
	case SDL_SCANCODE_RIGHT: *extended = true; return pbwin::VK_RIGHT;
	case SDL_SCANCODE_LEFT: *extended = true; return pbwin::VK_LEFT;
	case SDL_SCANCODE_DOWN: *extended = true; return pbwin::VK_DOWN;
	case SDL_SCANCODE_UP: *extended = true; return pbwin::VK_UP;
	case SDL_SCANCODE_NUMLOCKCLEAR: *extended = true; return pbwin::VK_NUMLOCK;
	case SDL_SCANCODE_KP_DIVIDE: *extended = true; return pbwin::VK_DIVIDE;
	case SDL_SCANCODE_KP_MULTIPLY: return pbwin::VK_MULTIPLY;
	case SDL_SCANCODE_KP_MINUS: return pbwin::VK_SUBTRACT;
	case SDL_SCANCODE_KP_PLUS: return pbwin::VK_ADD;
	case SDL_SCANCODE_KP_ENTER: *extended = true; return pbwin::VK_RETURN;
	case SDL_SCANCODE_KP_1: return num ? pbwin::VK_NUMPAD0 + 1 : pbwin::VK_END;
	case SDL_SCANCODE_KP_2: return num ? pbwin::VK_NUMPAD0 + 2 : pbwin::VK_DOWN;
	case SDL_SCANCODE_KP_3: return num ? pbwin::VK_NUMPAD0 + 3 : pbwin::VK_NEXT;
	case SDL_SCANCODE_KP_4: return num ? pbwin::VK_NUMPAD0 + 4 : pbwin::VK_LEFT;
	case SDL_SCANCODE_KP_5: return num ? pbwin::VK_NUMPAD0 + 5 : pbwin::VK_CLEAR;
	case SDL_SCANCODE_KP_6: return num ? pbwin::VK_NUMPAD0 + 6 : pbwin::VK_RIGHT;
	case SDL_SCANCODE_KP_7: return num ? pbwin::VK_NUMPAD0 + 7 : pbwin::VK_HOME;
	case SDL_SCANCODE_KP_8: return num ? pbwin::VK_NUMPAD0 + 8 : pbwin::VK_UP;
	case SDL_SCANCODE_KP_9: return num ? pbwin::VK_NUMPAD0 + 9 : pbwin::VK_PRIOR;
	case SDL_SCANCODE_KP_0: return num ? pbwin::VK_NUMPAD0 : pbwin::VK_INSERT;
	case SDL_SCANCODE_KP_PERIOD: return num ? pbwin::VK_DECIMAL : pbwin::VK_DELETE;
	case SDL_SCANCODE_APPLICATION: *extended = true; return pbwin::VK_APPS;
	case SDL_SCANCODE_LCTRL: *side = 1; return pbwin::VK_CONTROL;
	case SDL_SCANCODE_RCTRL: *side = 2; *extended = true; return pbwin::VK_CONTROL;
	case SDL_SCANCODE_LSHIFT: *side = 1; return pbwin::VK_SHIFT;
	case SDL_SCANCODE_RSHIFT: *side = 2; return pbwin::VK_SHIFT;
	case SDL_SCANCODE_LALT: *side = 1; return pbwin::VK_MENU;
	case SDL_SCANCODE_RALT: *side = 2; *extended = true; return pbwin::VK_MENU;
	case SDL_SCANCODE_LGUI: *extended = true; return pbwin::VK_LWIN;
	case SDL_SCANCODE_RGUI: *extended = true; return pbwin::VK_RWIN;
	case SDL_SCANCODE_HELP: return pbwin::VK_HELP;
	}
	return 0;
}

std::string Utf8ToCp1252(const char *s)
{
	std::string out;
	if (!s) return out;
	const unsigned char *p = (const unsigned char *)s;
	while (*p) {
		uint32_t cp;
		int n;
		if (*p < 0x80) { cp = *p; n = 1; }
		else if ((*p & 0xe0) == 0xc0) { cp = *p & 0x1f; n = 2; }
		else if ((*p & 0xf0) == 0xe0) { cp = *p & 0x0f; n = 3; }
		else if ((*p & 0xf8) == 0xf0) { cp = *p & 0x07; n = 4; }
		else { p++; continue; }
		bool ok = true;
		for (int i = 1; i < n; i++) {
			if ((p[i] & 0xc0) != 0x80) { ok = false; n = i; break; }
			cp = cp << 6 | (p[i] & 0x3f);
		}
		p += n;
		if (!ok || cp < 0x20 || cp == 0x7f || cp > 0xffff) continue;
		bool lossy = false;
		std::string b = pb::Utf16ToCp1252(std::u16string(1, (char16_t)cp), &lossy);
		if (!lossy && b.size() == 1) out += b;
	}
	return out;
}

// ---------------------------------------------------------------- events

void Backend::HandleEvent(const SDL_Event &e)
{
	if (e.type == m_wakeEvent) return;
	if (m_wide && WidePointer(e)) return;
	int fx = 0, fy = 0;
	switch (e.type) {
	case SDL_EVENT_MOUSE_MOTION:
		if (e.motion.which == SDL_TOUCH_MOUSEID) return;
		if (m_zoom > 1) {                                       // (PAN1)
			pb::WindowToFrame(m_view, m_frameW, m_frameH, e.motion.x * m_pixW / (double)m_winW, e.motion.y * m_pixH / (double)m_winH, &fx, &fy, true);
			SeenAt(&fx, &fy, true);
			if (!pb::housing::PieceInHand() && !pb::housing::DragLift()) ToFrame(e.motion.x, e.motion.y, &fx, &fy);
		} else ToFrame(e.motion.x, e.motion.y, &fx, &fy);
		if (m_wide && !m_wide->game) WideAim(&fx, &fy, false);
		pbwin::InputMouseMove(fx, fy);
		return;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	case SDL_EVENT_MOUSE_BUTTON_UP: {
		if (e.button.which == SDL_TOUCH_MOUSEID) return;
		int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
		if (b < 0) return;
		ToFrame(e.button.x, e.button.y, &fx, &fy);
		if (m_wide && b == 0) WideAim(&fx, &fy, true);
		if (m_wide && pb::zones::g_plant == pb::zones::kMouseToo && b == 0 && e.button.down && WideZone(e.button.x * m_pixW / (double)m_winW, e.button.y * m_pixH / (double)m_winH, -7)) { fx = (int)m_wide->zoneTo.x; fy = (int)m_wide->zoneTo.y; }
		pbwin::InputMouseButton(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN, fx, fy);
		return;
	}
	case SDL_EVENT_MOUSE_WHEEL: {
		if (e.wheel.which == SDL_TOUCH_MOUSEID) return;
		float y = e.wheel.y;
		if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) y = -y;
		m_wheelAcc += y * pbwin::WHEEL_DELTA;
		ToFrame(e.wheel.mouse_x, e.wheel.mouse_y, &fx, &fy);
		// one message per notch, as a classic wheel (the 3D-skin puzzle rotates once per message, UI_TOOLKIT 6)
		while (m_wheelAcc >= pbwin::WHEEL_DELTA) {
			pbwin::InputMouseWheel(pbwin::WHEEL_DELTA, fx, fy);
			m_wheelAcc -= pbwin::WHEEL_DELTA;
		}
		while (m_wheelAcc <= -pbwin::WHEEL_DELTA) {
			pbwin::InputMouseWheel(-pbwin::WHEEL_DELTA, fx, fy);
			m_wheelAcc += pbwin::WHEEL_DELTA;
		}
		return;
	}
	case SDL_EVENT_FINGER_DOWN:
	case SDL_EVENT_FINGER_MOTION:
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED: {
		if (m_wide) {                                           // (PAN1: for the rules as if nothing were enlarged, SeenSink)
			const double px = (double)e.tfinger.x * m_pixW, py = (double)e.tfinger.y * m_pixH;
			pb::WindowToFrame(m_view, m_frameW, m_frameH, px, py, &fx, &fy, true);
			m_wide->inField = m_zoom > 1 && px >= FieldSeen().x && px < FieldSeen().x + FieldSeen().w;
		} else ToFrame((double)e.tfinger.x * m_winW, (double)e.tfinger.y * m_winH, &fx, &fy);
		auto aim = [&] { SeenAt(&fx, &fy, false); const int x = fx, y = fy; WideAim(&fx, &fy, true); const bool to = x != fx || y != fy; UnseenAt(&fx, &fy); return to; };
		uint64_t now = NowMs();
		int64_t id = (int64_t)e.tfinger.fingerID;
		if (m_wide && WideSwipe(e, fx, fy)) return;               // (LST1)
		if (m_wide && WideZoned((double)e.tfinger.x * m_winW, (double)e.tfinger.y * m_winH, id, e.type == SDL_EVENT_FINGER_DOWN, &fx, &fy)) {   // (ZON1)
			m_wide->arrowPress = false;
		} else if (m_wide) {                                    // (a press that began elsewhere is not drawn to an arrow)
			if (e.type == SDL_EVENT_FINGER_DOWN) {
				m_wide->arrowPress = aim();
				if (!m_wide->arrowPress) WideSlide(e.tfinger.x * m_pixW, e.tfinger.y * m_pixH, true);
			} else if (m_wide->arrowPress) aim();
		}
		if (e.type == SDL_EVENT_FINGER_DOWN) m_touch.Down(id, fx, fy, now);
		else if (e.type == SDL_EVENT_FINGER_MOTION) {
			m_touch.Move(id, fx, fy, now);
			if (m_wide && m_touch.Finger() == id && m_touch.Sliding()) WideSlide(e.tfinger.x * m_pixW, e.tfinger.y * m_pixH, false);   // (PAN1)
		}
		else if (e.type == SDL_EVENT_FINGER_UP) m_touch.Up(id, fx, fy, now);
		else m_touch.Cancel(id, now);
		return;
	}
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP: {
		if (m_opt.altEnterFullscreen && (e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER)) {
			if (e.key.down && (e.key.mod & SDL_KMOD_ALT)) {
				if (!e.key.repeat) SetFullscreen(!IsFullscreen());
				m_swallowUp = e.key.scancode;
				return;
			}
			if (!e.key.down && m_swallowUp == (int)e.key.scancode) {
				m_swallowUp = -1;
				return;
			}
		}
		int side = 0;
		bool ext = false;
		unsigned vk;
		if (e.key.scancode == SDL_SCANCODE_AC_BACK && m_opt.androidBackIsEscape && m_wide && WideBack(e.key.down, e.key.repeat)) return;   // (LST2)
		if (e.key.scancode == SDL_SCANCODE_AC_BACK) vk = m_opt.androidBackIsEscape ? (unsigned)pbwin::VK_ESCAPE : 0u;
		else vk = VirtualKey(e.key.scancode, (int)SDL_GetKeyFromScancode(e.key.scancode, SDL_KMOD_NONE, false), &side, &ext);
		if (vk) pbwin::InputKey(vk, side, e.key.down, e.key.repeat, 0, ext);
		return;
	}
	case SDL_EVENT_TEXT_INPUT: {
		for (char c : Utf8ToCp1252(e.text.text)) pbwin::InputChar((pbwin::BYTE)c);
		return;
	}
	case SDL_EVENT_WINDOW_FOCUS_GAINED:
	case SDL_EVENT_DID_ENTER_FOREGROUND:
		pbwin::SetAppActive(true);
		ShowAgain();
		return;
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		if (m_opt.pauseInBackground) pbwin::SetAppActive(false);   // (else: SDL has let go of the held keys and buttons itself)
		return;
	case SDL_EVENT_DID_ENTER_BACKGROUND:
		pbwin::SetAppActive(false);
		return;
	case SDL_EVENT_WINDOW_MINIMIZED:
		pbwin::SetMinimized(true);
		if (!m_opt.pauseInBackground) pbwin::SetAppActive(false);   // nobody can see the clock run
		return;
	case SDL_EVENT_WINDOW_RESTORED:
	case SDL_EVENT_WINDOW_MAXIMIZED:
		pbwin::SetMinimized(false);
		if (!m_opt.pauseInBackground) pbwin::SetAppActive(true);
		return;
	case SDL_EVENT_QUIT:
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		pbwin::RequestClose();
		return;
	case SDL_EVENT_TERMINATING:
		if (m_opt.onTerminating) m_opt.onTerminating();
		return;
	case SDL_EVENT_LOW_MEMORY:
		if (m_opt.onLowMemory) m_opt.onLowMemory();
		return;
	case SDL_EVENT_WINDOW_RESIZED:
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
	case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
		UpdateGeometryFromWindow();
		Redraw();
		return;
	case SDL_EVENT_RENDER_TARGETS_RESET:
	case SDL_EVENT_RENDER_DEVICE_RESET:
		RestoreRenderer(false);
		return;
	case SDL_EVENT_RENDER_DEVICE_LOST:
		RestoreRenderer(true);
		return;
	case SDL_EVENT_WINDOW_EXPOSED:
		Redraw();
		return;
	default:
		return;
	}
}

// ---------------------------------------------------------------- pbwin::Platform

uint64_t Backend::NowMs() { return SDL_GetTicks(); }
void Backend::Sleep(uint32_t ms) { SDL_Delay(ms); }

void Backend::Pump()
{
	SDL_Event e;
	while (SDL_PollEvent(&e)) HandleEvent(e);
	const uint64_t now = NowMs();
	m_touch.Tick(now);
	if (m_againLeft > 0 && now >= m_againAt) {
		m_againLeft--;
		m_againAt = now + 150;
		Redraw();
	}
}

// Back in front: Android gives the app a new, empty surface, and a screen that stands still draws nothing by itself, so the player saw black until the
// first tap. The surface may come later than the event: the picture is shown at once and ten times more, 150 ms apart.
void Backend::ShowAgain()
{
	m_againLeft = 10;
	m_againAt = NowMs() + 150;
	Redraw();
}

void Backend::Wait(uint32_t timeoutMs)
{
	EndHold();
	Sint32 t = timeoutMs == pbwin::INFINITE ? -1 : (Sint32)std::min<uint32_t>(timeoutMs, 0x7fffffff);
#ifdef __ANDROID__   // SDL's timed wait kept a whole core busy on a OnePlus 6T (4 ms at a time, the game's idle pass): a plain sleep; an input waits 4 ms at most
	if (t > 0 && t <= 20) {
		SDL_Delay((Uint32)t);
		return;
	}
#endif
	SDL_WaitEventTimeout(nullptr, t);
}

void Backend::Wake()
{
	SDL_Event e;
	SDL_zero(e);
	e.type = m_wakeEvent;
	SDL_PushEvent(&e);
}

uint32_t Backend::NextDeadline()
{
	uint32_t d = m_touch.NextDeadline(NowMs());
	return d == UINT32_MAX ? pbwin::INFINITE : d;
}

void Backend::Present(const pb::Surface &screen, const pb::Rect &dirty)
{
	if (!m_renderer && m_ownWindow) RestoreRenderer(true);   // a lost device that could not be opened again: once more
	m_holdDrawn++;
	if (Upload(screen, dirty)) Redraw();
}

// SNP1 (the owner, 2026-12-25): a new screen used to come in parts: the game's picture, the wood beside it, its buttons, the HD pictures one by one. Now the
// picture before it stays until the game has been idle for three turns and all HD pictures that are seen are there. An animation that draws without ever being
// idle is let through after a few steps, and nothing is held longer than Options::wholeScenes. The title (no screen yet) comes in two steps with the loading of
// the game between them: its second one is the whole.
bool Backend::Holding()
{
	if (!m_opt.wholeScenes || !m_wide || m_movieW) { m_holdFrom = 0; return false; }
	const auto scene = pb::housing::Scene();
	if (scene != m_scene) {
		m_scene = scene;
		m_holdFrom = NowMs();
		m_holdDrawn = 1;
		m_holdQuiet = 0;
	}
	if (m_holdFrom && (NowMs() - m_holdFrom >= m_opt.wholeScenes || (m_holdDrawn >= (scene.first > 0 ? 24 : 2) && (scene.first <= 0 || !WideHdWanted())))) m_holdFrom = 0;
	return m_holdFrom != 0;
}

void Backend::EndHold()
{
	// the main menu stands complete and nobody has done anything yet: what the first screen after it would have to wait for
	if (!m_holdFrom && m_opt.wholeScenes && m_wide && !m_movieW && ++m_still > 25 && !m_touch.Active() && !WideHdWanted()) {
		if (m_still == 26) WideHdAhead();
		else if (!m_ahead && m_scene.first == 100) m_ahead = !m_wide->h.Ahead();
	}
	if (!m_holdFrom) return;
	if (pb::housing::Scene() == m_scene && NowMs() - m_holdFrom < m_opt.wholeScenes && (++m_holdQuiet < 3 || WideHdWanted())) return;
	m_holdFrom = 0;
	m_scene = pb::housing::Scene();
	Redraw();
}

bool Backend::Upload(const pb::Surface &screen, const pb::Rect &dirty)
{
	if (!m_renderer || !screen.HasPixels()) return false;
	int fw = screen.Width(), fh = screen.Height();
	pb::Rect want = dirty;
	if (fw != m_frameW || fh != m_frameH) SetGeometry(m_winW, m_winH, m_pixW, m_pixH);
	if (!m_texture) {
		m_texture = NewTexture(m_renderer, SDL_PIXELFORMAT_XRGB1555, SDL_TEXTUREACCESS_STREAMING, fw, fh);
		if (!m_texture) return false;
		SDL_SetTextureBlendMode(m_texture, SDL_BLENDMODE_NONE);
		want = pb::Rect{0, 0, fw, fh};   // a new texture holds nothing yet
		if (m_wide) std::fill(m_wide->inTexture.begin(), m_wide->inTexture.end(), (uint16_t)0xffff);
	}
	pb::Rect d = pb::RectIntersect(want, pb::Rect{0, 0, fw, fh});
	if (!pb::RectEmpty(d)) {
		SDL_Rect r{d.left, d.top, d.right - d.left, d.bottom - d.top};
		const uint8_t *row0 = screen.Lock();
		int pitch = screen.Pitch();
		if (WideSends() && screen.Depth() == 16) {              // (LST2: once a picture is enough, and without the texts: WideText)
		} else if (pitch > 0) {
			PutTexture(m_texture, &r, row0 + (size_t)d.top * pitch + (size_t)d.left * 2, pitch);
		} else {   // bottom-up rows: copy them into order
			std::vector<uint8_t> tmp((size_t)r.w * 2 * r.h);
			for (int y = 0; y < r.h; y++)
				std::copy_n(row0 + (ptrdiff_t)(d.top + y) * pitch + d.left * 2, (size_t)r.w * 2, tmp.data() + (size_t)y * r.w * 2);
			PutTexture(m_texture, &r, tmp.data(), r.w * 2);
		}
	}
	if (m_wide) {
		if (!pb::RectEmpty(d) && screen.Depth() == 16)            // (HDU1)
			WideShown(SDL_Rect{d.left, d.top, d.right - d.left, d.bottom - d.top}, reinterpret_cast<const uint16_t *>(screen.Lock() + (ptrdiff_t)d.top * screen.Pitch() + d.left * 2), screen.Pitch() / 2, !WideSends());
		WideHideMenu();
		WideCovers(screen, d, false);
		WideSeeArrows(screen);
		WideCarry(screen);
	}
	return true;
}

// APP1 (docs/REVIEW_2026-12-23.md 2.4): the graphics device was reset (a sleep, a driver update, a mode switch) or is gone: the texture's
// pixels are lost. A new texture (and for a lost device a new renderer) gets the whole frame again.
void Backend::RestoreRenderer(bool newRenderer)
{
	WideDropTextures();
	if (m_movieTexture) SDL_DestroyTexture(m_movieTexture);
	m_movieTexture = nullptr;
	if (m_texture) SDL_DestroyTexture(m_texture);
	m_texture = nullptr;
	if (newRenderer && m_ownWindow && m_window) {
		if (m_renderer) SDL_DestroyRenderer(m_renderer);
		m_renderer = SDL_CreateRenderer(m_window, nullptr);
		if (m_renderer) UpdateGeometryFromWindow();
	}
	const pb::Surface &s = pbwin::Screen();
	if (Upload(s, pb::Rect{0, 0, s.Width(), s.Height()})) Redraw();
}

bool Backend::IsFullscreen() const
{
	return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void Backend::SetFullscreen(bool on)
{
	if (m_window) SDL_SetWindowFullscreen(m_window, on);   // the desktop's own mode, no switch; the size event follows
}

void Backend::Redraw()
{
	if (!m_renderer || !m_texture) return;
	m_redraws++;
	m_still = 0;
	if (m_wide) { m_wide->zoomDraw = false; WideText(); }
	if (Holding()) { WideSharpNow(); return; }                 // (the HD pictures are ordered all the same)
	SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
	SDL_RenderClear(m_renderer);
	bool nearest = m_view.integer || !m_opt.smoothWhenNotInteger;
	for (bool field : {false, true}) {                         // (PAN1: the whole picture, then over it its field, enlarged)
		if (field && m_zoom <= 1) break;
		const pb::Viewport &look = field ? m_zoomed : m_view;
		SDL_SetTextureScaleMode(m_texture, nearest && !field ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
		const SDL_FRect dst{(float)look.x, (float)look.y, (float)look.w, (float)look.h};
		if (field) WideClip(true);
		SDL_RenderTexture(m_renderer, m_texture, nullptr, &dst);
		if (m_wide) { WideSharp(field); WideLetters(nullptr, field); }
		if (field) WideClip(false);
	}
	if (m_movieW) DrawMovie(nearest);
	if (m_wide) WideDraw();
	pb::cost::now.pictures++;
	pb::cost::Span took(pb::cost::now.window);
	SDL_RenderPresent(m_renderer);
	if (const auto scene = pb::housing::Scene(); m_wide && scene != m_seenScene) {
		m_seenScene = scene;
		m_firsts++;
		if (WideHdWanted()) m_firstsInParts++;
	}
}

// ---------------------------------------------------------------- VID1: the movie (docs/PORT_VIDEO.md)
void Backend::ShowMovie(const std::vector<uint32_t> &xrgb, int w, int h, const pb::Rect &place)
{
	if (w < 1 || h < 1 || xrgb.size() < (size_t)w * h) return;
	if (m_movieTexture && (w != m_movieW || h != m_movieH)) {
		SDL_DestroyTexture(m_movieTexture);
		m_movieTexture = nullptr;
	}
	m_movie = xrgb;
	m_movieW = w;
	m_movieH = h;
	m_moviePlace = place;
	if (m_movieTexture) PutTexture(m_movieTexture, nullptr, m_movie.data(), w * 4);
	Redraw();
}

void Backend::HideMovie()
{
	if (!m_movieW) return;
	if (m_movieTexture) SDL_DestroyTexture(m_movieTexture);
	m_movieTexture = nullptr;
	m_movie.clear();
	m_movieW = m_movieH = 0;
	Redraw();
}

void Backend::DrawMovie(bool nearest)
{
	if (!m_movieTexture) {
		m_movieTexture = NewTexture(m_renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, m_movieW, m_movieH);
		if (!m_movieTexture) return;
		SDL_SetTextureBlendMode(m_movieTexture, SDL_BLENDMODE_NONE);
		PutTexture(m_movieTexture, nullptr, m_movie.data(), m_movieW * 4);
	}
	auto toOutput = [this](const pb::Rect &r) {
		const float kx = (float)m_view.w / (float)m_frameW, ky = (float)m_view.h / (float)m_frameH;
		return SDL_FRect{(float)m_view.x + (float)r.left * kx, (float)m_view.y + (float)r.top * ky, (float)(r.right - r.left) * kx, (float)(r.bottom - r.top) * ky};
	};
	const pb::Rect &p = m_moviePlace;
	bool same = p.right - p.left == m_movieW && p.bottom - p.top == m_movieH;
	SDL_SetTextureScaleMode(m_movieTexture, nearest && same ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
	SDL_FRect dst = toOutput(p);
	SDL_RenderTexture(m_renderer, m_movieTexture, nullptr, &dst);
	if (!m_covers) return;
	for (const pb::Rect &c : m_covers()) {   // the frame again where a dialog lies over the movie
		pb::Rect r = pb::RectIntersect(c, pb::Rect{0, 0, m_frameW, m_frameH});
		if (pb::RectEmpty(r) || pb::RectEmpty(pb::RectIntersect(r, p))) continue;
		SDL_FRect from{(float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top)}, to = toOutput(r);
		SDL_RenderTexture(m_renderer, m_texture, &from, &to);
		if (m_wide) WideLetters(&r);
	}
}

// APP1: the game's cursors (arrow 0x6d, wait 0x73, I-beam 0x74, the puzzle cursors) from Options::cursors, as large as the frame is
// drawn; an id that is not among them (or no set) shows the system's arrow
void Backend::CursorChanged(int id, bool visible)
{
	m_cursorId = id;
	m_cursorVisible = visible;
	ApplyCursor();
	if (visible || (m_wide && m_wide->over)) SDL_ShowCursor();
	else SDL_HideCursor();
}

double Backend::CursorScale() const
{
	if (m_frameW <= 0 || m_view.w <= 0 || m_pixW <= 0) return 1;
	return (double)m_view.w / m_frameW * m_winW / m_pixW;   // SDL takes cursors in window units
}

void Backend::DropCursors()
{
	if (m_cursorCache.empty()) return;
	SDL_SetCursor(SDL_GetDefaultCursor());
	for (auto &c : m_cursorCache)
		if (c.second) SDL_DestroyCursor(c.second);
	m_cursorCache.clear();
}

void Backend::ApplyCursor()
{
	double scale = CursorScale();
	if (std::fabs(scale - m_cursorCacheScale) >= 0.01) DropCursors();
	m_cursorCacheScale = scale;
	const int id = m_wide && m_wide->over && m_cursorId != 0x73 ? 0x6d : m_cursorId;   // (over the housing the arrow; the hourglass stays one)
	const pb::CursorImage *img = m_opt.cursors ? m_opt.cursors->Get(id) : nullptr;
	if (!img) {
		SDL_SetCursor(SDL_GetDefaultCursor());
		return;
	}
	auto it = m_cursorCache.find(id);
	if (it == m_cursorCache.end()) {
		pb::CursorImage c = pb::ScaleCursor(*img, scale);
		SDL_Cursor *cur = nullptr;
		if (SDL_Surface *s = SDL_CreateSurfaceFrom(c.w, c.h, SDL_PIXELFORMAT_ARGB8888, c.argb.data(), c.w * 4)) {
			cur = SDL_CreateColorCursor(s, c.hotX, c.hotY);
			SDL_DestroySurface(s);
		}
		it = m_cursorCache.emplace(id, cur).first;   // (null: the system refused it, the arrow is shown)
	}
	SDL_SetCursor(it->second ? it->second : SDL_GetDefaultCursor());
}

void Backend::MouseCaptureChanged(bool captured)
{
	SDL_CaptureMouse(captured);   // moves outside the window keep coming while the game holds the capture
}

void Backend::WarpMouse(int x, int y)
{
	if (!m_window) return;
	double wx, wy;
	const pb::Viewport &v = LookOf(x, y);
	pb::FrameToWindow(v, m_frameW, m_frameH, x, y, &wx, &wy);
	if (&v == &m_zoomed) {                                     // (what is not seen: the nearest place that is)
		const SDL_Rect f = FieldSeen();
		wx = std::min(std::max(wx, (double)f.x), f.x + f.w - 1.0);
		wy = std::min(std::max(wy, (double)f.y), f.y + f.h - 1.0);
	}
	if (m_pixW > 0) wx = wx * m_winW / m_pixW;
	if (m_pixH > 0) wy = wy * m_winH / m_pixH;
	SDL_WarpMouseInWindow(m_window, (float)wx, (float)wy);
}

void Backend::Minimize()
{
	if (m_window) SDL_MinimizeWindow(m_window);
}

void Backend::TextInputWanted(bool on)
{
	m_textWanted = on;
	if (!m_window) return;
	bool want = on || m_opt.textInputAlways;
	if (want == m_textOn) return;
	m_textOn = want;
	if (want) {
#ifdef SDL_PLATFORM_ANDROID   // (TCH2: a name is typed: no correction, no suggestions; what was corrected would come as deletions the game does not know)
		const SDL_PropertiesID p = SDL_CreateProperties();
		SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
		SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
		SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, 0x1 | 0x2000 | 0x80000);   // TYPE_CLASS_TEXT, CAP_WORDS, NO_SUGGESTIONS
		SDL_StartTextInputWithProperties(m_window, p);
		SDL_DestroyProperties(p);
#else
		SDL_StartTextInput(m_window);
#endif
	} else SDL_StopTextInput(m_window);
}

bool CanShowWindows()
{
	const char *d = SDL_GetCurrentVideoDriver();
	if (!d) {   // before SDL_Init, or after it failed: what the user asked for
		const char *want = SDL_GetHint(SDL_HINT_VIDEO_DRIVER);
		return !want || (!std::strstr(want, "dummy") && !std::strstr(want, "offscreen"));
	}
	return std::strcmp(d, "dummy") && std::strcmp(d, "offscreen");
}

void ShowNotice(const std::string &title, const std::string &text)
{
	std::fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str());
	if (CanShowWindows()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr);
}

int Backend::MessageBox(const std::string &text, const std::string &caption, pbwin::UINT type)
{
	std::string t = pb::Cp1252ToUtf8(text), c = pb::Cp1252ToUtf8(caption);
	SDL_MessageBoxButtonData buttons[2];
	int n = 0;
	if ((type & 0xf) == pbwin::MB_OKCANCEL) {
		buttons[0] = SDL_MessageBoxButtonData{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, pbwin::IDOK, "OK"};
		buttons[1] = SDL_MessageBoxButtonData{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, pbwin::IDCANCEL, "Cancel"};
		n = 2;
	} else if ((type & 0xf) == pbwin::MB_YESNO) {
		buttons[0] = SDL_MessageBoxButtonData{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, pbwin::IDYES, "Yes"};
		buttons[1] = SDL_MessageBoxButtonData{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, pbwin::IDNO, "No"};
		n = 2;
	} else {
		buttons[0] = SDL_MessageBoxButtonData{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, pbwin::IDOK, "OK"};
		n = 1;
	}
	SDL_MessageBoxData data;
	SDL_zero(data);
	data.flags = SDL_MESSAGEBOX_INFORMATION;
	data.window = m_window;
	data.title = c.c_str();
	data.message = t.c_str();
	data.numbuttons = n;
	data.buttons = buttons;
	int id = buttons[0].buttonID;
	if (!CanShowWindows()) {
		std::fprintf(stderr, "message box: %s: %s -> %d\n", c.c_str(), t.c_str(), id);
		return id;
	}
	if (!SDL_ShowMessageBox(&data, &id)) return buttons[0].buttonID;
	return id;
}

} // namespace pbsdl
