// sprite.cpp -- NSprite::CSprite, NSprite::CCompositeSprite and the sprite layer (src_tu/tu128_sprite.cpp TU 128; SR).
#include "pb/sprite.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pb {

// x87 `fcomp; fnstsw; test ah, 40h` (equal) is also true for an unordered (NaN) compare; C++ == is not
static inline bool X87Equal(float a, float b) { return a == b || std::isnan(a) || std::isnan(b); }
// x87 `fcomp; test ah, 1` (st0 below the operand) is also true for an unordered compare
static inline bool X87Below(double a, double b) { return a < b || std::isnan(a) || std::isnan(b); }

// float -> int as _ftol 0x535f0c: truncation toward zero (64-bit result, low 32 bits used)
static inline int FtoL(double v) { return (int)(int64_t)v; }

// ------------------------------------------------------------------ Sprite

Sprite::Sprite() = default;   // 0x50b540: everything zero, flags 1

Sprite::~Sprite()   // 0x50b5e0
{
	// ORIGINAL BEHAVIOUR kept: Destroy frees the pixels of the SHARED data block, so other holders of the same image
	// (SetSurface, operator=) are left without pixels (SR 2.1 says otherwise; the matched source calls Destroy)
	if (img.HasPixels()) img.Destroy();
	callback = nullptr;
	arg = 0;
}

Sprite &Sprite::operator=(const Sprite &o)   // 0x50b660
{
	if (this == &o) return *this;
	x = o.x;
	y = o.x;   // ORIGINAL BUG kept (PORT_REQUIREMENTS 7 #49): y is copied from x
	xPrev = o.xPrev;
	yPrev = o.yPrev;
	active = o.active;
	vx = o.vx;
	vy = o.vy;
	clock = o.clock;
	width = o.width;
	height = o.height;
	callback = o.callback;
	arg = o.arg;
	flags = o.flags;
	if (o.img.HasPixels())
		img = o.img;   // shared (the original also took one reference too many: the block is never freed)
	else
		img.Destroy();
	return *this;
}

bool Sprite::SetSurface(Surface *p)   // 0x50b6f0
{
	if (p && p->HasPixels()) {
		img = *p;
		width = p->Width();
		height = p->Height();
		return true;
	}
	return false;
}

bool Sprite::Load(const std::string &name, Directory *dir, ColorRef maskKey)   // 0x50b730
{
	if (img.HasPixels()) img.Destroy();
	if (img.Load(name, dir, 0, 0, 1)) {
		width = img.Width();
		height = img.Height();
		if (maskKey == 0 || img.BuildMask(maskKey)) return true;
		img.Destroy();
	}
	return false;
}

bool Sprite::LoadWithAlpha(const std::string &name, const std::string &alphaName, Directory *dir)   // 0x50b7a0
{
	if (img.HasPixels()) img.Destroy();
	if (alpha.HasPixels()) alpha.Destroy();
	if (img.Load(name, dir, 0, 0, 1)) {
		width = img.Width();
		height = img.Height();
		if (alpha.Load(alphaName, dir, 0, 0, 1)) return true;
	}
	if (img.HasPixels()) img.Destroy();
	width = 0;
	height = 0;
	return false;
}

bool Sprite::Unload()   // 0x50b840
{
	img.Destroy();
	callback = nullptr;
	arg = 0;
	return true;
}

bool Sprite::Update(float t)   // 0x50b860
{
	if ((!img.HasPixels() && callback == nullptr) || !active)
		return false;
	if (!X87Equal(vx, 0.0f) || !X87Equal(vy, 0.0f)) {
		if (X87Equal(clock, 0.0f))
			clock = t;
		xPrev = x;
		yPrev = y;
		double dt = (double)t - (double)clock;    // stays in a register (0x50b8c8)
		clock = t;
		x = (float)(dt * (double)vx + (double)x);
		y = (float)(dt * (double)vy + (double)y);
		flags |= kSprMoved;
	}
	return true;
}

bool Sprite::Draw(Surface *s, int ox, int oy)   // 0x50b8f0
{
	if ((img.HasPixels() || callback) && s && active) {
		int dx = FtoL(x) - ox, dy = FtoL(y) - oy;
		if (img.HasPixels()) {
			if (alpha.HasPixels()) {
				if (!s->AlphaBlend(dx, dy, width, height, &img, &alpha, 0, 0, -1, -1)) return false;
			} else {
				if (!s->BitBlt(dx, dy, width, height, &img, 0, 0, kRopSrcCopy)) return false;
			}
		}
		if (callback) callback(*s, nullptr, dx, dy, arg);
		return true;
	}
	return false;
}

bool Sprite::DrawToDC(Surface &dc, const Rect *clip)   // 0x50ba00
{
	if ((!img.HasPixels() && callback == nullptr) || !active) return false;
	if (img.HasPixels()) {
		if (!BltToSurface(dc, FtoL(x), FtoL(y), width, height, &img, 0, 0, clip)) return false;
	}
	if (callback) callback(dc, clip, FtoL(x), FtoL(y), arg);
	return true;
}

bool Sprite::GetPosition(float *a, float *b) const   // 0x50ba90
{
	if (a && b) { *a = x; *b = y; return true; }
	return false;
}

Rect Sprite::GetRect() const   // 0x50bac0
{
	Rect r;
	r.top = FtoL(y);
	r.bottom = r.top + height;
	r.left = FtoL(x);
	r.right = width + r.left;
	return r;
}

Rect Sprite::GetPrevRect() const   // 0x50bb00
{
	Rect r;
	r.top = FtoL(yPrev);
	r.bottom = r.top + height;
	r.left = FtoL(xPrev);
	r.right = r.left + width;
	return r;
}

Rect Sprite::GetUnionRect() const   // 0x50bb40
{
	Rect r;
	int a = FtoL(yPrev), b = FtoL(y);
	r.top = a < b ? a : b;
	r.bottom = (a > b ? a : b) + height;
	int c = FtoL(xPrev), d = FtoL(x);
	r.left = c < d ? c : d;
	r.right = (c > d ? c : d) + width;
	return r;
}

bool Sprite::SetVelocity(float a, float b)   // 0x50bbb0
{
	vx = a;
	vy = b;
	if (X87Equal(a, 0.0f) && X87Equal(b, 0.0f)) clock = 0;
	return true;
}

bool Sprite::GetVelocity(float *a, float *b) const   // 0x50bbf0
{
	if (a && b) { *a = vx; *b = vy; return true; }
	return false;
}

bool Sprite::ResetClock()   // 0x50bc20
{
	clock = 0;
	return true;
}

bool Sprite::DrawToDCFrom(Surface &dc, const Rect *clip, int a, int b)   // 0x50bc30
{
	if ((!img.HasPixels() && callback == nullptr) || !active) return false;
	if (img.HasPixels()) {
		if (!BltToSurface(dc, FtoL(x), FtoL(y), width, height, &img, b, a, clip)) return false;
	}
	if (callback) callback(dc, clip, FtoL(x), FtoL(y), arg);
	return true;
}

bool Sprite::DrawRegion(Surface *dst, int ys, int xs, int ox, int oy)   // 0x50bce0
{
	if ((!img.HasPixels() && callback == nullptr) || dst == nullptr || !active) return false;
	int dx = FtoL(x) - ox, dy = FtoL(y) - oy;
	if (img.HasPixels()) {
		if (alpha.HasPixels()) {
			if (!dst->AlphaBlend(dx, dy, width, height, &img, &alpha, xs, ys, -1, -1)) return false;
		} else {
			if (!dst->BitBlt(dx, dy, width, height, &img, xs, ys, kRopSrcCopy)) return false;
		}
	}
	if (callback) callback(*dst, nullptr, dx, dy, arg);
	return true;
}

bool Sprite::SetPosition(float a, float b)   // 0x4ccee0
{
	if (!active) {
		xPrev = a;
		yPrev = b;
		active = true;
	} else {
		xPrev = x;
		yPrev = y;
	}
	x = a;
	y = b;
	flags |= kSprMoved;
	return true;
}

// ------------------------------------------------------------------ CompositeSprite

CompositeSprite::CompositeSprite()   // 0x50be10
{
	ResetAnimation();
}

void CompositeSprite::ResetAnimation()   // 0x50bdf0
{
	loop = true;
	frame = 0;
	frames = 0;
	first = 0;
	last = 0;
	rate = 0;
	period = 0;
	animClock = 0;
}

bool CompositeSprite::LoadStrip(const std::string &name, int nframes, int w, Directory *dir, ColorRef maskKey)   // 0x50be60
{
	ResetAnimation();
	if (Load(name, dir, maskKey)) {
		frames = nframes;
		width = w;
		return true;
	}
	return false;
}

bool CompositeSprite::LoadStripWithAlpha(const std::string &name, const std::string &alphaName, int nframes, int w,
	Directory *dir)   // 0x50bea0
{
	ResetAnimation();
	if (LoadWithAlpha(name, alphaName, dir)) {
		frames = nframes;
		width = w;
		return true;
	}
	return false;
}

bool CompositeSprite::SetStripSurface(Surface *p, int nframes, int w)   // 0x50bee0
{
	ResetAnimation();
	if (SetSurface(p)) {
		frames = nframes;
		width = w;
		return true;
	}
	return false;
}

bool CompositeSprite::Update(float t)   // 0x50bf20
{
	if (X87Equal(animClock, 0.0f)) animClock = t;
	if (first != last && X87Below((double)period + (double)animClock, (double)t)) {
		double d = (double)t - (double)animClock;            // register
		uint32_t n = (uint32_t)(int64_t)(d / (double)period);   // _ftol, low 32 bits, used unsigned
		animClock = (float)((double)t - (d - (double)n * (double)period));
		uint32_t &c = reinterpret_cast<uint32_t &>(frame);
		if (!loop && c + n > last) {
			c = last;
		} else {
			for (; n > 0; n--) {
				if (c == last) c = first;
				else c++;
			}
		}
	}
	return Sprite::Update(t);
}

bool CompositeSprite::DrawTo(Surface *p)   // 0x50bfd0
{
	if (!p) return false;
	return DrawRegionNoOrigin(p, 0, frame * width);
}

bool CompositeSprite::Draw(Surface *p, int a, int b)   // 0x50bff0
{
	if (!p) return false;
	return DrawRegion(p, 0, frame * width, a, b);
}

bool CompositeSprite::DrawToDC(Surface &dc, const Rect *clip)   // 0x50c020
{
	return DrawToDCFrom(dc, clip, 0, frame * width);
}

bool CompositeSprite::SetFrameRate(float a)   // 0x50c050
{
	if (X87Below((double)a, 0.0)) return false;   // negative rates refused
	period = (float)(1.0 / (double)a);             // 0 gives an infinite period: the animation stands still
	rate = a;
	return true;
}

bool CompositeSprite::ResetClock()   // 0x50c0a0
{
	animClock = 0;
	return Sprite::ResetClock();
}

// ------------------------------------------------------------------ SpriteLayer

SpriteLayer::~SpriteLayer()   // 0x50c130
{
	if (background.HasPixels()) background.Destroy();
}

bool SpriteLayer::SetBackground(Surface *p)   // 0x50c220
{
	if (p) background = *p;
	return true;
}

bool SpriteLayer::AddSprite(Sprite *s, float z)   // 0x50c250
{
	if (!s) return false;
	s->flags |= kSprMoved;
	auto it = sprites.begin();
	while (it != sprites.end() && z < it->z)
		++it;
	sprites.insert(it, ZEnt{z, s});
	return true;
}

bool SpriteLayer::SetSpriteZ(Sprite *a, float z)   // 0x50c2f0
{
	if (!a) return false;
	if (RemoveSprite(a)) return AddSprite(a, z);
	return false;
}

float SpriteLayer::GetSpriteZ(Sprite *s) const   // 0x50c330
{
	if (!s) return 0.0f;
	for (const ZEnt &e : sprites)
		if (e.s == s) return e.z;
	return -1.0f;
}

bool SpriteLayer::RemoveSprite(Sprite *s)   // 0x50c370
{
	if (!s) return false;
	for (auto it = sprites.begin(); it != sprites.end(); ++it)
		if (it->s == s) {
			sprites.erase(it);
			return true;
		}
	return false;
}

bool SpriteLayer::RemoveAll()   // 0x50c3d0
{
	sprites.clear();
	return true;
}

// the rectangle the Dirty removals queue: (int)x, (int)y, (int)(w + x), (int)(h + y) with the sums in a register
static Rect RemovalRect(const Sprite &s)
{
	float x, y;
	s.GetPosition(&x, &y);
	Rect r;
	r.left = FtoL(x);
	r.top = FtoL(y);
	r.right = FtoL((double)(uint32_t)s.width + (double)x);
	r.bottom = FtoL((double)(uint32_t)s.height + (double)y);
	return r;
}

bool SpriteLayer::RemoveSpriteDirty(Sprite *s)   // 0x50c420
{
	if (!s) return false;
	for (auto it = sprites.begin(); it != sprites.end(); ++it)
		if (it->s == s) {
			pending.push_back(RemovalRect(*it->s));
			sprites.erase(it);
			return true;
		}
	return false;
}

bool SpriteLayer::RemoveAllDirty()   // 0x50c530
{
	for (const ZEnt &e : sprites)
		pending.push_back(RemovalRect(*e.s));
	sprites.clear();
	return true;
}

bool SpriteLayer::DrawAll(Surface *dst)   // 0x50c620
{
	if (!dst) return false;
	if (background.HasPixels()) {
		if (!dst->BitBlt(0, 0, background.Width(), background.Height(), &background, 0, 0, kRopSrcCopy))
			return false;
	}
	for (const ZEnt &e : sprites)
		if (!e.s->IsHidden())
			if (!e.s->DrawTo(dst)) return false;
	return true;
}

bool SpriteLayer::DrawAllToDC(Surface &dc, const Rect *clip)   // 0x50c6a0
{
	if (background.HasPixels())
		BltToSurface(dc, 0, 0, background.Width(), background.Height(), &background, 0, 0, clip);
	for (const ZEnt &e : sprites)
		if (!e.s->IsHidden())
			if (!e.s->DrawToDC(dc, clip)) return false;
	return true;
}

Sprite *SpriteLayer::HitTest(int x, int y) const   // 0x50c730
{
	// back to front: the last sprite in the list (lowest z) is in front
	for (auto it = sprites.rbegin(); it != sprites.rend(); ++it) {
		Sprite *o = it->s;
		if (o->IsHidden()) continue;
		float fx = (float)x, fy = (float)y;
		// the int is compared before rounding (fild + fcomp), the float copy is used afterwards
		if (X87Below((double)x, (double)o->x)) continue;
		if (X87Below((double)y, (double)o->y)) continue;
		double rx = (double)(uint32_t)o->width + (double)o->x;
		if (X87Below(rx, (double)fx) || rx == (double)fx) continue;
		double ry = (double)(uint32_t)o->height + (double)o->y;
		if (X87Below(ry, (double)fy) || ry == (double)fy) continue;
		// The test reads the sprite image's MASK surface (exe 0x50c7ec: the data block's first field), not the colour
		// image: without a mask the whole rectangle hits; a mask bit 0 (opaque) hits, 1 (transparent) does not.
		// (SR 2.4 / PORT_REQUIREMENTS 6.1 say "zeroed colour pixels do not hit"; the exe says otherwise.)
		Surface *m = o->img.Mask();
		if (!m) return o;
		int iy = FtoL((double)fy - (double)o->y);
		uint32_t ix = (uint32_t)FtoL((double)fx - (double)o->x);
		switch (m->Depth()) {
		case 1: case 4: case 8: case 16: case 24: break;
		default: return o;   // other depths hit
		}
		// PORT: a mask without pixels was read through a null pointer in the original
		if (!m->HasPixels()) return o;
		if (m->RawPixel(ix, iy) == 0) return o;
	}
	return nullptr;
}

static inline bool Bit(uint32_t f, int b) { return (f >> b) & 1; }

bool SpriteLayer::BuildRegion(float t)
{
	region.clear();
	regionValid = false;
	for (const ZEnt &e : sprites) {
		if (!e.s->Update(t)) return false;
		if (e.s->width == 0 || e.s->height == 0) e.s->flags |= kSprSkip;
	}
	for (const ZEnt &e : sprites) {
		Sprite *s = e.s;
		uint32_t f = s->flags;
		if (Bit(f, 5) || Bit(f, 4)) continue;
		if (Bit(f, 3)) {
			region.push_back(s->GetRect());
			s->flags |= kSprSkip;
		} else if (Bit(f, 2)) {
			region.push_back(s->GetRect());
			region.push_back(s->GetPrevRect());
		} else if (Bit(f, 1)) {
			region.push_back(s->GetRect());
		}
	}
	while (!pending.empty()) {
		region.push_back(pending.front());
		pending.pop_front();
	}
	// empty rectangles add nothing to a Win32 region
	region.erase(std::remove_if(region.begin(), region.end(),
		[](const Rect &r) { return r.right <= r.left || r.bottom <= r.top; }), region.end());
	regionValid = true;
	return true;
}

const std::vector<Rect> *SpriteLayer::Paint(Surface &dc, float t, const std::vector<Rect> *clip)   // 0x50c980
{
	if (!BuildRegion(t)) return nullptr;
	// the drawing clip = old clip AND region, done rectangle by rectangle
	std::vector<Rect> parts;
	for (const Rect &r : region) {
		if (!clip) { parts.push_back(r); continue; }
		for (const Rect &c : *clip) {
			Rect q{std::max(r.left, c.left), std::max(r.top, c.top), std::min(r.right, c.right), std::min(r.bottom, c.bottom)};
			if (q.left < q.right && q.top < q.bottom) parts.push_back(q);
		}
	}
	for (const Rect &part : parts) {
		if (background.HasPixels())
			BltToSurface(dc, 0, 0, background.Width(), background.Height(), &background, 0, 0, &part);
		for (const ZEnt &e : sprites) {
			Sprite *s = e.s;
			if (!Bit(s->flags, 4) && !Bit(s->flags, 5))
				if (!s->DrawToDC(dc, &part)) return nullptr;
		}
	}
	for (const ZEnt &e : sprites)
		e.s->flags &= ~(uint32_t)(kSprMoved | kSprErase | kSprSkip);
	return &region;
}

const std::vector<Rect> *SpriteLayer::UpdateRegion(float t)   // 0x50cd30
{
	if (!BuildRegion(t)) return nullptr;
	for (const ZEnt &e : sprites)
		e.s->flags &= ~(uint32_t)(kSprMoved | kSprErase | kSprSkip);
	return &region;
}

} // namespace pb
