// outerlayer.cpp -- M30 (PORT-OL): C3DSkinObject, the Outer Layer puzzle (pb/outerlayer.h; src_tu/tu032_3dskin.cpp, tu033_skinwnd.cpp,
// tu034_3dskincfg.cpp, tu136_configuration.cpp, tu137_skinmanip.cpp, tu140_warpmap.cpp, tu128_sprite.cpp, tu138_vecmath.cpp).
// Every function names the exe's address; "PORT:" marks a deviation; "FLOAT:" says which values the exe keeps in an x87 register (53 bits:
// double here) and which it stores (float here).
#include "pb/outerlayer.h"
#include "pb/evlog.h"
#include "pb/multi.h"
#include "pb/surface_gdi.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pb {
namespace ol {

using namespace pbwin;

namespace {
const float kZStep = 0.2f;              // g_005893e8
const float kNinety = 90.0f;            // g_00586178
const POINT kPromptPos{198, 15};        // g_005bb418 (TU 33's (198, 15))
const char *const kCameraFiles[16] = {   // g_005acda4 (.data of the exe: the file names of the camera views; index 0 "")
	"", "Camera1.rtrt", "Camera2.rtrt", "Camera3.rtrt", "Camera4.rtrt", "Camera5.rtrt", "Camera6.rtrt", "Camera7.rtrt", "Camera8.rtrt",
	"Camera9.rtrt", "Camera10.rtrt", "Camera11.rtrt", "Camera12.rtrt", "Camera13.rtrt", "Camera14.rtrt", "Camera15.rtrt"};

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
CButton *FindButton(unsigned key)   // the registry's find 0x468870 + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
bool IsMarker(int16_t u) { return u >= -0x3fff && u <= -0x3ff0; }
int Trunc(double v) { return (int)(int64_t)v; }   // __ftol: toward zero
// CStr::TrimLeft / TrimRight (isspace of the C runtime: space, \t \n \v \f \r)
std::string Trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && (s[a] == ' ' || (s[a] >= 9 && s[a] <= 13))) a++;
	while (b > a && (s[b - 1] == ' ' || (s[b - 1] >= 9 && s[b - 1] <= 13))) b--;
	return s.substr(a, b - a);
}
bool PtIn(const RECT &r, POINT p) { return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom; }   // PtInRect
} // namespace

// ================================================================ the configuration
bool LineSource::Get(std::string &d)   // LineReader::Get (inline, TU 136): the held line first, then the file's next line
{
	if (pending) { pending = false; d = held; return true; }
	if (pos >= lines.size()) return false;
	d = lines[pos++];
	return true;
}

namespace {
// one CConfiguration::LoadStream 0x516350 over a section's option table: SET(key, value) stores a known key's value (atoi / atof)
template <class Set>
bool LoadSection(LineSource &r, const char *section, Set set)
{
	std::string line, raw, sec;
	while (r.Get(raw)) {
		size_t p = line.find(';');              // SOURCE DEFECT of TU 136 kept: the ';' is searched in the PREVIOUS line
		if (p != std::string::npos) line = raw.substr(0, p);
		else line = raw;
		if (line.empty()) continue;
		if (line[0] == '[') {
			size_t e = line.rfind(']');
			if (e == std::string::npos) return false;
			sec = line.substr(1, e - 1);
			if (sec != section) { r.Unget(raw); break; }
			continue;
		}
		size_t eq = line.find('=');
		if (eq == std::string::npos) return false;
		set(Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)));
	}
	return true;
}
int AtoI(const std::string &s) { return std::atoi(s.c_str()); }               // atoi 0x535c95
float AtoF(const std::string &s) { return (float)std::atof(s.c_str()); }      // (float)atof 0x536f8c
} // namespace

bool LoadConfig(LineSource &src, Config &c)   // C3DSkinConfiguration::LoadStream 0x46d090
{
	c.Reset();   // CConfiguration::LoadStream's Reset() is the virtual one: C3DSkinConfiguration::Reset 0x46d050 (every sub-section too)
	if (!LoadSection(src, "3DSkin", [&](const std::string &k, const std::string &v) {
		if (k == "ObjectCount") c.objectCount = AtoI(v);
		else if (k == "SegmentCount") c.segmentCount = AtoI(v);
		else if (k == "Designer") c.designer = AtoI(v);
		else if (k == "PositionSnap") c.positionSnap = AtoF(v);
		else if (k == "Debug") c.debug = AtoI(v);
		else if (k == "DrawManipulators") c.drawManipulators = AtoI(v);
		else if (k == "EnableRotation") c.enableRotation = AtoI(v);
		else if (k == "FlashCount") c.flashCount = AtoI(v);
		else if (k == "InitialCamera") c.initialCamera = AtoI(v);
	})) return false;
	char name[32];
	for (int i = 0; i < 20; i++) {
		SegmentCfg &s = c.segments[i];
		s = SegmentCfg();   // the segment's own LoadStream starts with its Reset (CConfiguration::Reset 0x516040)
		std::snprintf(name, sizeof name, "3DSkinSegment%d", i + 1);
		if (!LoadSection(src, name, [&](const std::string &k, const std::string &v) {
			if (k == "MinX") s.minX = AtoI(v);
			else if (k == "MinY") s.minY = AtoI(v);
			else if (k == "MaxX") s.maxX = AtoI(v);
			else if (k == "MaxY") s.maxY = AtoI(v);
		})) return false;
	}
	for (int i = 0; i < 100; i++) {
		SpriteCfg &s = c.sprites[i];
		s = SpriteCfg();
		std::snprintf(name, sizeof name, "3DSkinSprite%d", i + 1);
		if (!LoadSection(src, name, [&](const std::string &k, const std::string &v) {
			if (k == "HasMask") s.hasMask = AtoI(v);
			else if (k == "InitialXpos") s.initialX = AtoI(v);
			else if (k == "InitialYpos") s.initialY = AtoI(v);
			else if (k == "InitialAngle") s.initialAngle = AtoI(v);
			else if (k == "InitialTray") s.initialTray = AtoI(v);
			else if (k == "InitialTrayOrder") s.initialTrayOrder = AtoI(v);
			else if (k == "InitialSegment") s.initialSegment = AtoI(v);
			else if (k == "FinalXpos") s.finalX = AtoI(v);
			else if (k == "FinalYpos") s.finalY = AtoI(v);
			else if (k == "FinalAngle") s.finalAngle = AtoI(v);
			else if (k == "FinalSegment") s.finalSegment = AtoI(v);
		})) return false;
	}
	return true;
}

namespace {
std::string Gcvt10(float f)   // _gcvt(value, 10, buf) of the C runtime: %.10g with the decimal point always written ("0.", "100.")
{
	char b[64];
	std::snprintf(b, sizeof b, "%.10g", (double)f);
	std::string s = b;
	size_t e = s.find('e');
	std::string mant = e == std::string::npos ? s : s.substr(0, e), ex = e == std::string::npos ? "" : s.substr(e);
	if (mant.find('.') == std::string::npos) mant += '.';
	if (!ex.empty()) {   // the runtime writes the exponent with three digits (e+010)
		char sign = ex.size() > 1 ? ex[1] : '+';
		std::string digits = ex.substr(2);
		while (digits.size() < 3) digits = "0" + digits;
		ex = std::string("e") + sign + digits;
	}
	return mant + ex;
}
void Opt(std::string &t, const char *k, int v) { t += k; t += '='; t += std::to_string(v); t += '\n'; }
} // namespace

std::string SaveConfig(const Config &c)   // SaveStream 0x46d0f0 (the options in their registration order)
{
	std::string t = "[3DSkin]\n";
	Opt(t, "ObjectCount", c.objectCount);
	Opt(t, "SegmentCount", c.segmentCount);
	Opt(t, "Designer", c.designer);
	t += "PositionSnap=" + Gcvt10(c.positionSnap) + "\n";
	Opt(t, "Debug", c.debug);
	Opt(t, "DrawManipulators", c.drawManipulators);
	Opt(t, "EnableRotation", c.enableRotation);
	Opt(t, "FlashCount", c.flashCount);
	Opt(t, "InitialCamera", c.initialCamera);
	char name[32];
	for (int i = 0; i < c.segmentCount && i < 20; i++) {
		const SegmentCfg &s = c.segments[i];
		std::snprintf(name, sizeof name, "[3DSkinSegment%d]\n", i + 1);
		t += name;
		Opt(t, "MinX", s.minX);
		Opt(t, "MinY", s.minY);
		Opt(t, "MaxX", s.maxX);
		Opt(t, "MaxY", s.maxY);
	}
	for (int i = 0; i < c.objectCount && i < 100; i++) {
		const SpriteCfg &s = c.sprites[i];
		std::snprintf(name, sizeof name, "[3DSkinSprite%d]\n", i + 1);
		t += name;
		Opt(t, "HasMask", s.hasMask);
		Opt(t, "InitialXpos", s.initialX);
		Opt(t, "InitialYpos", s.initialY);
		Opt(t, "InitialAngle", s.initialAngle);
		Opt(t, "InitialTray", s.initialTray);
		Opt(t, "InitialTrayOrder", s.initialTrayOrder);
		Opt(t, "InitialSegment", s.initialSegment);
		Opt(t, "FinalXpos", s.finalX);
		Opt(t, "FinalYpos", s.finalY);
		Opt(t, "FinalAngle", s.finalAngle);
		Opt(t, "FinalSegment", s.finalSegment);
	}
	return t;
}

// ================================================================ the warp map
bool Warp::Alloc(int ww, int hh, bool mask)   // 0x51e5b0 (PORT: the cells start zero; the exe's new[] left them as the heap had them)
{
	w = ww;
	h = hh;
	pts.assign((size_t)(ww > 0 && hh > 0 ? ww * hh * 2 : 0), 0);
	hasMask = mask;
	masks.assign(mask && ww > 0 && hh > 0 ? (size_t)ww * hh * 2 : 0, 0);   // M37 (PORT: zero, as the cells)
	return true;
}

bool Warp::InitIdentity()   // 0x51e6b0 (FLOAT: x, y count as floats from 0 by 1.0f: exact below 2^24)
{
	if (pts.empty()) return false;
	size_t k = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			pts[k++] = (int16_t)x;
			pts[k++] = (int16_t)y;
		}
	return true;
}

bool Warp::GetCell(POINT in, POINT &out) const   // 0x51ec20
{
	if (in.x >= 0 && in.x < w && in.y >= 0 && in.y < h) {
		const int16_t *p = &pts[((size_t)in.y * w + in.x) * 2];
		if (!IsMarker(p[0])) {
			out.x = p[0];
			out.y = p[1];
			return true;
		}
	}
	return false;
}

bool Warp::GetArrow(POINT p, unsigned short *id) const   // 0x51ec80
{
	if (p.x >= 0 && p.x < w && p.y >= 0 && p.y < h) {
		const int16_t *q = &pts[((size_t)p.y * w + p.x) * 2];
		if (IsMarker(q[0])) {
			if (id) *id = (unsigned char)((char)(q[0] & 0xff) - 1);   // (unsigned char)(*(char *)p - 1)
			return true;
		}
	}
	return false;
}

namespace {
bool ReadAll(MultiFile &f, void *buf, uint32_t n) { return n == 0 || f.Read(buf, n); }
int32_t I32(const uint8_t *b) { return (int32_t)((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24); }
} // namespace

void Warp::DecodeHeader(const uint8_t *hd)   // LoadFolder's w, h and second flag byte -> Alloc
{
	Alloc(I32(hd + 4), I32(hd + 8), hd[13] != 0);
}

void Warp::DecodePlane(const uint8_t *b, int which)   // LoadFolder's running int16 sum of one delta plane (0 = u, 1 = v)
{
	size_t n = (size_t)h * w;
	int16_t s = 0;
	for (size_t i = 0; i < n && 2 * i + 1 < pts.size(); i++) {
		s = (int16_t)(s + (int16_t)(b[2 * i] | b[2 * i + 1] << 8));
		pts[2 * i + (size_t)which] = s;
	}
}

bool Warp::LoadFolder(Directory *dir, const std::string &name)   // WarpMap::LoadFolder 0x51ecf0
{
	MultiDirectory md;
	if (!md.Open(name, dir)) return false;
	MultiFile f;
	if (!f.Open("warper.dat", &md, true)) return false;
	uint8_t hd[62];   // magic, w, h, two flag bytes, x0 y0 cw ch offx offy dx dy (ints), minx miny maxx maxy (floats): 62 bytes, read field by field
	std::memset(hd, 0, sizeof hd);
	f.Read(hd, 4);
	if ((uint32_t)I32(hd) != 0xdef00001u) return false;
	f.Read(hd + 4, 4);
	f.Read(hd + 8, 4);
	f.Read(hd + 12, 1);
	f.Read(hd + 13, 1);
	DecodeHeader(hd);
	for (int k = 0; k < 12; k++) f.Read(hd + 14 + 4 * k, 4);   // the render range and the bounds
	f.Close();
	{   // M37: x0 y0 cw ch offx offy dx dy as read (the render range: every Render call of the type sets them again first)
		x0 = I32(hd + 14); y0 = I32(hd + 18); cw = I32(hd + 22); ch = I32(hd + 26);
		offx = I32(hd + 30); offy = I32(hd + 34); dx = I32(hd + 38); dy = I32(hd + 42);
	}
	if (hasMask) {   // M37: the shading images: the first of .jpg / .png / .bmp that loads, made grey (ConvertToGray 0x4863d0), interleaved
		static const char *const add[3] = {"add.jpg", "add.png", "add.bmp"}, *const mult[3] = {"mult.jpg", "mult.png", "mult.bmp"};
		Surface a, m;
		bool ok = false;
		for (int k = 0; k < 3 && !ok; k++) ok = a.Load(add[k], &md, 0, 0, 1);
		if (!ok) return false;
		if (!a.ConvertToGray()) return false;
		ok = false;
		for (int k = 0; k < 3 && !ok; k++) ok = m.Load(mult[k], &md, 0, 0, 1);
		if (!ok) return false;
		if (!m.ConvertToGray()) return false;
		if (!ShadeFrom(a, m)) return false;
	}
	if (!pts.empty()) {
		MultiFile f2;
		if (!f2.Open("warper.map", &md, true)) return false;
		size_t n = (size_t)h * w;
		std::vector<uint8_t> buf(n * 2);
		if (!ReadAll(f2, buf.data(), (uint32_t)(n * 2))) return false;
		DecodePlane(buf.data(), 0);
		if (!ReadAll(f2, buf.data(), (uint32_t)(n * 2))) return false;
		DecodePlane(buf.data(), 1);
		f2.Close();
		// back.jpg / .png / .bmp -> PackColours 0x520c40: the background colours into the MARKER cells' v (M37: the render shows them; GetCell
		// never returns a marker cell and every GetArrow of the type passes no colour pointer: no rule reads them)
		static const char *const back[3] = {"back.jpg", "back.png", "back.bmp"};
		Surface b;
		bool ok = false;
		for (int k = 0; k < 3 && !ok; k++) ok = b.Load(back[k], &md, 0, 0, 1);
		if (!ok) return false;
		PackColours(b);   // (its result is not tested)
	}
	return true;
}

bool Warp::ShadeFrom(Surface &a, Surface &m)   // LoadFolder 0x51ecf0's interleave: per cell {add, mult} from the grey rows (Lock = the top row)
{
	masks.assign((size_t)w * h * 2, 0);
	const uint8_t *ra = a.Lock(), *rm = m.Lock();
	if (!ra || !rm) return false;
	size_t d = 0;
	for (int y = 0; y < h; y++) {
		// PORT: the exe read w bytes of each of h rows whatever the pictures' sizes (the disc's shading pictures are the map's size);
		// outside a picture the byte is 0 here
		for (int x = 0; x < w; x++) {
			masks[d++] = (y < a.Height() && x < a.Width()) ? ra[(ptrdiff_t)y * a.Pitch() + x] : 0;
			masks[d++] = (y < m.Height() && x < m.Width()) ? rm[(ptrdiff_t)y * m.Pitch() + x] : 0;
		}
	}
	return true;
}

bool Warp::PackColours(Surface &src)   // 0x520c40 (Pix24 big-endian: c = p[0] << 16 | p[1] << 8 | p[2]; memory B, G, R)
{
	if (src.Depth() != 24) return false;
	const uint8_t *row = src.Lock();
	if (!row) return false;
	size_t t = 0;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++, t += 2) {
			if (IsMarker(pts[t]) && y < src.Height() && x < src.Width()) {
				const uint8_t *p = row + (ptrdiff_t)y * src.Pitch() + 3 * x;
				uint32_t c = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
				pts[t + 1] = (int16_t)(uint16_t)(((((c >> 8) & 0xf8) | ((c & 0xf8) << 5)) << 2) | ((c >> 0x13) & 0x1f));
			}
		}
	}
	return true;
}

// ---- WarpGrid (TU 140)
bool WarpGrid::AllocGrid1(int16_t w, int16_t h, int16_t cw, int16_t ch)   // 0x5211b0
{
	s1x = cw;
	s1y = ch;
	n1x = (int16_t)((w - 1 + cw) / cw);
	n1y = (int16_t)((h - 1 + ch) / ch);
	g1.assign((size_t)(n1y * n1x > 0 ? n1y * n1x : 0), Cell{0, 0, 0, 0});
	return true;
}
bool WarpGrid::AllocGrid2(int16_t w, int16_t h, int16_t cw, int16_t ch)   // 0x521220
{
	s2x = cw;
	s2y = ch;
	n2x = (int16_t)((w - 1 + cw) / cw);
	n2y = (int16_t)((h - 1 + ch) / ch);
	g2.assign((size_t)(n2y * n2x > 0 ? n2y * n2x : 0), Cell{0, 0, 0, 0});
	return true;
}
void WarpGrid::ResetGrids()   // 0x521290
{
	for (Cell &c : g2) c = Cell{0x7fff, 0x7fff, (int16_t)-0x8000, (int16_t)-0x8000};
	for (Cell &c : g1) c = Cell{0x7fff, 0x7fff, (int16_t)-0x8000, (int16_t)-0x8000};
}
void WarpGrid::AddPoint(int16_t a, int16_t b, int16_t c, int16_t d)   // 0x521300 (view cell (c, d) <- skin point (a, b)); C division (toward 0)
{
	int ix = a / s2x, iy = b / s2y;
	if (ix >= 0 && ix < n2x && iy >= 0 && iy < n2y) {
		Cell &p = g2[(size_t)(n2x * iy + ix)];
		if (c < p.x0) p.x0 = c;
		if (c > p.x1) p.x1 = c;
		if (d < p.y0) p.y0 = d;
		if (d > p.y1) p.y1 = d;
	}
	ix = c / s1x;
	iy = d / s1y;
	if (ix >= 0 && ix < n1x && iy >= 0 && iy < n1y) {
		Cell &p = g1[(size_t)(n1x * iy + ix)];
		if (a < p.x0) p.x0 = a;
		if (a > p.x1) p.x1 = a;
		if (b < p.y0) p.y0 = b;
		if (b > p.y1) p.y1 = b;
	}
}
bool WarpGrid::QueryRect(const int *in, int *out) const   // 0x5213f0 (skin rectangle -> the box of the view cells that show it)
{
	int x0 = in[0] / s2x;
	bool any = false;
	int x1 = in[2] / s2x;
	int y0 = in[1] / s2y;
	int y1 = in[3] / s2y;
	int mx = n2x - 1, my = n2y - 1;
	if (x1 >= 0 && x0 <= x1 && x0 <= mx && y1 >= 0 && y0 <= y1 && y0 <= my && !g2.empty()) {
		x0 = x0 > 0 ? x0 : 0;
		if (x1 >= mx) x1 = mx;
		if (y1 >= my) y1 = my;
		y0 = y0 > 0 ? y0 : 0;
		out[2] = -0x8000;
		out[3] = -0x8000;
		out[1] = 0x7fff;
		out[0] = 0x7fff;
		for (; y0 <= y1; y0++) {
			if (x0 <= x1) {
				any = true;
				for (int x = x0; x <= x1; x++) {
					const Cell &c = g2[(size_t)(n2x * y0 + x)];
					if (c.x0 < out[0]) out[0] = c.x0;
					if (c.x1 > out[2]) out[2] = c.x1;
					if (c.y0 < out[1]) out[1] = c.y0;
					if (c.y1 > out[3]) out[3] = c.y1;
				}
			}
		}
		if (any && (out[1] != 0x7fff || out[0] != 0x7fff || out[2] != -0x8000 || out[3] != -0x8000)) {
			out[2]++;
			out[3]++;
			return true;
		}
	}
	out[0] = in[0];
	out[1] = in[1];
	out[2] = in[2];
	out[3] = in[3];
	return false;
}

bool Warp::BuildIndex(int iw, int ih, int a, int b)   // 0x51eb20 (the play's calls pass the skin picture's size and 0, 0)
{
	if (iw == 0 || ih == 0) {
		iw = tex ? tex->Width() : 0;
		ih = tex ? tex->Height() : 0;
	}
	if (a == 0 || b == 0) {
		a = w;
		b = h;
	}
	if (!grid.AllocGrid2((int16_t)iw, (int16_t)ih, 8, 6)) return false;
	if (!grid.AllocGrid1((int16_t)a, (int16_t)b, 8, 6)) return false;
	grid.ResetGrids();
	size_t p = 0;
	for (int16_t y = 0; y < h; y++)
		for (int16_t x = 0; x < w; x++, p += 2) {
			int16_t v = pts[p];
			if (v < -0x3fff || -0x3ff0 < v) grid.AddPoint(v, pts[p + 1], x, y);
		}
	return true;
}

bool Warp::QueryRect(const RECT &in, RECT &out) const   // 0x51ec00
{
	int i[4] = {in.left, in.top, in.right, in.bottom}, o[4];
	bool r = grid.QueryRect(i, o);
	out = RECT{o[0], o[1], o[2], o[3]};
	return r;
}

bool Warp::RenderMask(Surface &s, bool flag, int bx, int row) const   // 0x51e9a0 (1-bit target: bit 1 = a marker cell when flag is 1)
{
	if (pts.empty()) return false;
	uint8_t *base = s.Lock();
	if (!base) return false;
	int pitch = s.Pitch();
	size_t p = 0;
	for (int y = 0; y < h; y++) {
		uint8_t *r = base + (ptrdiff_t)(row + y) * pitch;
		for (int x = 0; x < w; x++, p += 2) {
			int b = IsMarker(pts[p]) ? 1 : 0;
			int v = (!b) ^ (flag ? 1 : 0);
			int bit = bx + x;
			// PORT: the exe wrote wherever Pix1::Add put it; the play's call targets the back buffer's size with the view's origin: inside
			uint8_t *q = r + (bit >> 3);
			if (q < s.Data().store.data() || q >= s.Data().store.data() + s.Data().store.size()) continue;
			uint8_t m = (uint8_t)(0x80 >> (bit & 7));
			if (v) *q |= m;
			else *q &= (uint8_t)~m;
		}
	}
	return true;
}

namespace {
inline uint16_t Shade(uint16_t pix, uint8_t add, uint8_t mult)   // the colour step of both spans: (c x mult) >> 8 + add, 255 at most, back to 5:5:5
{
	int r = (pix >> 7) & 0xf8, g = (pix >> 2) & 0xf8, b = (pix & 0x1f) << 3;
	r = ((r * mult) >> 8) + add;
	if (r > 0xff) r = 0xff;
	g = ((mult * g) >> 8) + add;
	if (g > 0xff) g = 0xff;
	b = ((mult * b) >> 8) + add;
	if (b > 0xff) b = 0xff;
	return (uint16_t)((((r & 0xf8) << 5 | (g & 0xf8)) << 2) | ((b >> 3) & 0x1f));
}
inline int16_t SatAdd16(int a, int b) { int s = a + b; return (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s); }   // paddsw
}

void Warp::Render(uint16_t key, bool mmx)   // 0x521a20
{
	if (!dst || !tex || pts.empty()) return;
	uint8_t *bits = dst->Lock();
	const uint8_t *t = tex->Lock();
	if (!bits || !t) return;
	int pitch = dst->Pitch();
	int tpitch = tex->Pitch();
	int tw = tex->Width(), th = tex->Height();
	int n = cw > 0 ? cw : w;
	int rows = ch > 0 ? ch : h;
	const uint8_t *tlo = tex->Data().store.data(), *thi = tlo + tex->Data().store.size();
	uint8_t *dlo = dst->Data().store.data(), *dhi = dlo + dst->Data().store.size();
	uint8_t *d = bits + (ptrdiff_t)dy * pitch + (ptrdiff_t)dx * 2;   // PixOff 0x40c670 of a 16-bit surface
	for (int y = y0; y < y0 + rows; y++, d += pitch) {
		uint16_t defcol = key;   // (the C span's sticky colour starts from the key at every row: one call per row)
		uint8_t *o = d;
		for (int x = x0; x < x0 + n; x++, o += 2) {
			int16_t u, v;
			uint8_t add, mult;
			bool inMap;
			if (mmx) {   // WarpMap_SpanMMX 0x5216a0: the cell at w * y + x, no test against the map's rows / columns
				long long i = (long long)w * y + x;
				inMap = i >= 0 && i < (long long)w * h;
				if (!inMap) outside++;   // PORT: outside the cell array the exe read the heap; such a cell is taken as the C twin takes it
			} else {     // WarpMap_SpanC 0x521830
				inMap = (int16_t)x >= 0 && (int16_t)x < w && (int16_t)y >= 0 && (int16_t)y < h;
			}
			if (inMap) {
				size_t i = mmx ? (size_t)((long long)w * y + x) : (size_t)((int16_t)y * w + (int16_t)x);
				u = pts[2 * i];
				v = pts[2 * i + 1];
				if (!masks.empty()) { add = masks[2 * i]; mult = masks[2 * i + 1]; }
				else { add = 0; mult = 1; }   // (C: Mask2(0, 1); MMX: a null mask pointer read: no map of the disc lacks the shading)
			} else {
				u = (int16_t)x;
				v = (int16_t)y;
				add = 0;
				mult = 1;
			}
			uint16_t c;
			if (u >= -0x3fff && u <= -0x3ff0) {   // a marker: its packed colour, else the key
				if (mmx) {
					if ((uint16_t)v != 0xc001) c = (uint16_t)v;
					else if (key != 0xffff) c = key;
					else continue;
				} else {
					if ((uint16_t)v != 0xc001) defcol = (uint16_t)v;
					if (defcol == 0xffff) continue;
					c = defcol;
				}
			} else {
				int ix, iy;
				if (mmx) {   // paddsw with the offsets, then clamped to [0, ew] / [0, eh] (one past the picture: the exe's MMX quirk)
					ix = SatAdd16(u, offx);
					iy = SatAdd16(v, offy);
					if (ix < 0) ix = 0; else if (ix > tw) ix = tw;
					if (iy < 0) iy = 0; else if (iy > th) iy = th;
				} else {
					ix = u + offx;
					iy = v + offy;
					if (ix < 0) ix = 0; else if (ix >= tw) ix = tw - 1;
					if (iy < 0) iy = 0; else if (iy >= th) iy = th - 1;
				}
				const uint8_t *tp = t + (ptrdiff_t)iy * tpitch + (ptrdiff_t)ix * 2;
				uint16_t pix = 0;
				if (tp >= tlo && tp + 2 <= thi) pix = (uint16_t)(tp[0] | tp[1] << 8);
				else outside++;   // PORT: past the texture's block (the exe read the heap); counted, 0 here
				c = Shade(pix, add, mult);
			}
			if (o >= dlo && o + 2 <= dhi) { o[0] = (uint8_t)c; o[1] = (uint8_t)(c >> 8); }
		}
	}
}

bool Warp::LoadFile(Directory *dir, const std::string &name)   // 0x51fbe0
{
	MultiFile f;
	if (!f.Open(name, dir, true)) return false;
	uint8_t hd[58];
	std::memset(hd, 0, sizeof hd);
	f.Read(hd, 4);
	f.Read(hd + 4, 4);
	f.Read(hd + 8, 1);
	f.Read(hd + 9, 1);
	Alloc(I32(hd), I32(hd + 4), hd[9] != 0);
	for (int k = 0; k < 12; k++) f.Read(hd + 10 + 4 * k, 4);
	if (!pts.empty()) {
		size_t n = (size_t)h * w;
		std::vector<uint8_t> b(n * 4);
		if (!ReadAll(f, b.data(), (uint32_t)(n * 4))) return false;
		for (size_t i = 0; i < n * 2; i++) pts[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8);
	}
	if (hasMask) {
		std::vector<uint8_t> m((size_t)h * w * 2);
		if (!ReadAll(f, m.data(), (uint32_t)m.size())) return false;
		masks = m;   // M37
	}
	f.Close();
	return true;
}

bool Warp::Load(Directory *dir, const std::string &name)   // 0x51fab0
{
	std::string ext;
	size_t dot = name.rfind('.');
	if (dot != std::string::npos && name.find_first_of("\\/", dot) == std::string::npos) ext = name.substr(dot);
	auto ieq = [](const std::string &a, const char *b) {
		if (a.size() != std::strlen(b)) return false;
		for (size_t i = 0; i < a.size(); i++)
			if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
		return true;
	};
	if (ieq(ext, ".rtrt") || ieq(ext, ".rtr")) {
		if (LoadFolder(dir, name.substr(0, dot))) return true;
		return LoadFile(dir, name);
	}
	return LoadFolder(dir, name);
}

// ================================================================ the sprite layers
void Layer::Add(int p, float z)   // AddSprite 0x50c250
{
	if (pieces && p >= 0 && p < (int)pieces->size()) (*pieces)[(size_t)p].sflags |= 4;   // M37: `s->m_dwFlags |= 4`
	auto it = items.begin();
	while (it != items.end() && z < it->first) ++it;
	items.insert(it, {z, p});
}
bool Layer::Remove(int p)   // RemoveSprite 0x50c370
{
	for (auto it = items.begin(); it != items.end(); ++it)
		if (it->second == p) { items.erase(it); return true; }
	return false;
}
float Layer::GetZ(int p) const   // GetSpriteZ 0x50c330
{
	if (p < 0) return 0.0f;
	for (auto &e : items)
		if (e.second == p) return e.first;
	return -1.0f;   // g_0058c4cc
}
int Layer::IndexFromBack(int p) const   // 0x50d000
{
	int i = 0;
	for (auto it = items.rbegin(); it != items.rend(); ++it, ++i)
		if (it->second == p) return i;
	return -1;
}

// ================================================================ the piece's sprite
void Piece::SetPosition(float x, float y)   // CZSprite::SetPosition 0x4ccee0
{
	if (!sVisible) { sxPrev = x; syPrev = y; sVisible = true; }
	else { sxPrev = sx; syPrev = sy; }
	sx = x;
	sy = y;
	sflags |= 4;   // M37: the moved flag (SpriteLayer::UpdateRegion adds the old and the new rectangle)
}
RECT Piece::Rect() const   // CSprite::GetRect 0x50bac0
{
	RECT r;
	r.top = Trunc(sy);
	r.bottom = r.top + sh;
	r.left = Trunc(sx);
	r.right = sw + r.left;
	return r;
}
RECT Piece::PrevRect() const   // CSprite::GetPrevRect 0x50bb00
{
	RECT r;
	r.top = Trunc(syPrev);
	r.bottom = r.top + sh;
	r.left = Trunc(sxPrev);
	r.right = r.left + sw;
	return r;
}
RECT Piece::UnionRect() const   // CSprite::GetUnionRect 0x50bb40
{
	int a = Trunc(syPrev), b = Trunc(sy), c = Trunc(sxPrev), d = Trunc(sx);
	return RECT{c < d ? c : d, a < b ? a : b, (c > d ? c : d) + sw, (a > b ? a : b) + sh};
}

// ================================================================ M37: the tray arrows' pictures (CScrButton, TU 38)
bool Tray::Button::Load(const char *const names[4], Directory *dir)   // CScrButton::Load 0x4710a0 (the fifth name is empty: no picture)
{
	pressed = lit = hover = false;
	for (int i = 0; i < 4; i++) {
		std::string s = names[i];
		img[i].Load(s, dir, 0, 0, 1);
		size_t dot = s.find('.');   // CStr::Find: the FIRST dot
		if (dot == std::string::npos) s += 'a';
		else s = s.substr(0, dot) + "a" + s.substr(dot);
		mask[i].Load(s, dir, 0, 0, 1);
		if (img[i].HasPixels() && !mask[i].HasPixels()) img[i].BuildMask(0xff0000);
	}
	if (!rc.right) rc.right = rc.left + img[0].Width();
	if (!rc.bottom) rc.bottom = rc.top + img[0].Height();
	return true;
}

void Tray::Button::Draw(Surface &work)   // CScrButton::Draw 0x470e70 (m_bDown and m_bChecked stay 0 for a type-1 button; no caption)
{
	bool alt = false;
	int i = lit ? 1 : 0;
	if (hover && img[i + 2].HasPixels()) {
		i += 2;
		alt = true;
	}
	if (mask[i].HasPixels())
		work.AlphaBlend(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &img[i], &mask[i], 0, 0, -1, -1);
	else
		work.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &img[i], 0, 0, kRopSrcCopy);
	if (hover && !alt) {   // the 4-pixel raised frame (Bevel 0x4847a0 four times, inset by one each)
		Rect r = rc;
		for (int k = 0; k < 4; k++) {
			work.Bevel(&r, true);
			r = Rect{r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};
		}
	}
}

// ================================================================ C3DSkinObject
OuterLayerObject *Live() { return dynamic_cast<OuterLayerObject *>(PG().puzzle.get()); }

namespace {
Layer g_nullLayer;   // PORT: a piece whose state names no layer (the exe dereferenced a null or out-of-range layer); never on the disc
}

OuterLayerObject::OuterLayerObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x45fb30
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	m_cfg.Reset();
}

OuterLayerObject::~OuterLayerObject()   // 0x45fe10
{
	Teardown();
}

void OuterLayerObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	FreeLevel();
	m_host->RemoveObject(0x1a0a);
	m_host->RemoveObject(0x1a0b);
	m_host->RemoveObject(0x1a0c);
	UnloadSounds();
	// m_viewCache.Close(): PORT: no view cache (SkinViewCache 0x468350 .. 0x468680 keeps decoded views in %TEMP%\skin_tmp; the port loads the
	// view from the puzzle folder every time: the same cells)
}

int OuterLayerObject::RegionHit(POINT p) const   // SkinRegions::HitTest 0x51a300
{
	for (auto &r : m_regions)
		if (p.x >= r.first.left && p.x <= r.first.right && p.y >= r.first.top && p.y <= r.first.bottom) return r.second;
	return -1;
}
bool OuterLayerObject::RegionToLocal(POINT in, POINT &out, int id) const   // SkinRegions::ScreenToLocal 0x51a3e0
{
	if (id == -1) return false;
	for (auto &r : m_regions)
		if (r.second == id) {
			out.x = in.x - r.first.left;
			out.y = in.y - r.first.top;
			return true;
		}
	return false;
}
RECT OuterLayerObject::RegionRect(int id) const   // SkinRegions::Find 0x51a350
{
	for (auto &r : m_regions)
		if (r.second == id) return r.first;
	return RECT{0, 0, 0, 0};
}

HWND OuterLayerObject::Start(HINSTANCE inst, HWND parent)   // 0x460070
{
	m_bNoPaint = true;
	CBasePuzzle::Start(inst, parent);
	CreateBackBuffer(0x2d5, 0x21c, 0);
	CreatePuzzleWindow(0x2d5, 0x21c);
	m_host->Init("");   // Init_00424ad0(0)
	LoadSounds();
	if (!m_tableImage.Load("302.bmp", m_dirType)) return nullptr;   // m_tableImage
	if (!m_tableImage.SetBitDepth(0x10)) return nullptr;
	m_tableW = m_tableImage.Width();
	m_tableH = m_tableImage.Height();
	if (!m_host->AddPushButton(0x1a0a, {"rotate_u.BMP", "rotate_d.BMP", "rotate_uh.BMP", "rotate_dh.BMP"}, RECT{0x2ed, 0x17e, 0, 0}, m_dirType)) return nullptr;
	if (!m_host->AddPushButton(0x1a0b, {"revlf_u.BMP", "revlf_d.BMP", "revlf_uh.BMP", "revlf_dh.BMP"}, RECT{0x2ed, 0x1ee, 0, 0}, m_dirType)) return nullptr;
	if (!m_host->AddPushButton(0x1a0c, {"revrt_u.BMP", "revrt_d.BMP", "revrt_uh.BMP", "revrt_dh.BMP"}, RECT{0x2ed, 0x1b6, 0, 0}, m_dirType)) return nullptr;
	{
		static const char *const br[4] = {"bracket0.bmp", "bracket1.bmp", "bracket2.bmp", "bracket3.bmp"};   // m_trayImages (the brackets)
		for (int i = 0; i < 4; i++)
			if (!m_trayImages[i].Load(br[i], m_dirType)) return nullptr;
		for (int i = 0; i < 4; i++)   // M37: their key masks (0xff0000), then 16 bit (the order of Start's || chain)
			if (!m_trayImages[i].BuildMask(0xff0000)) return nullptr;
		for (int i = 0; i < 4; i++)
			if (!m_trayImages[i].SetBitDepth(0x10)) return nullptr;
	}
	m_regions.clear();
	m_regions.push_back({RECT{0xb9, 0, 0x2d5, 0x21c}, 1});
	for (int i = 0; i < 4; i++) {
		RECT rc{0, i * 0x87, 0xb9, i * 0x87 + 0x87};
		m_regions.push_back({rc, i + 2});
		// C3DSkinTray::Create 0x467f70: the arrows (CScrButton type 1, at x + 6, y + 0x29 / y + 0x47; the rectangle's size from the first image,
		// CScrButton::Load 0x4710a0)
		Tray &t = m_trays[i];
		t.dirty = true;
		t.id = i + 2;
		static const char *const upn[4] = {"uparrow_u.BMP", "uparrow_d.BMP", "uparrow_uh.BMP", "uparrow_dh.BMP"};   // g_005acb48 ..
		static const char *const dnn[4] = {"dnarrow_u.BMP", "dnarrow_d.BMP", "dnarrow_uh.BMP", "dnarrow_dh.BMP"};   // g_005acb08 ..
		t.up.rc = RECT{rc.left + 6, rc.top + 0x29, 0, 0};
		if (!t.up.Load(upn, m_dirType)) return nullptr;
		t.down.rc = RECT{rc.left + 6, rc.top + 0x47, 0, 0};
		if (!t.down.Load(dnn, m_dirType)) return nullptr;
	}
	// PORT: the command line's first non-option argument (a .ski file) is not read: the game is started without one
	if (!LoadSki(m_dirPuzzle, "3DSkin.ski")) return nullptr;   // LoadDefault(Dir(), "3DSkin.ski")
	m_bNoPaint = false;
	return m_hwndPuzzle;
}

bool OuterLayerObject::LoadSki(Directory *dir, const std::string &file)   // 0x460a50
{
	std::string name = file;
	{
		size_t slash = name.find_last_of("\\/");
		size_t dot = name.rfind('.');
		if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) name += ".ski";   // PathObj: HasExt / SetExtension
	}
	FreeLevel();
	bool ok = true;
	{
		MultiFile f;
		if (!f.Open(name, dir, true)) {
			m_cfg.Reset();
		} else {
			LineSource src;
			std::string ln;
			while (f.ReadLine(ln, 0x100)) src.lines.push_back(ln);
			f.Close();
			if (!LoadConfig(src, m_cfg)) ok = false;
		}
	}
	std::string c = file;   // Path_StripExtension
	{
		size_t slash = c.find_last_of("\\/");
		size_t dot = c.rfind('.');
		if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) c = c.substr(0, dot);
	}
	if (!LoadLevel(c, dir)) ok = false;
	return ok;
}

bool OuterLayerObject::SaveSki(Directory *dir, const std::string &file)   // 0x460c30
{
	std::string name = file;
	{
		size_t slash = name.find_last_of("\\/");
		size_t dot = name.rfind('.');
		if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) name += ".ski";
	}
	for (int i = 0; i < m_cfg.objectCount && i < (int)m_pieces.size(); i++) {
		Piece &l = m_pieces[(size_t)i];
		SpriteCfg &s = m_cfg.sprites[i];
		s.initialX = Trunc(l.item.pos.x);
		s.initialY = Trunc(l.item.pos.y);
		s.initialAngle = Trunc((double)(float)((double)l.rot * 90.0));   // (int)(m_rot * 90.0f)
		s.initialTray = l.slot;
		s.initialTrayOrder = PieceIndexInLayer(i);
		s.initialSegment = l.segment;
	}
	MultiFile f;
	if (!f.Create(name, dir)) return false;
	// CITY1 (docs/PORT_M40.md): CConfiguration::SaveStream 0x516650 writes every line through CBaseFile slot 26 WriteString 0x493f00 (LF
	// written as CR LF) and fails when a line fails; the port wrote the text in one Write with LF only (story_05_honolulu_probe's archive)
	std::string t = SaveConfig(m_cfg);
	bool ok = true;
	for (size_t a = 0; a < t.size() && ok;) {
		size_t e = t.find('\n', a);
		if (e == std::string::npos) e = t.size() - 1;
		ok = f.WriteString(t.substr(a, e - a + 1));
		a = e + 1;
	}
	f.Close();
	return ok;
}

bool OuterLayerObject::InitPiece(int i)   // 0x460fb0
{
	Piece &t = m_pieces[(size_t)i];
	RenderPieceRotation(i, false);
	const SpriteCfg &s = m_cfg.sprites[i];
	t.item.notify = false;
	Vec sz{(float)(unsigned)t.sw, (float)(unsigned)t.sh};
	ItemSetPos(i, Vec{(float)s.initialX, (float)s.initialY});
	t.item.size = sz;   // SetSize without a notifier
	t.item.pivot = Vec{(float)((double)sz.x * 0.5f), (float)((double)sz.y * 0.5f)};
	t.item.notify = true;
	t.slot = s.initialTray;
	t.segment = s.initialSegment;
	if (s.initialTray >= 0) {
		t.z = (float)s.initialTrayOrder;
		t.state = 2;
		t.item.flags |= 2;
	} else {
		t.z = (float)i;
		if (IsPieceCorrect(i)) { t.state = 1; t.item.flags |= 2; }
		else { t.state = 0; t.item.flags &= ~2u; }
	}
	ContainerOfPiece(i)->Add(i, t.z);
	ManipInsertByZ(i, t.z);
	return true;
}

bool OuterLayerObject::LoadLevel(const std::string &name, Directory *dir)   // 0x461440
{
	std::string text;
	LangText(0x183c, text);
	bool prog = OpenProgress();   // SkinProgress (OpenProgress(text, "Progress Box", 0, 100))
	UpdateCaption();
	UpdateSnapGrid();
	m_pieces.assign(m_cfg.objectCount > 0 ? 100 : 0, Piece());
	for (auto &p : m_pieces) { p.image = Surface(); p.surf = Surface(); }   // M37: a surface of its own each (a copied Surface shares the pixels)
	m_layers.assign(m_cfg.segmentCount > 0 ? 20 : 0, Layer());
	for (auto &l : m_layers) l.pieces = &m_pieces;   // M37 (AddSprite's flag)
	for (auto &t : m_trays) t.layer.pieces = &m_pieces;
	m_floating.pieces = &m_pieces;
	for (int i = 0; i < m_cfg.objectCount && i < 100; i++) {
		char a[300], am[300];
		std::snprintf(a, sizeof a, "%s_spr%d.bmp", name.c_str(), i + 1);
		std::snprintf(am, sizeof am, "%s_spr%dA.bmp", name.c_str(), i + 1);
		// LoadPiece 0x460f50 -> LoadImageWithMask 0x46d220 (M37: the pixels): the picture, or a 100 x 100 placeholder of a random dark colour
		// (three rand(): the first is red's, then green's and blue's tests in the order the exe evaluates them: g, b, then r); a picture of
		// another depth is copied into a new 16-bit surface (BitBlt SRCCOPY: GDI's conversion); then the mask by HasMask (0 on the whole disc)
		Surface s;
		Piece &p = m_pieces[(size_t)i];
		if (!s.Load(a, dir)) {
			s.Create(100, 100, 16);
			bool g = std::rand() > 0x3fff;
			bool b = std::rand() > 0x3fff;
			bool r = std::rand() > 0x3fff;
			ColorRef c = Rgb(r ? 0x80 : 0, g ? 0x80 : 0, b ? 0x80 : 0);
			if (c == 0) c = 0xc8c8c8;
			RECT rc{0, 0, 100, 100};
			s.FillRect(&rc, c);
		}
		if (s.Depth() == 16) p.image = s;
		else if (p.image.Create(s.Width(), s.Height(), 16)) p.image.BitBlt(0, 0, s.Width(), s.Height(), &s, 0, 0, kRopSrcCopy);
		switch (m_cfg.sprites[i].hasMask) {   // f_0046d410
		case 2: p.image.LoadMask(am, dir, 0, 0); break;
		case 1: p.image.BuildMask(0xff0000); break;
		}
		p.imgW = p.image.Width();
		p.imgH = p.image.Height();
		InitPiece(i);
		SetProgress((i + 1) * 100 / m_cfg.objectCount);
	}
	{
		char b[300];
		std::snprintf(b, sizeof b, "%s_back.bmp", name.c_str());
		LoadSkinImage(b, dir);
	}
	m_nCamera = m_cfg.initialCamera;
	bool bad = m_cfg.initialCamera < 0 || m_cfg.initialCamera > 15 || !m_warp.Load(dir ? dir : m_dirPuzzle, kCameraFiles[m_cfg.initialCamera]);
	if (bad) {
		m_warp.Alloc(0x21c, 0x21c, false);
		m_warp.InitIdentity();
	}
	m_warp.BuildIndex(m_image.Width(), m_image.Height(), 0, 0);   // M37: BuildIndex 0x51eb20 (the skin picture's size)
	if (prog) CloseProgress();
	RestartLevel();
	return true;
}

void OuterLayerObject::CheckSolved()   // 0x4617b0
{
	int last = -1;
	if (m_cfg.designer != 0) {
		m_bSolved = false;
	} else {
		m_bSolved = true;
		for (int i = 0; i < m_cfg.objectCount && i < (int)m_pieces.size(); i++) {
			Piece &t = m_pieces[(size_t)i];
			if (IsPieceCorrect(i)) {
				if (!t.correct) last = i;
				t.correct = true;
			} else {
				m_bSolved = false;
				t.correct = false;
			}
		}
	}
	if (m_manipMode == 0 && !m_bLocked && m_cfg.designer == 0 && m_bSolved) {
		m_host->SetMode(0);
		if (CButton *b = FindButton(0x1a0a)) b->Disable();
		SetLessonStep(0);
		if (last >= 0) RenderPieceRotation(last, true);
		if (m_cfg.flashCount > 0) {
			// M37: the flashes. A 1-bit surface of the back buffer's size, white, the view's coverage rendered into it at the view region's corner
			// (RenderMask 0x51e9a0 with flag 1: a marker cell 1, a skin cell 0), its 0-bits' bounding box (SkScanBounds), then FlashCount times
			// the back buffer under that box tinted x 1.4 through the mask (Tint 0x4818a0) and shown, Sleep(100), tinted x 1 / 1.4 and shown,
			// Sleep(100) (pbwin Sleep: the runner's no-op, as the hook does not move the virtual clock there); then Redraw(1) paints the whole
			// view again, so no station after the win can show a tint.
			POINT pt{0, 0};
			RECT v = RegionRect(1);
			pt.x += v.left;
			pt.y += v.top;
			Surface surf;
			surf.Create(m_work.Width(), m_work.Height(), 1);
			{
				RECT fr{0, 0, surf.Width(), surf.Height()};
				surf.FillRect(&fr, 0xffffff);
			}
			m_warp.RenderMask(surf, true, pt.x, pt.y);
			RECT rr{0, 0, 0, 0};
			{
				int minx = 0x7fff, miny = 0x7fff, maxx = -0x8000, maxy = -0x8000;
				const uint8_t *p = surf.Lock();
				for (int y = 0; p && y < surf.Height(); y++)
					for (int x = 0; x < surf.Width(); x++)
						if (((p[(ptrdiff_t)y * surf.Pitch() + (x >> 3)] >> (7 - (x & 7))) & 1) == 0) {
							if (x < minx) minx = x;
							if (x > maxx) maxx = x;
							if (y < miny) miny = y;
							if (y > maxy) maxy = y;
						}
				if (minx != 0x7fff && miny != 0x7fff && maxx != -0x8000 && maxy != -0x8000) rr = RECT{minx, miny, maxx + 1, maxy + 1};
			}
			const float up = 1.4f;   // g_00589404
			const float down = (float)(1.0 / (double)up);   // g_00586028 / g_00589404 (1.0f / 1.4f) and (float)(1.0 / 1.4f): the same float
			for (int k = 0; k < m_cfg.flashCount; k++) {
				m_work.Tint(rr.left, rr.top, rr.right - rr.left, rr.bottom - rr.top, &m_work, rr.left, rr.top, up, up, up, &surf);
				InvalidateRect(m_hwndPuzzle, &rr, 0);
				UpdateWindow(m_hwndPuzzle);
				Sleep(100);
				m_work.Tint(rr.left, rr.top, rr.right - rr.left, rr.bottom - rr.top, &m_work, rr.left, rr.top, down, down, down, &surf);
				InvalidateRect(m_hwndPuzzle, &rr, 0);
				UpdateWindow(m_hwndPuzzle);
				Sleep(100);
			}
			Redraw(true, -1);
		}
		m_bLocked = true;
		m_host->NotifyFinish();
	}
}

void OuterLayerObject::InvalidatePiece(int i)   // 0x461cc0
{
	Piece &c = m_pieces[(size_t)i];
	if (c.state == 0 || c.state == 1 || c.state == 4) Redraw(false, -1, i);   // Redraw(0, 0, c): M37 the piece's own rectangle
	else if (c.state == 3 || c.state == 5) InvalidateDraggedPiece();
	else {
		if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true;
		RefreshTrays(false);
	}
}

void OuterLayerObject::RenderPieceRotation(int i, bool refresh)   // 0x461d20
{
	if (i < 0) return;
	Piece &t = m_pieces[(size_t)i];
	// ResizeSurface 0x463d90 (+ SetSurface): the sprite takes the turned picture's size (turns 1 and 3: height x width)
	if (t.rot == 1 || t.rot == 3) { t.sw = t.imgH; t.sh = t.imgW; }
	else { t.sw = t.imgW; t.sh = t.imgH; }
	// M37: the picture turned pixel by pixel (Rot16 inlined: SkRot90 / SkRot180 / SkRot270, Flip16b 0x4697f0 at turn 0 and any other value; the
	// 1-bit mask by the same mappings, FlipA 0x468a70 at 270, FlipB 0x4698d0 straight), then the four brackets onto the selected piece
	if (t.surf.Width() != t.sw || t.surf.Height() != t.sh || !t.surf.HasPixels()) {
		t.surf.Create(t.sw, t.sh, 16);
		if (t.image.Mask()) t.surf.CreateMaskSurface();
	}
	TurnPicture(t.surf, t.image, t.rot);
	if (i == m_selected && !m_bSolved) {
		Surface *b = m_trayImages;
		t.surf.BitBlt(0, 0, b[0].Width(), b[0].Height(), &b[0], 0, 0, kRopSrcCopy);
		int w = b[1].Width();
		t.surf.BitBlt(t.surf.Width() - w, 0, w, b[1].Height(), &b[1], 0, 0, kRopSrcCopy);
		int h = b[2].Height();
		t.surf.BitBlt(0, t.surf.Height() - h, b[2].Width(), h, &b[2], 0, 0, kRopSrcCopy);
		int hh = b[3].Height(), ww = b[3].Width();
		t.surf.BitBlt(t.surf.Width() - ww, t.surf.Height() - hh, ww, hh, &b[3], 0, 0, kRopSrcCopy);   // BitBltFwd 0x4688c0
	}
	if (refresh) InvalidatePiece(i);
}

void TurnPicture(Surface &dst, Surface &src, int rot)   // M37: RenderPieceRotation 0x461d20's dispatch (16-bit pictures, 1-bit masks)
{
	uint8_t *sb = src.Lock(), *db = dst.Lock();
	if (!sb || !db) return;
	int sw = src.Width(), sh = src.Height(), spitch = src.Pitch(), dpitch = dst.Pitch();
	int dw = dst.Width(), dh = dst.Height();
	const uint8_t *dlo = dst.Data().store.data(), *dhi = dlo + dst.Data().store.size();
	auto put16 = [&](int col, int row, uint16_t v) {
		uint8_t *q = db + (ptrdiff_t)row * dpitch + (ptrdiff_t)col * 2;
		if (q >= dlo && q + 2 <= dhi) { q[0] = (uint8_t)v; q[1] = (uint8_t)(v >> 8); }
	};
	for (int y = 0; y < sh; y++) {
		const uint8_t *s = sb + (ptrdiff_t)y * spitch;
		for (int x = 0; x < sw; x++) {
			uint16_t v = (uint16_t)(s[2 * x] | s[2 * x + 1] << 8);
			switch (rot) {
			case 1: put16(y, dh - 1 - x, v); break;            // SkRot90: row (h - 1 - x), column y
			case 2: put16(dw - 1 - x, dh - 1 - y, v); break;   // SkRot180
			case 3: put16(dw - 1 - y, x, v); break;            // SkRot270: row x, column (w - 1 - y)
			default: put16(x, y, v); break;                    // Flip16b
			}
		}
	}
	Surface *sm = src.Mask(), *dm = dst.Mask();
	if (!sm || !dm) return;
	uint8_t *mb = sm->Lock(), *nb = dm->Lock();
	if (!mb || !nb) return;
	int mp = sm->Pitch(), np = dm->Pitch();
	const uint8_t *nlo = dm->Data().store.data(), *nhi = nlo + dm->Data().store.size();
	for (int y = 0; y < sm->Height(); y++)
		for (int x = 0; x < sm->Width(); x++) {
			int v = (mb[(ptrdiff_t)y * mp + (x >> 3)] >> (7 - (x & 7))) & 1;
			int col = x, row = y;
			switch (rot) {
			case 1: col = y; row = dm->Height() - 1 - x; break;
			case 2: col = dm->Width() - 1 - x; row = dm->Height() - 1 - y; break;
			case 3: col = dm->Width() - 1 - y; row = x; break;   // FlipA 0x468a70
			default: break;
			}
			uint8_t *q = nb + (ptrdiff_t)row * np + (col >> 3);
			if (q < nlo || q >= nhi) continue;
			uint8_t m = (uint8_t)(0x80 >> (col & 7));
			if (v) *q |= m;
			else *q &= (uint8_t)~m;
		}
}

void OuterLayerObject::InvalidateDraggedPiece()   // 0x4624e0
{
	int s = m_floating.Back();
	if (s >= 0) {
		const Piece &p = m_pieces[(size_t)s];
		RECT r = m_bClip ? p.UnionRect() : p.Rect();   // GetUnionRect 0x50bb40 / GetRect 0x50bac0
		InvalidateRect(m_hwndPuzzle, &r, 0);
	}
}

void OuterLayerObject::RefreshTrays(bool force)   // 0x462560
{
	for (int n = 0; n < 4; n++)
		if (m_trays[n].dirty) force = true;
	if (!force) return;
	// M37: the table picture at 0, 0 of the back buffer, then per tray its top piece: placed, its shadow (the back buffer under the piece's
	// rectangle moved by (5, 5) darkened x 0.6: Tint 0x4818a0 with no mask) and its picture (CSprite slot 3 = Draw 0x50b8f0 at origin 0, 0)
	m_work.BitBlt(0, 0, m_tableImage.Width(), m_tableImage.Height(), &m_tableImage, 0, 0, kRopSrcCopy);
	RECT tr{0, 0, m_tableW, m_tableH};
	InvalidateRect(m_hwndPuzzle, &tr, 0);
	const float dark = (float)(double)0.6f;   // g_00589408 through a float -> double -> float round trip (FX2)
	for (int i = 0; i < 4; i++) {
		m_trays[i].dirty = false;
		RECT r = RegionRect(m_trays[i].id);
		int o = m_trays[i].layer.Back();
		if (o >= 0) {
			Piece &p = m_pieces[(size_t)o];
			p.SetPosition((float)(int)(0x6bu - ((unsigned)p.sw >> 1)), (float)(int)(((unsigned)((r.bottom - p.sh) - r.top) >> 1) + r.top));
			RECT r2 = RectOffset(p.Rect(), 5, 5);   // GetRect + g_005bb1d8 (5, 5) (SkRect::operator+ = OffsetRect)
			m_work.Tint(r2.left, r2.top, r2.right - r2.left, r2.bottom - r2.top, &m_work, r2.left, r2.top, dark, dark, dark, nullptr);
			if (p.sVisible && p.surf.HasPixels())   // CSprite::Draw: needs pixels and an active sprite; no alpha picture: BitBlt SRCCOPY
				m_work.BitBlt(Trunc(p.sx), Trunc(p.sy), p.sw, p.sh, &p.surf, 0, 0, kRopSrcCopy);
		}
	}
}

// M37: a sprite layer drawn into a surface under a GDI clip region (SpriteLayer::DrawAllToDC 0x50c6a0: no background picture in the type's
// layers; every sprite not hidden (flag 0x10) by CSprite::DrawToDC 0x50ba00 = BltToDC 0x481a50 at the truncated place). The region's
// rectangles do not overlap (pb::Region), so drawing the layer once per rectangle gives GDI's pixels.
void OuterLayerObject::DrawLayerClipped(const Layer &l, Surface &dst, const Region &clip)
{
	for (const RECT &c : clip.Rects())
		for (const auto &e : l.items) {
			if (e.second < 0 || e.second >= (int)m_pieces.size()) continue;
			Piece &p = m_pieces[(size_t)e.second];
			if ((p.sflags >> 4) & 1) continue;
			if (!p.sVisible || !p.surf.HasPixels()) break;   // DrawToDC 0x50ba00 fails: DrawAllToDC stops (the later sprites are not drawn)
			BltToSurface(dst, Trunc(p.sx), Trunc(p.sy), p.sw, p.sh, &p.surf, 0, 0, &c);
		}
}

// M37: SpriteLayer::UpdateRegion 0x50cd30 on a piece layer (the game clock's Update 0x50b860 moves nothing: no piece has a velocity).
// m_layerRegionOk = false: the exe returned NULL (a sprite without a picture or never placed), and CombineRgn then left the segment whole.
Region OuterLayerObject::LayerUpdateRegion(Layer &l)
{
	Region rg;
	m_layerRegionOk = true;
	for (const auto &e : l.items) {
		Piece &s = m_pieces[(size_t)e.second];
		if (!s.surf.HasPixels() || !s.sVisible) { m_layerRegionOk = false; return rg; }   // CSprite::Update 0x50b860 false
		if (s.sw == 0 || s.sh == 0) s.sflags |= 0x20;
	}
	for (const auto &e : l.items) {
		Piece &s = m_pieces[(size_t)e.second];
		unsigned f = s.sflags;
		if ((f >> 5) & 1) continue;
		if ((f >> 4) & 1) continue;
		if ((f >> 3) & 1) {
			rg.Add(s.Rect());
			s.sflags |= 0x20;
		} else if ((f >> 2) & 1) {
			rg.Add(s.Rect());
			rg.Add(s.PrevRect());
		} else if ((f >> 1) & 1) {
			rg.Add(s.Rect());
		}
	}
	for (const auto &e : l.items) m_pieces[(size_t)e.second].sflags &= ~(4u | 8u | 0x20u);
	return rg;
}

void OuterLayerObject::PaintLayers(bool full, int st, int lay)   // 0x462720 (M37: the drawing; st = the sprite flagged, lay = the piece redrawn)
{
	RefreshTrays(full);
	Piece *sp = st >= 0 && st < (int)m_pieces.size() ? &m_pieces[(size_t)st] : nullptr;
	Region rgn;
	auto segRect = [this](int i) {
		const SegmentCfg &s = m_cfg.segments[i];
		return RECT{s.minX, s.minY, s.maxX + 1, s.maxY + 1};   // CreateRectRgn(min, min, max + 1, max + 1)
	};
	int nseg = m_cfg.segmentCount < (int)m_layers.size() ? m_cfg.segmentCount : (int)m_layers.size();
	if (full) {
		if (sp) sp->sflags |= 0x10;
		rgn = Region(RECT{0, 0, m_image.Width(), m_image.Height()});
		m_view.BitBlt(0, 0, m_image.Width(), m_image.Height(), &m_image, 0, 0, kRopSrcCopy);
		for (int i = 0; i < nseg; i++) DrawLayerClipped(m_layers[(size_t)i], m_view, Region(segRect(i)));
	} else if (lay >= 0) {
		Piece &lp = m_pieces[(size_t)lay];
		RECT box = lp.Rect();
		Region r1(lp.segment >= 0 && lp.segment < 20 ? segRect(lp.segment) : RECT{});   // (the exe indexed the segments with m_segment as it is)
		r1.Intersect(box);
		rgn = r1;
		for (const RECT &c : rgn.Rects())   // ::BitBlt of the skin into the view under the clip rgn
			gdi::BitBlt(m_view, 0, 0, m_image.Width(), m_image.Height(), &m_image, 0, 0, kRopSrcCopy, 0, &c);
		// QUIRK kept: SelectClipRgn REPLACES the clip: every segment's sprites are drawn into the whole segment, not into rgn only
		for (int i = 0; i < nseg; i++) DrawLayerClipped(m_layers[(size_t)i], m_view, Region(segRect(i)));
	} else {
		if (sp) sp->sflags |= 8;
		for (int i = 0; i < nseg; i++) {
			Region r(segRect(i));
			Region lr = LayerUpdateRegion(m_layers[(size_t)i]);
			if (m_layerRegionOk) r.Intersect(lr);   // CombineRgn(r, r, NULL, RGN_AND) fails and leaves r whole
			rgn.Add(r);
		}
		for (const RECT &c : rgn.Rects())
			gdi::BitBlt(m_view, 0, 0, m_image.Width(), m_image.Height(), &m_image, 0, 0, kRopSrcCopy, 0, &c);
		if (sp) sp->sflags |= 0x10;
		for (int i = 0; i < nseg; i++) {
			Region r(segRect(i));
			r.Intersect(rgn);
			DrawLayerClipped(m_layers[(size_t)i], m_view, r);
		}
	}
	if (sp) sp->sflags &= ~0x10u;
	RECT box = rgn.Bounds();   // GetRgnBox (an empty region: 0, 0, 0, 0)
	RECT upd;
	if (!full) {
		if (!m_warp.QueryRect(box, upd)) return;
	} else {
		upd = RECT{0, 0, 0x21c, 0x21c};
	}
	// (m_cfg.debug & 1: DrawDebugOverlay: the designer's; Debug is 0 in every .ski of the disc)
	RedrawWindowRect(upd);
	if (full) InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void OuterLayerObject::Redraw(bool full, int st, int lay)   // 0x462d90
{
	PaintLayers(full, st, lay);
	UpdateWindow(m_hwndPuzzle);
}

void OuterLayerObject::RedrawSkinRect(RECT r)   // 0x462dc0 (r: puzzle-window pixels; the view's cells from its region-local corner)
{
	POINT pt{0, 0};
	RegionToLocal(POINT{r.left, r.top}, pt, 1);   // m_regions.ScreenToLocal(r, &pt, 1)
	if (!RectEmpty(r)) {
		m_warp.SetRangeA(&m_view, 0, 0);
		m_warp.SetRangeB(&m_work, r.left, r.top);
		m_warp.SetRangeX(pt.x, pt.y, r.right - r.left, r.bottom - r.top);
		m_warp.Render(0);
	}
	InvalidateRect(m_hwndPuzzle, &r, 0);
}

void OuterLayerObject::RedrawWindowRect(const RECT &r)   // 0x462e70 (view-local -> puzzle window: + the view region's corner)
{
	RECT t = r;
	RECT v = RegionRect(1);   // SkinRegions::LocalToScreen 0x51a3e0's inverse: + the region's left / top
	t.left += v.left;
	t.top += v.top;
	t.right += v.left;
	t.bottom += v.top;
	RedrawSkinRect(t);
}

void OuterLayerObject::RedrawUpdateRegion()   // 0x462ee0
{
	RECT rc{0, 0, 0, 0};
	if (GetUpdateRect(m_hwndPuzzle, &rc, 0)) RedrawSkinRect(rc);
}

void OuterLayerObject::LiftPiece(int i)   // 0x462f20
{
	m_dragGrab = POINT{-m_grabX, -m_grabY};
	BringPieceToFront(i);
	SetLiftedState(i);
	Redraw(false, -1);
}

void OuterLayerObject::OnDragEnd(int i)   // 0x462f80
{
	ClearTransientState(i);
	m_bDragOrigin = false;
	Redraw(false, -1);
}

void OuterLayerObject::OnDragBegin(int i)   // 0x462fb0
{
	Piece &p = m_pieces[(size_t)i];
	m_bDragOrigin = true;
	m_originPos = p.item.pos;
	m_originState = p.state;
	m_originSlot = p.slot;
	m_originSegment = p.segment;
	m_originZ = p.z;
}

void OuterLayerObject::RestorePieceOrigin(int i)   // 0x463000
{
	Piece &p = m_pieces[(size_t)i];
	bool save = p.item.notify;
	p.item.notify = false;
	ItemSetPos(i, m_originPos);
	p.SetPosition(m_originPos.x, m_originPos.y);
	p.item.notify = save;
	if (m_originState == 2) MovePieceTo(i, m_originState, m_originSlot);
	else MovePieceTo(i, m_originState, m_originSegment);
	m_bDragOrigin = false;
}

void OuterLayerObject::OnEscape()   // 0x463070 (QUIRK kept: the cursor's SCREEN point is handed to OnLButtonUp as a puzzle-window point)
{
	if (GetCapture()) {
		POINT pt{0, 0};
		GetCursorPos(&pt);
		OnLButtonUp(0, pt);
	}
}

void OuterLayerObject::OnDragMove(int i, POINT pt)   // 0x4630b0
{
	m_pieces[(size_t)i].SetPosition((float)(pt.x - m_dragGrab.x), (float)(pt.y - m_dragGrab.y));
}

void OuterLayerObject::OnPause()   // v12 0x463170
{
	OnEscape();
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	if (CButton *b = FindButton(0x1a0a)) b->Disable();
	if (CButton *b = FindButton(0x1a0b)) b->Disable();
	if (CButton *b = FindButton(0x1a0c)) b->Disable();
}

void OuterLayerObject::OnResume()   // v13 0x4633d0
{
	if (CButton *b = FindButton(0x1a0a))
		if (!m_bLocked) b->Enable();
	if (CButton *b = FindButton(0x1a0b)) b->Enable();
	if (CButton *b = FindButton(0x1a0c)) b->Enable();
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void OuterLayerObject::LoadSkinImage(const std::string &name, Directory *dir)   // 0x463510
{
	// M37: the pixels. PORT: the exe's dir == 0 branch (LoadFile from the current folder) is not reached (Start passes the puzzle's folder)
	if (!(dir && m_image.Load(name, dir, 0, 0, 1))) {
		m_image.Create(0x21c, 0x21c, 0x10);   // the 540 x 540 black stand-in
		RECT r{0, 0, 0x21c, 0x21c};
		m_image.FillRect(&r, 0);
	}
	m_image.SetBitDepth(0x10);
	m_view.Create(m_image.Width(), m_image.Height(), 0x10);
	m_imageW = m_image.Width();
	m_imageH = m_image.Height();
	m_viewW = m_view.Width();
	m_viewH = m_view.Height();
	// m_manip.m_boundsMin / m_boundsMax (0, 0) / (w - 1, h - 1): no play rule reads them
}

void OuterLayerObject::UpdateCaption()   // 0x463b90
{
	if (m_cfg.designer) m_host->Init("3D Skin Feb  1 2000 [DESIGNER MODE]");
	else m_host->Init("3D Skin");
	OnSetCursor();
}

void OuterLayerObject::UpdateSnapGrid()   // 0x463c40
{
	if (m_cfg.designer) { m_snap = Vec{0, 0}; return; }
	m_snap = Vec{m_cfg.positionSnap, m_cfg.positionSnap};
}

void OuterLayerObject::ResetPieceToInitial(int i)   // 0x463de0
{
	Piece &c = m_pieces[(size_t)i];
	const SpriteCfg &s = m_cfg.sprites[i];
	c.SetPosition((float)s.initialX, (float)s.initialY);
	bool sv = c.item.notify;
	c.item.notify = false;
	ItemSetPos(i, Vec{(float)s.initialX, (float)s.initialY});
	c.item.notify = sv;
	if (s.initialTray >= 0) {
		c.z = (float)s.initialTrayOrder;
		SetPieceInTray(i, s.initialTray);
	} else {
		c.z = (float)i;
		SetPieceOnBoard(i, IsPieceCorrect(i) ? 1 : 0, s.initialSegment);
	}
	c.rot = s.initialAngle / 90;
	RenderPieceRotation(i, false);
}

void OuterLayerObject::PlacePieceAtFinal(int i, bool z)   // 0x463f30
{
	Piece &c = m_pieces[(size_t)i];
	const SpriteCfg &s = m_cfg.sprites[i];
	c.SetPosition((float)s.finalX, (float)s.finalY);
	bool sv = c.item.notify;
	c.item.notify = false;
	ItemSetPos(i, Vec{(float)s.finalX, (float)s.finalY});
	c.item.notify = sv;
	MovePieceTo(i, 1, s.finalSegment);
	c.rot = s.finalAngle / 90;
	RenderPieceRotation(i, z);
	SelectFirstTrayPiece(z);
}

bool OuterLayerObject::SelectFirstTrayPiece(bool a)   // 0x464020
{
	int g = -1;
	for (int i = 0; g < 0 && i < 4; i++) {
		int o = m_trays[i].layer.Back();
		if (o >= 0 && o < m_cfg.objectCount) g = o;
	}
	if (g >= 0) {
		SelectPiece(g, a);
		SelectPiece(-1, a);
		return true;
	}
	return false;
}

void OuterLayerObject::RestartLevel()   // C3DSkinObject::Restart 0x4640c0
{
	m_bLocked = false;
	for (int i = 0; i < m_cfg.objectCount && i < (int)m_pieces.size(); i++) ResetPieceToInitial(i);
	{   // M37: the back buffer cleared to black (FillRect 0x47e390)
		RECT rc{0, 0, m_work.Width(), m_work.Height()};
		m_work.FillRect(&rc, 0);
	}
	SelectFirstTrayPiece(false);
	PaintLayers(true, -1);
	SetLessonStep(0);
	SetLessonStep(1);
}

void OuterLayerObject::SolveAll()   // 0x464170
{
	CheckSolved();
	for (int i = 0; i < m_cfg.objectCount && i < (int)m_pieces.size(); i++)
		if (!m_pieces[(size_t)i].correct) PlacePieceAtFinal(i, false);
	Redraw(true, -1);
	CheckSolved();
}

void OuterLayerObject::FreeLevel()   // 0x4641d0
{
	m_manipItems.clear();
	for (auto &l : m_layers) l.Clear();
	for (auto &t : m_trays) t.layer.Clear();
	m_floating.Clear();   // PORT: the floating layer is not emptied by the exe's FreeLevel (its sprite would dangle); only a re-load reaches here
	m_pieces.clear();
	m_layers.clear();
}

void OuterLayerObject::Nudge(int dx, int dy)   // NudgeSelectedLeft 0x464cf0 / Right 0x464e20 / Up 0x464f50 / Down 0x465080
{
	int i = Cur();
	if (i >= (int)m_pieces.size()) return;
	Piece &c = m_pieces[(size_t)i];
	int t = c.state;
	if (t == 0 || ((t == 1 || t == 4) && (t == 0 || t == 1 || t == 2))) {   // (QUIRK: a LOCKED piece is nudged too)
		// FLOAT: the new place is stored (SkP2 floats): pos -/+ size, then wrapped by the skin picture's size
		float q[2];
		q[0] = dx < 0 ? (float)((double)c.item.pos.x - c.item.size.x) : dx > 0 ? (float)((double)c.item.size.x + c.item.pos.x) : c.item.pos.x;
		q[1] = dy < 0 ? (float)((double)c.item.pos.y - c.item.size.y) : dy > 0 ? (float)((double)c.item.size.y + c.item.pos.y) : c.item.pos.y;
		double W = (double)(float)(unsigned)m_imageW, H = (double)(float)(unsigned)m_imageH;
		if (q[0] < 0.0f) q[0] = (float)(W + q[0]);
		else if (q[0] >= W) q[0] = (float)(q[0] - W);
		if (q[1] < 0.0f) q[1] = (float)(H + q[1]);
		else if (q[1] >= H) q[1] = (float)(q[1] - H);
		ItemSetPos(i, Vec{q[0], q[1]});
		SnapPiece(i, POINT{-1, -1});
		CheckSolved();
	}
}

int OuterLayerObject::PieceIndexInLayer(int i)   // 0x466b90
{
	Layer *g = ContainerOfPiece(i);
	if (!g || g == &g_nullLayer) return -1;
	return g->IndexFromBack(i);
}

void OuterLayerObject::SelectPiece(int c, bool flag)   // 0x466d40
{
	m_sel = c;
	if (c >= 0) {
		int old = m_selected;
		m_selected = c;
		if (old >= 0) RenderPieceRotation(old, flag);
		if (old != m_selected) {
			if (old >= 0 && m_pieces[(size_t)old].state == 0) {
				PlaySoundId(5);
				if (m_curState < 0) m_curState = 0;
				MovePieceTo(old, 2, m_curState);
			}
			m_curState = m_pieces[(size_t)m_selected].slot;
		}
		RenderPieceRotation(m_sel, flag);
	}
}

int OuterLayerObject::SegmentAtPoint(POINT p) const   // 0x466de0
{
	for (int i = 0; i < m_cfg.segmentCount && i < 20; i++) {
		const SegmentCfg &s = m_cfg.segments[i];
		if (p.x >= s.minX && p.x <= s.maxX && p.y >= s.minY && p.y <= s.maxY) return i;
	}
	return -1;
}

bool OuterLayerObject::SetPieceOnBoard(int i, int type, int idx)   // 0x466e50
{
	Piece &c = m_pieces[(size_t)i];
	if (c.segment == idx && c.state == type) return false;
	int t = c.state;
	if (t == 2) { if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true; }
	else if (t == 0 || t == 1 || t == 4) RedrawLayer(i);
	else if (t == 3 || t == 5) InvalidateDraggedPiece();
	ContainerOfPiece(i)->Remove(i);
	c.slot = -1;
	c.segment = idx;
	c.state = type;
	ContainerOfPiece(i)->Add(i, c.z);
	if (c.state != 1) c.item.flags &= ~2u;
	else c.item.flags |= 2;
	return true;
}

bool OuterLayerObject::SetPieceInTray(int i, int slot)   // 0x466f40
{
	Piece &c = m_pieces[(size_t)i];
	if (c.state == 2 && c.slot == slot) return false;
	int t = c.state;
	if (t == 2) { if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true; }
	else if (t == 0 || t == 1 || t == 4) RedrawLayer(i);
	else if (t == 3 || t == 5) InvalidateDraggedPiece();
	ContainerOfPiece(i)->Remove(i);
	c.slot = slot;
	c.segment = -1;
	c.state = 2;
	ContainerOfPiece(i)->Add(i, c.z);
	if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true;
	c.item.flags |= 2;
	return true;
}

bool OuterLayerObject::SetPieceFloating(int i, int t)   // 0x467020
{
	Piece &c = m_pieces[(size_t)i];
	unsigned v = (unsigned)c.state;
	if ((v == 3 || v == 5) && v == (unsigned)t) return false;
	if (v == 2) { if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true; }
	else if (v == 0 || v == 1 || v == 4) RedrawLayer(i);
	ContainerOfPiece(i)->Remove(i);
	c.state = t;
	ContainerOfPiece(i)->Add(i, c.z);
	c.item.flags |= 2;
	return true;
}

bool OuterLayerObject::MovePieceTo(int i, int type, int val)   // 0x4670c0
{
	switch (type) {
	case 0: case 1: case 4:
		if (val != -1) {
			SetPieceOnBoard(i, type, val);
			BringPieceToFront(i);
			return true;
		}
		break;
	case 2:
		if (val != -1) {
			SetPieceInTray(i, val);
			BringPieceToFront(i);
			return true;
		}
		break;
	case 5:
		SetPieceFloating(i, 5);
		m_pieces[(size_t)i].slot = val;
		return true;
	case 3:
		SetPieceFloating(i, 3);
		break;
	}
	return true;
}

void OuterLayerObject::BringPieceToFront(int i)   // 0x467170 (FLOAT: m_zNext - 0.2f stored)
{
	float f = (float)((double)m_zNext - kZStep);
	m_zNext = f;
	Piece &c = m_pieces[(size_t)i];
	c.z = f;
	ContainerOfPiece(i)->SetZ(i, c.z);
	ManipSetZ(i, c.z);
}

bool OuterLayerObject::SetLiftedState(int i)   // 0x4671c0
{
	Piece &c = m_pieces[(size_t)i];
	if (c.state == 3 || c.state == 4 || c.state == 5) return false;
	OnDragBegin(i);
	switch (c.state) {
	case 0:
		c.state = 4;
		return true;
	case 1:
		return false;
	case 2:
		ContainerOfPiece(i)->Remove(i);
		if (c.slot >= 0 && c.slot < 4) m_trays[c.slot].dirty = true;
		c.state = 5;
		ContainerOfPiece(i)->Add(i, c.z);
		return true;
	default:
		return false;
	}
}

bool OuterLayerObject::ClearTransientState(int i)   // 0x467270
{
	Piece &c = m_pieces[(size_t)i];
	int t = c.state;
	if (t != 0 && t != 1 && t != 2) {
		switch (t) {
		case 3:
			PlaySoundId(5);
			RestorePieceOrigin(i);
			break;
		case 4:
			c.state = 0;
			return true;
		case 5:
			SetPieceInTray(i, c.slot);
			BringPieceToFront(i);
			return true;
		}
	}
	return false;
}

Layer *OuterLayerObject::ContainerOfPiece(int i)   // 0x4672e0
{
	Piece &c = m_pieces[(size_t)i];
	switch (c.state) {
	case 0: case 1: case 4:
		if (c.segment >= 0 && c.segment < (int)m_layers.size()) return &m_layers[(size_t)c.segment];
		return &g_nullLayer;
	case 2:
		if (c.slot >= 0 && c.slot < 4) return &m_trays[c.slot].layer;
		return &g_nullLayer;
	case 3: case 5:
		return &m_floating;
	default:
		return &g_nullLayer;
	}
}

void OuterLayerObject::RotateSelected(bool fwd)   // 0x467370
{
	if (m_cfg.enableRotation == 0) return;
	PlaySoundId(4);
	int c = Cur();
	if (c >= (int)m_pieces.size()) return;
	Piece &p = m_pieces[(size_t)c];
	if (fwd) {   // RotationStepUp 0x467410
		p.rot--;
		if (p.rot < 0) p.rot = 3;
	} else {     // RotationStepDown 0x4673e0
		p.rot++;
		if (p.rot > 3) p.rot = 0;
	}
	RenderPieceRotation(c, true);
	SnapPiece(c, POINT{-1, -1});
	CheckSolved();
}

bool OuterLayerObject::SnapPiece(int i, POINT pt)   // 0x467440
{
	Piece &it = m_pieces[(size_t)i];
	if (it.state != 0) return false;
	Vec sz = it.item.size;
	Vec step{(float)(unsigned)it.sw, (float)(unsigned)it.sh};
	ItemSetPosSnapped(i, it.item.pos, step);
	Vec v = it.item.pos;
	// FLOAT: the clamp's compares in registers; the corrected coordinate stored (float)
	if (v.x < 0.0f) v.x = 0.0f;
	else if ((double)(float)(unsigned)m_viewW <= v.x) v.x = (float)((double)v.x - (double)(unsigned)it.sw);
	if (v.y < 0.0f) v.y = 0.0f;
	else if ((double)(float)(unsigned)m_viewH <= v.y) v.y = (float)((double)v.y - (double)(unsigned)it.sh);
	ItemSetPosSnapped(i, v, Vec{(float)(unsigned)it.sw, (float)(unsigned)it.sh});
	v = it.item.pos;
	if (SegmentAtPoint(POINT{Trunc(v.x), Trunc(v.y)}) != it.segment) {
		if (pt.x != -1 || pt.y != -1) {
			Vec q{(float)pt.x, (float)pt.y};
			unsigned w = (unsigned)it.sw;
			q.x = (float)((double)w * std::floor((double)q.x / (double)w));
			unsigned h = (unsigned)it.sh;
			q.y = (float)((double)h * std::floor((double)q.y / (double)h));
			ItemSetPosSnapped(i, q, Vec{(float)(unsigned)it.sw, (float)(unsigned)it.sh});
		}
	}
	POINT c{Trunc(it.item.pos.x), Trunc(it.item.pos.y)};
	const SpriteCfg &s = m_cfg.sprites[i];
	RECT rc{s.finalX, s.finalY, Trunc((double)s.finalX + sz.x), Trunc((double)s.finalY + sz.y)};
	if (PtIn(rc, c)) {
		if ((double)(float)((double)it.rot * 90.0) == (double)s.finalAngle && it.segment == s.finalSegment) {
			PlaySoundId(2);
			RedrawLayer(i);
			PlacePieceAtFinal(i, true);
			return true;
		}
	}
	return false;
}

bool OuterLayerObject::IsPieceCorrect(int i) const   // 0x4677b0
{
	const Piece &c = m_pieces[(size_t)i];
	if ((c.sflags >> 4) & 1) return true;
	const SpriteCfg &s = m_cfg.sprites[i];
	float px = (float)s.finalX, py = (float)s.finalY;
	return px == c.item.pos.x && c.item.pos.y == py && (float)((double)c.rot * kNinety) == (float)s.finalAngle && c.segment == s.finalSegment;
}

int OuterLayerObject::TrayTopPieceAtPoint(int tray, POINT pt)   // 0x467860
{
	int g = m_trays[tray].layer.Back();
	if (g >= 0) {
		RECT r = m_pieces[(size_t)g].Rect();
		if (PtIn(r, pt)) return g < m_cfg.objectCount ? g : -1;   // PieceFromSprite 0x4679b0
	}
	return -1;
}

int OuterLayerObject::FindPieceAtPoint(POINT pt)   // 0x4678d0
{
	int k = SegmentAtPoint(pt);
	for (int i = 0; i < m_cfg.objectCount && i < (int)m_pieces.size(); i++) {
		const SpriteCfg &s = m_cfg.sprites[i];
		Vec sz = m_pieces[(size_t)i].item.size;
		RECT rc{s.finalX, s.finalY, Trunc((double)s.finalX + sz.x), Trunc((double)s.finalY + sz.y)};
		if (s.finalSegment == k && PtIn(rc, pt)) return i;
	}
	return -1;
}

bool OuterLayerObject::LoadSounds()   // 0x467a00
{
	if (m_host->IsAudioAvailable()) {
		m_bSound = true;
		static const uint32_t ids[9] = {0x1900, 0x1901, 0x1902, 0x1903, 0x1904, 0x1905, 0x1906, 0x1908, 0x1909};
		for (uint32_t id : ids) {
			std::string s;
			if (!ExeText(id, s) || !Music_LoadSound((int)id, s, m_dirType)) m_bSound = false;
		}
	} else {
		m_bSound = false;
	}
	return m_bSound;
}

void OuterLayerObject::UnloadSounds()   // 0x467c70
{
	static const int ids[9] = {0x1900, 0x1901, 0x1902, 0x1903, 0x1904, 0x1905, 0x1906, 0x1908, 0x1909};
	for (int id : ids) Music_FreeSound(id);
}

void OuterLayerObject::PlaySoundId(int which)   // 0x467cd0
{
	if (!m_bSound) return;
	static const int ids[9] = {0x1900, 0x1901, 0x1902, 0x1903, 0x1904, 0x1905, 0x1906, 0x1908, 0x1909};
	if (which >= 0 && which <= 8) Music_PlaySound(ids[which]);
}

void OuterLayerObject::OnScroll(int tray, bool up)   // C3DSkinTray::OnScrollUp 0x467e50 / OnScrollDown 0x467ee0
{
	Tray &s = m_trays[tray];
	int a = s.layer.Back(), b = s.layer.Front();
	if (a >= 0 && b >= 0) {
		PlaySoundId(3);
		if (a != b) {
			if (up) {
				s.layer.Remove(a);
				s.layer.Add(a, (float)((double)s.layer.GetZ(b) + kZStep));
			} else {
				s.layer.Remove(b);
				s.layer.Add(b, (float)((double)s.layer.GetZ(a) - kZStep));
			}
			s.dirty = true;
		}
		int c = s.layer.Back();
		SelectPiece(c < m_cfg.objectCount ? c : -1, true);
		SelectPiece(-1, true);
		RefreshTrays(false);
	}
}

// ---------------------------------------------------------------- the notifier (CSpriteMNotifier)
void OuterLayerObject::NotifyOnSelect(int i)   // 0x461170
{
	if (Cur() != i) PlaySoundId(0);
	SelectPiece(i, true);
}

void OuterLayerObject::NotifyOnEvent(int i, int code)   // 0x4611b0
{
	Piece &p = m_pieces[(size_t)i];
	if (code == 1) {
		p.SetPosition(p.item.pos.x, p.item.pos.y);
		Redraw(false, -1);
	} else if (code == 2) {
		RenderPieceRotation(i, true);
	}
}

bool OuterLayerObject::NotifyHitTest(int i, Vec)   // 0x461210
{
	const Piece &p = m_pieces[(size_t)i];
	if (!m_bMulti && p.state == 1) return false;
	return true;   // no mask (HasMask 0 on the whole disc: the piece's picture has no 1-bit mask, `if (!s) return 1`)
}

// ---------------------------------------------------------------- the manipulator
bool OuterLayerObject::ItemSetPos(int i, Vec v)   // SkinItem::SetPos 0x517c40
{
	Item &it = m_pieces[(size_t)i].item;
	Vec old = it.pos;
	it.pos = v;
	bool o = it.notify;
	it.notify = false;
	bool r = false;
	if (it.pos.x != old.x || it.pos.y != old.y) {   // (the notifier's veto slot 1 answers true)
		if (o) NotifyOnEvent(i, 1);
		r = true;
	} else {
		it.pos = old;
	}
	it.notify = o;
	return r;
}

bool OuterLayerObject::ItemSetPosSnapped(int i, Vec off, Vec step)   // SkinItem::SetPosSnapped 0x517ce0
{
	// FLOAT: (anchor + off + step x 0.5) / step in registers (0.5 a double), floor, __ftol; the new coordinate idx x step - anchor stored
	Item &it = m_pieces[(size_t)i].item;
	int s0 = it.posIdx[0], s1 = it.posIdx[1];
	Vec old = it.pos;
	int ix = Trunc(std::floor(((double)it.anchor.x + off.x + (double)step.x * 0.5) / step.x));
	it.posIdx[0] = ix;
	it.pos.x = (float)((double)ix * step.x - it.anchor.x);
	int iy = Trunc(std::floor(((double)it.anchor.y + off.y + (double)step.y * 0.5) / step.y));
	it.posIdx[1] = iy;
	it.pos.y = (float)((double)iy * step.y - it.anchor.y);
	bool o = it.notify;
	it.notify = false;
	bool r = false;
	if (it.pos.x == old.x && it.pos.y == old.y) {
		it.posIdx[0] = s0;
		it.posIdx[1] = s1;
		it.pos = old;
	} else {
		if (o) NotifyOnEvent(i, 1);
		r = true;
	}
	it.notify = o;
	return r;
}

void OuterLayerObject::ItemSelect(int i, bool on)   // SkinItem::Select (the notifier's slot 4 is the empty 0x423bf0)
{
	Item &it = m_pieces[(size_t)i].item;
	if (on) it.flags |= 1;
	else it.flags &= ~1u;
}

void OuterLayerObject::ManipInsertByZ(int i, float z)   // 0x518930
{
	auto it = m_manipItems.begin();
	while (it != m_manipItems.end() && m_pieces[(size_t)*it].item.z < z) ++it;
	m_pieces[(size_t)i].item.z = z;
	m_manipItems.insert(it, i);
}

void OuterLayerObject::ManipSetZ(int i, float key)   // 0x519d60
{
	auto it = m_manipItems.begin();
	while (it != m_manipItems.end() && *it != i) ++it;
	if (it == m_manipItems.end()) return;
	m_manipItems.erase(it);
	auto j = m_manipItems.begin();
	while (j != m_manipItems.end() && m_pieces[(size_t)*j].item.z < key) ++j;
	m_pieces[(size_t)i].item.z = key;
	m_manipItems.insert(j, i);
}

bool OuterLayerObject::ManipBeginTrayDrag(int i, const float d[2])   // 0x518a10
{
	if (m_manipCur >= 0) ItemSelect(m_manipCur, false);
	m_manipCur = i;
	ItemSelect(i, true);
	m_manipMode = 1;
	m_manipMoved = true;
	m_pressX = Trunc(d[0]);
	m_pressY = Trunc(d[1]);
	m_grabX = Trunc(d[0]);
	m_grabY = Trunc(d[1]);
	Item &s = m_pieces[(size_t)i].item;
	s.flags = (s.flags & ~0xf0u) | 0x10u;   // SetMode(1)
	s.savedPos = s.pos;
	s.savedZ = s.z;
	s.savedPivot = s.pivot;
	s.savedSize = s.size;
	s.savedAngle = s.angle;
	if (s.notify) NotifyOnSelect(i);
	return true;
}

bool OuterLayerObject::ManipBeginManipulate(int i, Vec pt)   // 0x518af0 (mode 1, adding 0, selection mode 0)
{
	Item &e = m_pieces[(size_t)i].item;
	if (!(e.flags & 1) && m_manipCur >= 0) ItemSelect(m_manipCur, false);
	m_manipCur = i;
	ItemSelect(i, true);
	m_manipMoved = false;
	m_pressX = Trunc(pt.x);
	m_pressY = Trunc(pt.y);
	m_manipMode = 1;
	{
		Vec d{(float)((double)e.pos.x - pt.x), (float)((double)e.pos.y - pt.y)};   // SkinVec(pos - pt) stored, copied (0x519ef0)
		m_grabX = Trunc(d.x);
		m_grabY = Trunc(d.y);
	}
	e.flags = (e.flags & ~0xf0u) | 0x10u;   // SetMode(1)
	e.savedPos = e.pos;                      // SaveState 0x517c00
	e.savedZ = e.z;
	e.savedPivot = e.pivot;
	e.savedSize = e.size;
	e.savedAngle = e.angle;
	if (e.notify) NotifyOnSelect(i);
	return true;
}

namespace {
// SkinItem::ScreenToLocal 0x5182d0 at angle 0 (the play never turns an item: m_angle stays 0; the designer's rotate mode is dead): the point
// minus the centre (pos + pivot, stored), plus the centre again; FLOAT: cos 0 = 1, sin 0 = 0 of the exe's degree functions, each term stored
Vec ToLocal(const Item &e, Vec pt)
{
	float cx = (float)((double)e.pos.x + e.pivot.x), cy = (float)((double)e.pivot.y + e.pos.y);
	float dx = (float)((double)pt.x - cx), dy = (float)((double)pt.y - cy);
	return Vec{(float)((double)dx + cx), (float)((double)dy + cy)};
}
} // namespace

bool OuterLayerObject::ManipClickSelect(int x, int y)   // 0x518f80 (mode 1, adding 0)
{
	if (m_manipMode != 0) return false;
	Vec pt{(float)x, (float)y};
	for (int i : m_manipItems) {
		Item &e = m_pieces[(size_t)i].item;
		if (!e.Visible()) continue;
		Vec q = ToLocal(e, pt);
		float ex = (float)((double)e.pos.x + e.size.x), ey = (float)((double)e.pos.y + e.size.y);   // Add 0x519fa0
		if (q.x < ex && q.y < ey && q.x > e.pos.x && q.y > e.pos.y) {   // Less (inline) and Greater 0x519f70: STRICT on every side
			if (!e.notify || NotifyHitTest(i, pt))
				if (ManipBeginManipulate(i, pt)) return true;
		}
	}
	for (int i : m_manipItems)   // adding == 0: every selected item deselected
		if (m_pieces[(size_t)i].item.flags & 1) ItemSelect(i, false);
	return false;
}

bool OuterLayerObject::ManipHitTest(int x, int y, int *out)   // 0x519120
{
	if (m_manipMode != 0) return false;
	Vec pt{(float)x, (float)y};
	for (int i : m_manipItems) {
		Item &s = m_pieces[(size_t)i].item;
		if (!s.Visible()) continue;
		Vec q = ToLocal(s, pt);
		float cx = (float)((double)s.pos.x + s.size.x), cy = (float)((double)s.pos.y + s.size.y);
		if (q.x < cx && q.y < cy && q.x > s.pos.x && q.y > s.pos.y && (!s.notify || NotifyHitTest(i, pt))) {
			if (out) *out = i;
			return true;
		}
	}
	if (out) *out = -1;
	return false;
}

bool OuterLayerObject::ManipEndManipulate()   // 0x519280 (selection mode 0)
{
	if (m_manipMode == 0) return false;
	if (m_manipCur >= 0 && m_pieces[(size_t)m_manipCur].item.notify) SelectPiece(-1, true);   // the notifier's slot 3 0x461200
	m_manipMode = 0;
	if (m_manipCur >= 0) ItemSelect(m_manipCur, false);
	m_manipCur = -1;
	return true;
}

bool OuterLayerObject::ManipDrag(int x, int y)   // 0x519460 (mode 1: the only mode the play starts)
{
	bool ret = false;
	m_prevX = m_curX;
	m_curX = x;
	m_prevY = m_curY;
	m_curY = y;
	if (m_manipMode == 1 && m_manipCur >= 0) {
		if (!m_manipMoved) {   // the 3-pixel dead zone after a press on the object (a tray press starts moved)
			if (std::abs(x - m_pressX) >= 3 || std::abs(y - m_pressY) >= 3) m_manipMoved = true;
			if (!m_manipMoved) return false;
		}
		Vec base{(float)(m_grabX + x), (float)(m_grabY + y)};
		if (!(m_snap.x == 0.0f && m_snap.y == 0.0f)) ret = ItemSetPosSnapped(m_manipCur, base, m_snap);
		else ret = ItemSetPos(m_manipCur, base);
	}
	return ret;
}

// ---------------------------------------------------------------- TU 33: the window side
void OuterLayerObject::TrayButtonMouse(int tray, UINT msg, POINT pt)   // C3DSkinTray::ForwardMouse 0x468310: CScrButton::WndProc 0x470bb0 of both arrows
{
	Tray &t = m_trays[tray];
	for (int k = 0; k < 2; k++) {
		Tray::Button &b = k == 0 ? t.up : t.down;
		switch (msg) {
		case WM_MOUSEMOVE:
			if (b.pressed) {
				bool in = PtIn(b.rc, pt);
				if (in != b.lit) { b.lit = in; InvalidateRect(m_hwndPuzzle, &b.rc, 0); }
			} else if (PtIn(b.rc, pt)) {
				if (!b.hover && ((GetCapture() == m_hwndPuzzle) ^ !b.pressed)) { b.hover = true; InvalidateRect(m_hwndPuzzle, &b.rc, 0); }
			} else if (b.hover) {
				b.hover = false;
				InvalidateRect(m_hwndPuzzle, &b.rc, 0);
			}
			break;
		case WM_LBUTTONDOWN:
			if (PtIn(b.rc, pt)) {
				SetCapture(m_hwndPuzzle);
				b.lit = true;
				b.pressed = true;
				InvalidateRect(m_hwndPuzzle, &b.rc, 0);
			}
			break;
		case WM_LBUTTONUP:
			if (!b.pressed) break;
			b.lit = false;
			b.pressed = false;
			ReleaseCapture();
			InvalidateRect(m_hwndPuzzle, &b.rc, 0);
			if (PtIn(b.rc, pt)) OnScroll(tray, k == 0);   // type 1: OnClick -> the callback (0x19c9 up, 0x19ca down)
			break;
		}
	}
}

void OuterLayerObject::OnLButtonDown(WPARAM keys, POINT pt)   // 0x46ad70
{
	POINT p{0, 0};
	int k = RegionHit(pt);
	RegionToLocal(pt, p, k);
	switch (k) {
	case 1: {
		unsigned short n = 0;
		if (m_warp.GetArrow(p, &n) && (short)n > 0) {
			SelectCamera((short)n);
			return;
		}
		if (m_bLocked) break;
		POINT q{0, 0};
		if (!m_warp.GetCell(p, q)) break;
		if (m_bHint || (m_host->GetFlag4B1() && (keys & 8))) {
			int s = -1;
			if (ManipHitTest(q.x, q.y, &s) && s >= 0) {
				if (m_bHint) {
					m_host->AfterHintUsed(true);
					ShowHint(false);
				}
				PlacePieceAtFinal(s, true);
				Redraw(false, -1);
				CheckSolved();
				return;
			}
		}
		if (keys & 4) {   // Shift (QUIRK kept: the VIEW-LOCAL point is hit-tested as a skin point)
			m_bDrag = false;
			if (ManipClickSelect(p.x, p.y)) LiftPiece(m_sel);
			else PlaySoundId(7);
			SetCapture(m_hwndPuzzle);
			return;
		}
		m_bDrag = true;
		if (m_host->GetFlag4B1() && (keys & 8)) {   // dead in the retail game (GetFlag4B1 = 0)
			m_bMulti = true;
			for (Piece &c : m_pieces) if (c.state == 1) c.item.flags &= ~2u;   // SetLockedPiecesClickThrough 0x4630f0
		}
		if (ManipClickSelect(q.x, q.y)) {
			if (m_bMulti && m_pieces[(size_t)m_sel].state == 1) m_pieces[(size_t)m_sel].state = 0;
			LiftPiece(m_sel);
		} else {
			int id;
			if (m_bMulti && (id = FindPieceAtPoint(q)) >= 0) {
				PlacePieceAtFinal(id, true);
				Redraw(false, -1);
				CheckSolved();
			} else {
				PlaySoundId(7);
			}
		}
		if (m_bMulti)
			for (Piece &c : m_pieces) if (c.state == 1) c.item.flags |= 2;   // SetLockedPiecesPickable 0x463130
		SetCapture(m_hwndPuzzle);
		return;
	}
	case 2: case 3: case 4: case 5: {
		int b = k - 2;
		int pc = TrayTopPieceAtPoint(b, pt);
		if (pc >= 0) {
			if (!m_bHint && !(m_host->GetFlag4B1() && (keys & 8))) {
				RECT r = m_pieces[(size_t)m_trays[b].layer.Back()].Rect();
				float fd[2] = {(float)(r.left - pt.x), (float)(r.top - pt.y)};
				m_bDrag = true;
				ManipBeginTrayDrag(pc, fd);
				LiftPiece(m_sel);
				SetCapture(m_hwndPuzzle);
				return;
			}
			if (m_bHint) {
				m_host->AfterHintUsed(true);
				ShowHint(false);
			}
			PlacePieceAtFinal(pc, true);
			Redraw(false, -1);
			CheckSolved();
			return;
		}
		TrayButtonMouse(b, WM_LBUTTONDOWN, pt);
		return;
	}
	default:
		break;
	}
	PlaySoundId(7);   // fail: outside the regions, a locked puzzle, a view pixel without a cell
}

void OuterLayerObject::OnLButtonUp(WPARAM, POINT pt)   // 0x46b1b0
{
	int k = RegionHit(pt);
	if (k >= 2 && k <= 5) TrayButtonMouse(k - 2, WM_LBUTTONUP, pt);
	if (!m_bLocked && GetCapture()) {
		ReleaseCapture();
		POINT p{0, 0};
		RegionToLocal(pt, p, k);
		int g = m_sel;
		if (g >= 0) OnDragEnd(g);
		if (m_bDrag) m_warp.GetCell(p, p);   // (QUIRK kept: a tray-local point is looked up in the view's map too)
		ManipEndManipulate();
		SelectPiece(-1, true);
		if (g >= 0) {
			if (m_pieces[(size_t)g].state == 2) {
				PlaySoundId(1);
				SetLessonStep(5);
			} else if (SnapPiece(g, p)) {
				if (!SetLessonStep(4)) SetLessonStep(3);
			}
		}
		m_bMulti = false;
		CheckSolved();
	}
}

void OuterLayerObject::OnMouseMove(WPARAM, POINT pt)   // 0x46b3c0
{
	if (GetCapture() != nullptr) OnSetCursor();
	POINT v{0, 0};
	int r = RegionHit(pt);
	RegionToLocal(pt, v, r);
	switch (r) {
	case 1:
		if (!m_bLocked) {
			if (m_bDrag) {
				if (m_warp.GetCell(v, v)) {
					if (m_sel >= 0) MovePieceTo(m_sel, 4, SegmentAtPoint(v));
					ManipDrag(v.x, v.y);
					InvalidateDraggedPiece();
					return;
				}
				if (m_sel >= 0) {
					MovePieceTo(m_sel, 3, 0);
					OnDragMove(m_sel, pt);
					InvalidateDraggedPiece();
					return;
				}
			} else {
				ManipDrag(v.x, v.y);
				InvalidateDraggedPiece();
				return;
			}
		}
		break;
	case -1:
		if (m_sel >= 0) {
			MovePieceTo(m_sel, 3, 0);
			OnDragMove(m_sel, pt);
			InvalidateDraggedPiece();
			return;
		}
		break;
	case 2: case 3: case 4: case 5:
		if (m_sel >= 0) {
			MovePieceTo(m_sel, 5, r - 2);
			OnDragMove(m_sel, pt);
		}
		TrayButtonMouse(r - 2, WM_MOUSEMOVE, pt);
		if (r != 5) {
			InvalidateDraggedPiece();
			return;
		}
		break;
	}
	InvalidateDraggedPiece();
}

bool OuterLayerObject::OnSetCursor()   // 0x46b750 (the cursors are the drawing's; the status texts are the rules')
{
	POINT pt{0, 0}, q{0, 0};
	GetCursorPos(&pt);
	ScreenToClient(m_hwndPuzzle, &pt);
	int r = RegionHit(pt);
	RegionToLocal(pt, q, r);
	if (r == 1) {
		unsigned short v = 0;
		if (m_warp.GetArrow(q, &v) && (short)v > 0) {
			StatusBarSetTextId((unsigned)((short)v + 0x1869));   // f_004fef00
			return true;
		}
		StatusBarSetText("");   // f_004fee60(g_005ba3c8)
		return true;
	}
	return true;
}

void OuterLayerObject::OnKeyDown(unsigned key)   // 0x46b910 (the designer keys are gated by GetFlag4B1 = 0: sound 8)
{
	if (m_bLocked) return;
	switch (key) {
	case VK_ESCAPE: OnEscape(); break;
	case VK_LEFT: Nudge(-1, 0); break;
	case VK_RIGHT: Nudge(1, 0); break;
	case VK_UP: Nudge(0, -1); break;
	case VK_DOWN: Nudge(0, 1); break;
	case VK_PRIOR: RotateSelected(false); break;
	case VK_NEXT: RotateSelected(true); break;
	case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
		SelectCamera((int)(key - '0'));
		break;
	case VK_SPACE: case 'B': case 'C': case 'D': case 'I': case 'L': case 'M': case 'R': case 'S': case 'V': case 'W': case 'X':
		PlaySoundId(8);
		break;
	case VK_F1:   // ShowHelp 0x466c50 (not the designer's)
		ShowMessage("No help available", "Help");
		break;
	default:
		CBasePuzzle::HandleMsg(m_hwndPuzzle, WM_KEYDOWN, key, 0);
		break;
	}
}

void OuterLayerObject::OnMouseWheel(short d)   // 0x46c230
{
	if (m_bLocked) return;
	if (d >= 0x78) { RotateSelected(true); return; }
	if (d <= -0x78) RotateSelected(false);
}

LRESULT OuterLayerObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x46c260
{
	if (m_host->GetPauseCount() > 0 && msg != WM_PAINT && msg != WM_SETCURSOR) return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	auto pt = [lp]() { return POINT{(int)(short)(lp & 0xffff), (int)(short)((lp >> 16) & 0xffff)}; };
	switch (msg) {
	case WM_PAINT: {
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		OnPaint(ps);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_SETCURSOR:
		return OnSetCursor() ? 1 : 0;
	case WM_KEYDOWN:
		OnKeyDown((unsigned)wp);
		return 0;
	case WM_MOUSEMOVE:
		OnMouseMove(wp, pt());
		return 0;
	case WM_LBUTTONDOWN:
		OnLButtonDown(wp, pt());
		return 0;
	case WM_LBUTTONUP:
		OnLButtonUp(wp, pt());
		return 0;
	case WM_RBUTTONDOWN:   // OnRButtonDown 0x46b8f0
		if (!m_bLocked) RotateSelected(true);
		return 0;
	case WM_RBUTTONUP:     // OnRButtonUp 0x574460 (an empty member)
		return 0;
	case WM_MOUSEWHEEL:
		OnMouseWheel((short)((wp >> 16) & 0xffff));
		return 0;
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

void OuterLayerObject::OnPaint(PAINTSTRUCT &ps)   // 0x46c010 (M37)
{
	if (m_bNoPaint) return;
	if (m_host->GetPauseCount() > 0) {
		PaintBackdropDC(ps.hdc);
		return;
	}
	HDC dc = ps.hdc;
	int src = m_floating.Back();   // IntList::Back 0x50cfc0: the floating layer's last sprite
	bool hadClip = dc->clipped;
	Region saved = dc->clip;
	if (src >= 0) {
		// the floating piece's rectangle taken out of the clip (ExtSelectClipRgn RGN_DIFF): the back buffer is not copied under it
		m_bClip = true;
		RECT r = RectOffset(m_pieces[(size_t)src].Rect(), dc->origin.x, dc->origin.y);
		if (!dc->clipped) {
			dc->clipped = true;
			dc->clip = Region(RECT{0, 0, dc->surface.Width(), dc->surface.Height()});
		}
		dc->clip.Subtract(r);
	} else {
		m_bClip = false;
	}
	if (m_host->GetPauseCount() <= 0)   // C3DSkinTray::PaintButtons 0x4682f0: both arrows of every tray into the back buffer
		for (Tray &t : m_trays) {
			t.up.Draw(m_work);
			t.down.Draw(m_work);
		}
	if (m_work.HasPixels()) {
		RECT rc = ps.rcPaint;
		HDC wdc = CreateSurfaceDC(m_work);
		BitBlt(dc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, wdc, rc.left, rc.top, kRopSrcCopy);
		DeleteDC(wdc);
	}
	if (m_bClip) {
		// ExtSelectClipRgn RGN_OR with the rectangle: the clip as before; then the piece by CSprite::DrawToDC 0x50ba00 (BltToDC 0x481a50)
		dc->clipped = hadClip;
		dc->clip = saved;
		Piece &p = m_pieces[(size_t)src];
		if (p.sVisible && p.surf.HasPixels()) {
			HDC sdc = CreateSurfaceDC(p.surf);
			if (p.surf.HasMask() && p.surf.Mask()) {
				HDC mdc = CreateSurfaceDC(*p.surf.Mask());
				BitBlt(dc, Trunc(p.sx), Trunc(p.sy), p.sw, p.sh, mdc, 0, 0, kRopSrcAnd);
				BitBlt(dc, Trunc(p.sx), Trunc(p.sy), p.sw, p.sh, sdc, 0, 0, kRopSrcPaint);
				DeleteDC(mdc);
			} else {
				BitBlt(dc, Trunc(p.sx), Trunc(p.sy), p.sw, p.sh, sdc, 0, 0, kRopSrcCopy);
			}
			DeleteDC(sdc);
		}
	}
	// (m_cfg.debug & 2: DrawDebugOverlay: the designer's; Debug is 0 in every .ski of the disc)
	PaintOverlays(dc);
}

void OuterLayerObject::OnButton(int msg)   // v20 0x46c1c0
{
	if (msg == 0x1a0a) {
		if (!m_bLocked) RotateSelected(true);
	} else if (msg == 0x1a0b) {
		SelectCamera((m_nCamera + 2) % 4 + 1);
	} else if (msg == 0x1a0c) {
		SelectCamera(m_nCamera % 4 + 1);
	}
}

bool OuterLayerObject::Restart()   // v27 0x46c480
{
	RestartLevel();
	Redraw(true, -1);
	return true;
}

void OuterLayerObject::AutoSolve()   // v22 0x46c4a0
{
	if (!m_bLocked) SolveAll();
}

bool OuterLayerObject::SaveState(Directory *dir)   // v26 0x46c4b0 (QUIRK kept: the selection, or piece 0, goes INTO a tray first)
{
	int c = Cur();
	if (c >= (int)m_pieces.size()) return false;
	if (m_curState < 0) m_curState = 0;
	MovePieceTo(c, 2, m_curState);
	return SaveSki(dir, "3DSkin.ski");   // CITY1: g_589534 = "3DSkin.ski" (the exe's .rdata at 0x589534; the port had "" -> ".ski")
}

bool OuterLayerObject::SetLessonStep(int n)   // 0x46c550
{
	if (!m_lessonMode) return false;
	if (n == 0) {
		m_nLessonStep = 0;
		UpdateWindow(m_hwndPuzzle);
		ShowTip("", kPromptPos, 0x202, 1);
		RedrawUpdateRegion();   // M37
		return true;
	}
	if (m_nLessonStep + 1 == n) {
		m_nLessonStep = n;
		std::string s;
		if (!LangText((uint32_t)(m_nLessonStep + 0x183f), s)) return false;
		UpdateWindow(m_hwndPuzzle);
		ShowTip(s, kPromptPos, 0x202, 1);
		RedrawUpdateRegion();   // M37
		return true;
	}
	return false;
}

void OuterLayerObject::SelectCamera(int n)   // 0x46c6b0 (PORT: no view cache: the view comes from the puzzle folder every time)
{
	// (M37: the view cache 0x468350 .. 0x468680 keeps each loaded view in %TEMP%\skin_tmp as a single .rtrt file and reads it from there the
	// next time; LoadFile gives the same cells, shading bytes and packed colours as the folder, the folder is made empty at Start and removed
	// at the end of the puzzle: no picture can show the cache, so the port loads from the puzzle's folder every time (docs/PORT_M37.md))
	if (n >= 0 && n <= 15 && m_warp.Load(m_dirPuzzle, kCameraFiles[n])) {
		PlaySoundId(6);
		m_warp.BuildIndex(m_image.Width(), m_image.Height(), 0, 0);   // M37
		Redraw(true, -1);
	}
	m_nCamera = n;
	if (n == m_cfg.initialCamera) SetLessonStep(2);
}

void OuterLayerObject::ShowHint(bool on)   // v25 0x46c7d0
{
	if (on) {
		m_bHint = true;
		std::string s;
		LangText(0x183e, s);
		ShowPrompt(s, kPromptPos, 0x202);
		return;
	}
	m_bHint = false;
	UpdateWindow(m_hwndPuzzle);
	ShowPrompt("", kPromptPos, 0x202);
	RedrawUpdateRegion();   // M37
}

// ================================================================ the hook's texts (build/REF27/hook/testhook.cpp)
namespace {
int F2i(float f) { return (int)(f < 0 ? (double)f - 0.5f : (double)f + 0.5f); }   // th_f2i (its float argument)
}

std::string HookStateText(OuterLayerObject &o)   // th_olstate
{
	char line[400];
	std::string t;
	int n = o.m_cfg.objectCount < 0 ? 0 : o.m_cfg.objectCount > 100 ? 100 : o.m_cfg.objectCount;
	auto idx = [&](int i) { return i >= 0 && i < n ? i : -1; };
	std::snprintf(line, sizeof line, "outerlayer: pieces %d camera %d lesson %d hint %d solved %d locked %d designer %d dragging %d selected %d curtray %d "
	              "manip %d segments %d\n", n, o.m_nCamera, o.m_nLessonStep, (int)o.m_bHint, (int)o.m_bSolved, (int)o.m_bLocked, o.m_cfg.designer,
	              idx(o.m_sel), idx(o.m_selected), o.m_curState, o.m_manipMode, o.m_cfg.segmentCount);
	t += line;
	for (int i = 0; i < 4; i++) {
		std::snprintf(line, sizeof line, " tray %d count %d top %d\n", i, (int)o.m_trays[i].layer.items.size(), idx(o.m_trays[i].layer.Back()));
		t += line;
	}
	for (int i = 0; i < n && i < (int)o.m_pieces.size(); i++) {
		const Piece &p = o.m_pieces[(size_t)i];
		const SpriteCfg &c = o.m_cfg.sprites[i];
		std::snprintf(line, sizeof line, " piece %d state %d tray %d segment %d rot %d pos %d,%d z %d correct %d final %d,%d angle %d segment %d\n", i, p.state,
		              p.slot, p.segment, p.rot, F2i(p.item.pos.x * 1000), F2i(p.item.pos.y * 1000), F2i(p.z * 1000), (int)p.correct, c.finalX, c.finalY,
		              c.finalAngle, c.finalSegment);
		t += line;
	}
	std::snprintf(line, sizeof line, "outerlayer: %d pieces\n", n);
	t += line;
	return t;
}

bool HookTarget(OuterLayerObject &o, int i, int &px, int &py)   // th_oltarget
{
	const Warp &w = o.m_warp;
	if (i < 0 || i >= (int)o.m_pieces.size()) return false;
	const Piece &pc = o.m_pieces[(size_t)i];
	const SpriteCfg &cf = o.m_cfg.sprites[i];
	int fx = cf.finalX, fy = cf.finalY, sw = pc.sw, sh = pc.sh, fs = cf.finalSegment;
	if (w.pts.empty() || w.w <= 0 || w.h <= 0 || w.w > 2048 || w.h > 2048 || sw <= 0 || sh <= 0) return false;
	long best = -1;
	int bx = 0, by = 0, cx2 = 2 * fx + sw, cy2 = 2 * fy + sh;
	for (int y = 1; y < w.h - 1; y++)
		for (int x = 1; x < w.w - 1; x++) {
			const int16_t *q = &w.pts[((size_t)y * w.w + x) * 2];
			int u = q[0], v = q[1];
			if (u >= -0x3fff && u <= -0x3ff0) continue;
			if (u < fx || u >= fx + sw || v < fy || v >= fy + sh || o.SegmentAtPoint(POINT{u, v}) != fs) continue;
			long d = (long)(2 * u - cx2) * (2 * u - cx2) + (long)(2 * v - cy2) * (2 * v - cy2);
			if (best < 0 || d < best) { best = d; bx = x; by = y; }
		}
	if (best < 0) return false;
	px = 185 + bx;
	py = by;
	return true;
}

std::string HookDumpText(OuterLayerObject &o, int ox, int oy)   // th_dumpouterlayer
{
	std::string s = HookStateText(o);
	size_t e = s.find('\n');
	char one[80];
	std::snprintf(one, sizeof one, " window origin %d,%d", ox, oy);
	s.insert(e, one);
	char line[300];
	std::snprintf(line, sizeof line, " view %dx%d\n", o.m_warp.w, o.m_warp.h);
	s += line;
	int n = o.m_cfg.objectCount < 0 ? 0 : o.m_cfg.objectCount > 100 ? 100 : o.m_cfg.objectCount;
	for (int i = 0; i < n && i < (int)o.m_pieces.size(); i++) {
		const Piece &p = o.m_pieces[(size_t)i];
		int tx = -1, ty = -1, dx = -1, dy = -1;
		for (int t = 0; t < 4; t++)
			if (o.m_trays[t].layer.Back() == i) { tx = ox + 107; ty = oy + t * 135 + ((135 - p.sh) >> 1) + p.sh / 2; }
		if (HookTarget(o, i, dx, dy)) { dx += ox; dy += oy; }
		else dx = dy = -1;
		std::snprintf(line, sizeof line, " piece %d size %dx%d press %d,%d drop %d,%d\n", i, p.sw, p.sh, tx, ty, dx, dy);
		s += line;
	}
	return s;
}

} // namespace ol
} // namespace pb
