// pb/sprite.h -- the 2D sprite engine (src_tu/tu128_sprite.cpp TU 128; docs/understanding/SPRITES_AND_REGIONS.md = SR):
//   Sprite          = NSprite::CSprite (0x48 bytes, vtable 0x58c4d8)
//   CompositeSprite = NSprite::CCompositeSprite (0x68 bytes, vtable 0x58c4fc): a horizontal film strip
//   SpriteLayer     = the z-ordered layer (0x24 bytes, no vtable): Paint / UpdateRegion / DrawAll / HitTest
// Times are seconds as float (GameClock). Positions are floats truncated toward zero when drawn.
// Floating point follows the exe's x87 code (53-bit registers, float stores; addresses in sprite.cpp).
//
// PORT: the original painted layers onto an HDC and built Win32 regions (HRGN) for the dirty area. Here the "DC" is a
// target Surface with an optional clip rectangle, and a region is a list of rectangles (their union is the region;
// the rectangles may overlap). Paint redraws the background and the sprites once per rectangle of the dirty list,
// which gives the same pixels because every pass draws the background first (SR 3, PORT_REQUIREMENTS 6.2).
#ifndef PB_SPRITE_H
#define PB_SPRITE_H
#include "pb/surface.h"

#include <list>
#include <vector>

namespace pb {

class Sprite;
// the owner-draw hook (+0x40, argument +0x44): called after the blit with the drawing position.
// PORT: the original passed an HDC (__fastcall); here the target surface (and its clip rectangle, may be null).
using SpriteCallback = void (*)(Surface &target, const Rect *clip, int x, int y, int arg);

// flag bits of Sprite::flags (+4) as the layer reads them (SR 2.1)
enum : uint32_t { kSprDirty = 2, kSprMoved = 4, kSprErase = 8, kSprHidden = 0x10, kSprSkip = 0x20 };

class Sprite {
public:
	Sprite();                                                     // 0x50b540
	virtual ~Sprite();                                            // 0x50b5e0 (scalar deleting destructor 0x50b5c0)
	Sprite(const Sprite &o) : Sprite() { *this = o; }
	Sprite &operator=(const Sprite &o);                           // 0x50b660 (ORIGINAL BUG kept: y is copied from x)

	virtual bool Update(float t);                                 // slot 1, 0x50b860
	virtual bool DrawToDC(Surface &dc, const Rect *clip);         // slot 2, 0x50ba00
	virtual bool DrawTo(Surface *dst) { return Draw(dst, 0, 0); } // slots 3 / 4, 0x50d160: slot 6 with origin (0, 0)
	virtual bool Draw(Surface *dst, int ox, int oy);              // slot 6, 0x50b8f0
	virtual bool ResetClock();                                    // slot 7, 0x50bc20

	bool SetSurface(Surface *p);                                  // 0x50b6f0 shares a loaded surface
	bool Load(const std::string &name, Directory *dir, ColorRef maskKey);       // 0x50b730 (key 0 = no mask)
	bool LoadWithAlpha(const std::string &name, const std::string &alphaName, Directory *dir);   // 0x50b7a0
	bool Unload();                                                // 0x50b840
	bool GetPosition(float *x, float *y) const;                   // 0x50ba90
	Rect GetRect() const;                                         // 0x50bac0
	Rect GetPrevRect() const;                                     // 0x50bb00
	Rect GetUnionRect() const;                                    // 0x50bb40
	bool SetVelocity(float vx, float vy);                         // 0x50bbb0
	bool GetVelocity(float *vx, float *vy) const;                 // 0x50bbf0
	bool DrawToDCFrom(Surface &dc, const Rect *clip, int a, int b);   // 0x50bc30 (source origin x = b, y = a)
	bool DrawRegion(Surface *dst, int ys, int xs, int ox, int oy);    // 0x50bce0
	bool DrawRegionNoOrigin(Surface *dst, int ys, int xs) { return DrawRegion(dst, ys, xs, 0, 0); }   // 0x50bcc0
	bool SetPosition(float x, float y);                           // 0x4ccee0 (shared with CZSprite; activates the sprite)
	bool IsHidden() const { return (flags >> 4) & 1; }            // 0x478ab0

	uint32_t flags = 1;           // +0x04
	bool active = false;          // +0x08
	int height = 0;               // +0x0c
	int width = 0;                // +0x10 (a strip: the frame width)
	float x = 0, y = 0;           // +0x14 / +0x18
	float xPrev = 0, yPrev = 0;   // +0x1c / +0x20
	float vx = 0, vy = 0;         // +0x24 / +0x28 pixels per second
	float clock = 0;              // +0x2c latched on the first moving Update
	Surface img;                  // +0x30 colour image
	Surface alpha;                // +0x38 8-bit alpha map (LoadWithAlpha), drawn with AlphaBlend
	SpriteCallback callback = nullptr;   // +0x40
	int arg = 0;                  // +0x44
};

class CompositeSprite : public Sprite {
public:
	CompositeSprite();                                            // 0x50be10
	~CompositeSprite() override = default;                        // 0x50be50
	bool Update(float t) override;                                // slot 1, 0x50bf20
	bool DrawToDC(Surface &dc, const Rect *clip) override;        // slot 2, 0x50c020 (the current frame)
	bool DrawTo(Surface *dst) override;                           // slot 4, 0x50bfd0 (slot 3 0x50d180 calls it)
	bool Draw(Surface *dst, int ox, int oy) override;             // slot 6, 0x50bff0
	bool ResetClock() override;                                   // slot 7, 0x50c0a0

	void ResetAnimation();                                        // 0x50bdf0
	bool LoadStrip(const std::string &name, int frames, int w, Directory *dir, ColorRef maskKey);   // 0x50be60
	bool LoadStripWithAlpha(const std::string &name, const std::string &alphaName, int frames, int w, Directory *dir);   // 0x50bea0
	bool SetStripSurface(Surface *p, int frames, int w);          // 0x50bee0
	bool SetFrame(int v) { frame = v; return true; }              // 0x50c040
	bool SetFrameRate(float fps);                                 // 0x50c050
	bool SetFirstFrame(int v) { first = (unsigned)v; return true; }   // 0x50c080
	bool SetLastFrame(int v) { last = (unsigned)v; return true; }     // 0x50c090

	int frame = 0;                // +0x48
	int frames = 0;               // +0x4c
	unsigned first = 0;           // +0x50
	unsigned last = 0;            // +0x54
	float rate = 0;               // +0x58
	float period = 0;             // +0x5c = 1 / rate
	float animClock = 0;          // +0x60
	bool loop = true;             // +0x64
};

class SpriteLayer {
public:
	struct ZEnt { float z; Sprite *s; };
	SpriteLayer() = default;                                      // 0x50c0b0
	~SpriteLayer();                                               // 0x50c130 (destroys the background's pixels)
	bool SetBackground(Surface *p);                               // 0x50c220 (shares)
	bool AddSprite(Sprite *s, float z);                           // 0x50c250
	bool SetSpriteZ(Sprite *s, float z);                          // 0x50c2f0
	float GetSpriteZ(Sprite *s) const;                            // 0x50c330 (0 for null, -1 when absent)
	bool RemoveSprite(Sprite *s);                                 // 0x50c370
	bool RemoveAll();                                             // 0x50c3d0
	bool RemoveSpriteDirty(Sprite *s);                            // 0x50c420
	bool RemoveAllDirty();                                        // 0x50c530
	bool DrawAll(Surface *dst);                                   // 0x50c620
	bool DrawAllToDC(Surface &dc, const Rect *clip = nullptr);    // 0x50c6a0
	Sprite *HitTest(int x, int y) const;                          // 0x50c730
	// 0x50c980: updates every sprite, builds the dirty region, redraws background and sprites under it (intersected
	// with `clip` when given) and returns the region; nullptr on failure (a sprite's Update or draw failed).
	const std::vector<Rect> *Paint(Surface &dc, float t, const std::vector<Rect> *clip = nullptr);
	const std::vector<Rect> *UpdateRegion(float t);               // 0x50cd30

	std::list<ZEnt> sprites;                                      // +0x00 descending z: the last drawn is in front
	std::list<Rect> pending;                                      // +0x0c rectangles queued by the Dirty removals
	Surface background;                                           // +0x18
	std::vector<Rect> region;                                     // +0x20 (an HRGN in the original)
	bool regionValid = false;
private:
	bool BuildRegion(float t);
};

} // namespace pb
#endif
