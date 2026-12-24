// lensbender.cpp -- M32 (PORT-LB): CBumpyGlassObject, the Lens Bender puzzle (pb/lensbender.h; src_tu/tu039_bumpyglass.cpp, tu040_bumpywnd.cpp,
// tu041_bumpycfg.cpp, tu042_lensslot.cpp, tu043_bumpypiece.cpp, tu044_bumpylayout.cpp, tu136_configuration.cpp, tu140_warpmap.cpp,
// tu038_scrbutton.cpp). Every function names the exe's address; "PORT:" marks a deviation; "FLOAT:" says which values the exe keeps in an
// x87 register (53 bits: double here) and which it stores (float here).
#include "pb/lensbender.h"
#include "pb/evlog.h"
#include "pb/multi.h"
#include "pb/strings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pb {
namespace lb {

using namespace pbwin;

namespace {
const float kAngles[7] = {0.0f, 60.0f, 120.0f, 180.0f, 240.0f, 300.0f, 0.0f};   // g_00589764 (= g_00589740 of OnMouseMove; read from the exe)
const int kOpposite[7] = {3, 4, 5, 0, 1, 2, 6};                               // g_00589624
const float kOne = 1.0f;                                                      // g_00586028
const DWORD kFlashMs = 200;                                                   // g_005acffc
const POINT kTipPos{13, 15};                                                  // g_005bb4a0 ($E 0x478ad0)
const int kSndWrong = 0x2e7c, kSndEnter = 0x2e7d, kSndBack = 0x2e7e, kSndAttach = 0x2e7f, kSndLift = 0x2e81, kSndDrop = 0x2e82;
const int kSounds[7] = {0x2e7c, 0x2e7d, 0x2e7e, 0x2e7f, 0x2e81, 0x2e82, 0x2e83};

inline int FtoL(double v) { return (int)(int64_t)v; }   // __ftol 0x535f0c: truncation toward zero

std::string ExeString(uint32_t id)   // CStr::LoadString(id, m_hInstance): the exe's own table
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Exe, id, s);
	return s;
}
bool LangText(uint32_t id, std::string &out)   // CStr::LoadString(id, m_hStrings): the language module; false when absent
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Lang, id, out);
}

bool ReadAllBytes(Directory *dir, const std::string &name, std::vector<uint8_t> &b)
{
	MultiFile f;
	if (!dir || !f.Open(name, dir, true)) return false;
	uint32_t n = f.Size();
	b.resize(n);
	bool ok = !n || f.Read(b.data(), n);
	f.Close();
	if (!ok) b.clear();
	return true;
}

std::string Lower(std::string s)
{
	for (char &c : s) c = (char)std::tolower((unsigned char)c);
	return s;
}
// PathObj::HasExt / GetExtension / StripExtension as the loaders use them: the extension after the last '.' of the last path part
std::string Ext(const std::string &s)
{
	size_t d = s.rfind('.'), b = s.find_last_of("\\/");
	if (d == std::string::npos || (b != std::string::npos && d < b)) return "";
	return s.substr(d);
}
std::string StripExt(const std::string &s)
{
	std::string e = Ext(s);
	return e.empty() ? s : s.substr(0, s.size() - e.size());
}

// MFC TrimLeft / TrimRight (isspace)
std::string Trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a])) a++;
	while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

// _gcvt(v, 10, buf) of the VC6 CRT as SaveStream writes a float: %.10g, a '.' always (an integer keeps its trailing point), the
// exponent with a sign and three digits
std::string Gcvt(float f)
{
	char b[64];
	std::snprintf(b, sizeof b, "%.10g", (double)f);
	std::string s = b, mant = s, ex;
	size_t e = s.find_first_of("eE");
	if (e != std::string::npos) { mant = s.substr(0, e); ex = s.substr(e + 1); }
	if (mant.find('.') == std::string::npos) mant += ".";
	if (ex.empty()) return mant;
	char sign = '+';
	if (ex[0] == '+' || ex[0] == '-') { sign = ex[0]; ex = ex.substr(1); }
	while (ex.size() < 3) ex = "0" + ex;
	return mant + "e" + sign + ex;
}

const SpriteConfig kNoConfig{};
} // namespace

float &ZCounter()   // g_005ad524
{
	static float z = 1000000.0f;
	return z;
}

// ================================================================ CConfiguration (TU 136)
void Section::Reset()   // 0x516040
{
	for (Option &o : opts) {
		switch (o.type) {
		case 2: *(float *)o.dst = o.defF; break;
		case 1: *(int *)o.dst = o.defI; break;
		case 0: *(std::string *)o.dst = o.defS; break;
		}
	}
}

void Section::Set(const std::string &key, const std::string &val)   // CConfigOptionMaps::Set (CO_516350's Opts::Set)
{
	const Option *hit = nullptr;
	for (const Option &o : opts)   // the name map: the last registration of a name wins (m_names[name] = id)
		if (o.name == key) hit = &o;
	if (!hit) return;
	switch (hit->type) {
	case 0: *(std::string *)hit->dst = val; break;
	case 1: *(int *)hit->dst = std::atoi(val.c_str()); break;
	case 2: *(float *)hit->dst = (float)std::atof(val.c_str()); break;
	}
}

bool LoadStream(Section &s, LineReader &r)   // CConfiguration::LoadStream 0x516350
{
	s.Reset();
	std::string line, raw, sec;
	while (r.Get(raw)) {
		size_t p = line.find(';');   // ORIGINAL DEFECT kept (tu136): the ';' is searched in the PREVIOUS line (`line`, not `raw`)
		if (p != std::string::npos) line = raw.substr(0, std::min(p, raw.size()));
		else line = raw;
		if (line.empty()) continue;
		if (line[0] == '[') {
			size_t e = line.rfind(']');
			if (e == std::string::npos) return false;
			sec = e >= 1 ? line.substr(1, e - 1) : std::string();
			if (std::strcmp(sec.c_str(), s.name.c_str()) != 0) {
				r.Unget(raw);
				break;
			}
			continue;
		}
		size_t eq = line.find('=');
		if (eq == std::string::npos) return false;
		s.Set(Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)));
	}
	return true;
}

namespace {
void AddI(Section &s, const char *n, int d, int *p) { s.opts.push_back(Option{n, 1, d, 0.0f, "", p}); }
void AddF(Section &s, const char *n, float d, float *p) { s.opts.push_back(Option{n, 2, 0, d, "", p}); }
void AddS(Section &s, const char *n, const char *d, std::string *p) { s.opts.push_back(Option{n, 0, 0, 0.0f, d, p}); }
std::string SectionText(const Section &s)   // SaveStream 0x516650
{
	std::string t = "[" + (s.name.empty() ? std::string("DefaultSection") : s.name) + "]\n";
	for (const Option &o : s.opts) {
		std::string v;
		switch (o.type) {
		case 0: v = ((const std::string *)o.dst)->substr(0, 0x100); break;
		case 1: v = std::to_string(*(const int *)o.dst); break;
		case 2: v = Gcvt(*(const float *)o.dst); break;
		}
		t += o.name + "=" + v + "\n";
	}
	return t;
}
} // namespace

Config::Config()   // DefineOptions 0x478d70 (and CBumpySpriteConfiguration::DefineOptions 0x478af0 per sprite)
{
	glass.name = "BumpyGlass";
	AddI(glass, "ObjectCount", 0, &objectCount);
	AddI(glass, "Designer", 1, &designer);
	AddI(glass, "DesignLocked", 0, &designLocked);
	AddI(glass, "Debug", 0, &debug);
	AddI(glass, "FlashCount", 3, &flashCount);
	AddI(glass, "EnableShading", 1, &enableShading);
	AddF(glass, "LensDepth", 0.4f, &lensDepth);
	AddF(glass, "LensIndex", 1.3f, &lensIndex);
	AddF(glass, "AmbientK", 0.8f, &ambientK);
	AddF(glass, "DiffuseK", 0.4f, &diffuseK);
	AddF(glass, "SpecularK", 0.7f, &specularK);
	AddF(glass, "SpecularPower", 32.0f, &specularPower);
	AddI(glass, "Difficulty", 1, &difficulty);
	AddI(glass, "SolutionWidth", 0, &solutionWidth);
	AddI(glass, "SolutionHeight", 0, &solutionHeight);
	for (int i = 0; i < kMaxSprites; i++) {
		Section &s = spr[i];
		SpriteConfig &c = sprites[i];
		s.name = "BumpySprite" + std::to_string(i + 1);
		AddI(s, "Visible", 1, &c.visible);
		AddI(s, "FinalXpos", -1, &c.finalX);
		AddI(s, "FinalYpos", -1, &c.finalY);
		AddI(s, "InitialStack", 0, &c.initialStack);
		AddI(s, "InitialStackOrder", 0, &c.initialOrder);
		AddI(s, "FinalStack", 0, &c.finalStack);
		AddS(s, "Adjacency", "", &c.adjacency);
		AddF(s, "Angle", 0.0f, &c.angle);
		AddI(s, "CentroidX", -1, &c.centroidX);
		AddI(s, "CentroidY", -1, &c.centroidY);
		AddI(s, "CenterX", -1, &c.centerX);
		AddI(s, "CenterY", -1, &c.centerY);
	}
}

void Config::Reset()   // 0x479090
{
	glass.Reset();
	for (Section &s : spr) s.Reset();
}

bool Config::Load(LineReader &r)   // 0x4790c0
{
	if (!LoadStream(glass, r)) return false;
	for (Section &s : spr)
		if (!LoadStream(s, r)) return false;
	return true;
}

std::string Config::SaveText() const   // 0x479100: the glass section, then the sprites 0 .. ObjectCount - 1
{
	std::string t = SectionText(glass);
	for (int i = 0; i < objectCount && i < kMaxSprites; i++) t += SectionText(spr[i]);
	return t;
}

Layout::Layout()   // the inline constructor: DefineOptions 0x47bb50, Reset
{
	sec.name = "BumpyGlassLayout";
	AddI(sec, "LensCount", 1, &lensCount);
	static const char *const kNames[4] = {"Lens%dPosX", "Lens%dPosY", "Button%dPosX", "Button%dPosY"};
	for (int i = 0; i < 8; i++) {
		int *dst[4] = {&lensX[i], &lensY[i], &buttonX[i], &buttonY[i]};
		for (int k = 0; k < 4; k++) {
			char n[32];
			std::snprintf(n, sizeof n, kNames[k], i + 1);
			sec.opts.push_back(Option{n, 1, 0, 0.0f, "", dst[k]});
		}
	}
	sec.Reset();
}

// ================================================================ WarpMap (TU 140)
void WarpMap::Alloc(int nw, int nh, bool c)   // 0x51e5b0 (PORT: the cells zeroed; the exe's new[] leaves them as the heap had them)
{
	w = nw;
	h = nh;
	size_t n = nw > 0 && nh > 0 ? (size_t)nw * (size_t)nh : 0;
	pts.assign(2 * n, 0);
	hasMask = c;
	masks.assign(c ? 2 * n : 0, 0);
}

bool WarpMap::InitIdentity()   // 0x51e6b0 (min / max stay 0: the loop compares 0.0f against them)
{
	if (pts.empty()) return false;
	minx = miny = maxx = maxy = 0;
	size_t k = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			pts[k++] = (int16_t)x;
			pts[k++] = (int16_t)y;
		}
	return true;
}

bool WarpMap::InitMask()   // 0x51e7b0
{
	if (masks.empty()) return false;
	for (size_t k = 0; k + 1 < masks.size(); k += 2) {
		masks[k] = 0;
		masks[k + 1] = 0xff;
	}
	return true;
}

bool WarpMap::LoadFile(const std::vector<uint8_t> &b)   // 0x51fbe0: the fields with their explicit sizes, little endian
{
	size_t o = 0;
	auto i32 = [&](int &v) { if (o + 4 <= b.size()) { uint32_t u = (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; v = (int)u; } o += 4; };
	auto f32 = [&](float &v) { int u = 0; i32(u); std::memcpy(&v, &u, 4); };
	int nw = 0, nh = 0;
	i32(nw);
	i32(nh);
	uint8_t hasPts = o < b.size() ? b[o] : 0;
	o++;
	uint8_t hasMasks = o < b.size() ? b[o] : 0;
	o++;
	(void)hasPts;   // (read and not used: Alloc always makes the cells)
	if (nw < 0 || nh < 0 || (int64_t)nw * nh > (1 << 26)) return false;   // PORT: an absurd size (the exe's new[] would fail)
	Alloc(nw, nh, hasMasks != 0);
	i32(x0); i32(y0); i32(cw); i32(ch); i32(offx); i32(offy); i32(dx); i32(dy);
	f32(minx); f32(miny); f32(maxx); f32(maxy);
	size_t n = (size_t)nw * (size_t)nh;
	if (!pts.empty() || n == 0) {
		if (o + 4 * n > b.size()) return false;
		for (size_t k = 0; k < 2 * n; k++, o += 2) pts[k] = (int16_t)(b[o] | b[o + 1] << 8);
	}
	if (!masks.empty()) {
		if (o + 2 * n > b.size()) return false;
		std::memcpy(masks.data(), b.data() + o, 2 * n);
	}
	return true;
}

// ---- the degree sine table g_005c3aa8 as the exe's static initialiser $E 0x4ddd40 fills it (read in its instructions): entry 0 = sin(0.0),
// entries 1 .. 2046 = sin((x * pi) * (1/180 as a FLOAT, 0x3bb60b61)) with x = i * step accumulated in the register, entry 2047 = sin((90 *
// pi) * that float), each stored as a float. PORT-LB FINDING: pb::slices' SinD (slices_scene.cpp) divides by 180 in double instead and
// differs from the exe's table in 428 of the 2048 entries by one unit (tests/m32_emu.py: the exe's table equals this formula at all 2048;
// REF28's solve run moves pieces one pixel apart in the turned lenses with slices' table). Slices' code is not changed here (its gates pass;
// a decision for the orchestrator, docs/PORT_M32.md); Lens Bender uses this table through RotateZ below.
namespace {
struct ExeSinTable {
	float lo = 0, hi = 90, step, scale, t[2048];
	ExeSinTable()
	{
		const float pi = 3.1415927f, k = 1.0f / 180.0f;   // 0x58ad80, 0x58ad94
		step = (float)(((double)hi - lo) / 2048);
		scale = (float)(2048 / ((double)hi - lo));
		t[0] = (float)std::sin(0.0);
		double x = (double)step;
		for (int i = 1; i < 2047; i++, x += (double)step) t[i] = (float)std::sin((x * pi) * (double)k);
		t[2047] = (float)std::sin(((double)hi * pi) * (double)k);
	}
	float Lookup(float x) const   // 0x4dbf90: truncated index, clamped, no interpolation
	{
		int i = (int)(((double)x - lo) * scale);
		if (i < 0) return t[0];
		if (i >= 0x800) return t[2047];
		return t[i];
	}
};
float SinDExe(float d)
{
	static const ExeSinTable tab;
	return tab.Lookup(d);
}
// the cosine and sine of RotateZ 0x4dcb00 (read in its instructions): d = fmod(a, 360) stored; d < 0: d + 360 kept in the register for the
// cosine's tests and argument; the sine from the stored d (+ 360 stored when negative)
void CosSinExe(float ang, float &c, float &s)
{
	float y = (float)std::fmod((double)ang, 360.0);
	double d = y;
	if (d < 0.0) d += 360.0;
	if (d <= 90.0) c = SinDExe((float)(90.0 - d));
	else if (d <= 180.0) c = -SinDExe((float)(d - 90.0));
	else if (d <= 270.0) c = -SinDExe((float)(270.0 - d));
	else c = SinDExe((float)(d - 270.0));
	if (y < 0.0f) y = (float)((double)y + 360.0);
	if (y <= 90.0f) s = SinDExe(y);
	else if (y <= 180.0f) s = SinDExe((float)(180.0 - y));
	else if (y <= 270.0f) s = -SinDExe((float)((double)y - 180.0));
	else s = -SinDExe((float)(360.0 - y));
}
} // namespace

void RotateZ(slices::Xform &x, float ang)   // Xform::RotateZ 0x4dcb00 with the exe's table (the body as pb::slices::Xform::RotateZ)
{
	float c, s;
	CosSinExe(ang, c, s);
	if (x.kind == 0) {
		x.kind = 1;
		x.m.Identity();
		x.inv.Identity();
	}
	if (x.kind == 1) {
		x.m.v[0] = c;
		x.m.v[1] = -s;
		x.m.v[4] = s;
		x.m.v[5] = c;
		if (!x.singular) {
			x.inv.v[0] = c;
			x.inv.v[4] = -s;
			x.inv.v[1] = s;
			x.inv.v[5] = c;
		}
		x.kind = 2;
		x.dirty = true;
		return;
	}
	for (int k = 0; k < 4; k++) {   // FLOAT: s * a + c * t and c * a - s * t in the register, stored
		double a = x.m.v[k], t = x.m.v[4 + k];
		x.m.v[4 + k] = (float)((double)s * a + (double)c * t);
		x.m.v[k] = (float)((double)c * a - (double)s * t);
	}
	if (!x.singular)
		for (int r = 0; r < 16; r += 4) {
			double t = x.inv.v[r], u = x.inv.v[r + 1];
			x.inv.v[r] = (float)((double)c * t - (double)s * u);
			x.inv.v[r + 1] = (float)((double)c * u + (double)s * t);
		}
	if (x.kind < 2) x.kind = 2;
	x.dirty = true;
}

void Xform2(const slices::Xform &m, float *out, const float *in)   // the callers' switch: kind 0 / 1 copy, 2 XformVec2, else XformPoint2
{
	const float *v = m.m.v;
	switch (m.kind) {
	case 0:
	case 1:
		out[0] = in[0];
		out[1] = in[1];
		break;
	case 2:   // 0x4dc0b0: the two products added in the register, the sum stored
		out[0] = (float)((double)in[0] * v[0] + (double)v[1] * in[1]);
		out[1] = (float)((double)in[0] * v[4] + (double)v[5] * in[1]);
		break;
	default:   // 0x4dc220: the products' sum kept in the register (a rounded copy stored and overwritten), + the translation, stored
		out[0] = (float)(((double)in[0] * v[0] + (double)v[1] * in[1]) + (double)v[3]);
		out[1] = (float)(((double)in[0] * v[4] + (double)v[5] * in[1]) + (double)v[7]);
		break;
	}
}

bool WarpMap::Transform(const slices::Xform &m)   // 0x520e70
{
	if (pts.empty()) return false;
	minx = miny = maxx = maxy = 0;
	size_t k = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++, k += 2) {
			int16_t a = pts[k];
			if (Valid(a)) {
				float in[2] = {(float)a, (float)pts[k + 1]}, out[2];
				Xform2(m, out, in);
				// FLOAT: floor(out + 0.5f) in the register, stored as a float, then truncated to the short (__ftol)
				float ox = (float)std::floor((double)out[0] + 0.5), oy = (float)std::floor((double)out[1] + 0.5);
				float ddx = (float)((double)ox - x), ddy = (float)((double)oy - y);
				if (ddx < minx) minx = ddx; else if (ddx > maxx) maxx = ddx;
				if (ddy < miny) miny = ddy; else if (ddy > maxy) maxy = ddy;
				pts[k] = (int16_t)FtoL(ox);
				pts[k + 1] = (int16_t)FtoL(oy);
			} else {
				pts[k] = -0x3fff;
				pts[k + 1] = -0x3fff;
			}
		}
	return true;
}

bool WarpMap::GetBounds(int *r) const   // 0x521080
{
	if (!pts.empty() && w > 0 && h > 0) {
		r[0] = 0x7fff;
		r[1] = 0x7fff;
		r[2] = -0x8000;
		r[3] = -0x8000;
		for (size_t k = 0; k + 1 < pts.size(); k += 2) {
			int16_t v = pts[k];
			if (Valid(v)) {
				if (v < r[0]) r[0] = v;
				if (v > r[2]) r[2] = v;
				if (pts[k + 1] < r[1]) r[1] = pts[k + 1];
				if (pts[k + 1] > r[3]) r[3] = pts[k + 1];
			}
		}
		r[2] += 1;
		r[3] += 1;
		return true;
	}
	r[0] = r[1] = r[2] = r[3] = 0;
	return false;
}

bool WarpMap::GetCell(int x, int y, int &ox, int &oy) const   // 0x51ec20
{
	if (x >= 0 && x < w && y >= 0 && y < h) {
		size_t k = 2 * ((size_t)y * w + x);
		if (k + 1 < pts.size() && Valid(pts[k])) {
			ox = pts[k];
			oy = pts[k + 1];
			return true;
		}
	}
	return false;
}

// ================================================================ M38 (PORT-LB2): the lens map's index and its render (TU 140 / 141)
bool WarpGrid::AllocGrid1(int16_t gw, int16_t gh, int16_t cw, int16_t ch)   // 0x5211b0
{
	s1x = cw;
	s1y = ch;
	n1x = (int16_t)((gw - 1 + cw) / cw);
	n1y = (int16_t)((gh - 1 + ch) / ch);
	g1.assign(n1x > 0 && n1y > 0 ? (size_t)n1x * (size_t)n1y : 0, Cell{0, 0, 0, 0});   // (new[] of a POD: ResetGrids fills it)
	return true;
}

bool WarpGrid::AllocGrid2(int16_t gw, int16_t gh, int16_t cw, int16_t ch)   // 0x521220
{
	s2x = cw;
	s2y = ch;
	n2x = (int16_t)((gw - 1 + cw) / cw);
	n2y = (int16_t)((gh - 1 + ch) / ch);
	g2.assign(n2x > 0 && n2y > 0 ? (size_t)n2x * (size_t)n2y : 0, Cell{0, 0, 0, 0});
	return true;
}

void WarpGrid::ResetGrids()   // 0x521290
{
	for (Cell &c : g2) c = Cell{0x7fff, 0x7fff, -0x8000, -0x8000};
	for (Cell &c : g1) c = Cell{0x7fff, 0x7fff, -0x8000, -0x8000};
}

void WarpGrid::AddPoint(int16_t a, int16_t b, int16_t c, int16_t d)   // 0x521300 (the divisions are the C's: toward zero)
{
	int ix = a / s2x, iy = b / s2y;
	if (ix >= 0 && ix < n2x && iy >= 0 && iy < n2y) {
		Cell &p = g2[(size_t)n2x * iy + ix];
		if (c < p.x0) p.x0 = c;
		if (c > p.x1) p.x1 = c;
		if (d < p.y0) p.y0 = d;
		if (d > p.y1) p.y1 = d;
	}
	ix = c / s1x;
	iy = d / s1y;
	if (ix >= 0 && ix < n1x && iy >= 0 && iy < n1y) {
		Cell &p = g1[(size_t)n1x * iy + ix];
		if (a < p.x0) p.x0 = a;
		if (a > p.x1) p.x1 = a;
		if (b < p.y0) p.y0 = b;
		if (b > p.y1) p.y1 = b;
	}
}

bool WarpGrid::QueryRect(const int *in, int *out) const   // 0x5213f0 (equivalent row): the view box of the image blocks a box touches
{
	int x0 = in[0] / s2x;
	bool any = false;
	int x1 = in[2] / s2x;
	int y0 = in[1] / s2y;
	int y1 = in[3] / s2y;
	int mx = n2x - 1, my = n2y - 1;
	if (x1 >= 0 && x0 <= x1 && x0 <= mx && y1 >= 0 && y0 <= y1 && y0 <= my) {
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
					const Cell &c = g2[(size_t)n2x * y0 + x];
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

bool WarpMap::BuildIndex(int iw, int ih, int a, int b)   // 0x51eb20
{
	if (iw == 0 || ih == 0) {
		if (!tex) return false;   // PORT: the exe read the size through the image pointer (never null here: LoadLens passes the turned size)
		iw = tex->Width();
		ih = tex->Height();
	}
	if (a == 0 || b == 0) {
		a = w;
		b = h;
	}
	if (!grid.AllocGrid2((int16_t)iw, (int16_t)ih, 8, 6)) return false;
	if (!grid.AllocGrid1((int16_t)a, (int16_t)b, 8, 6)) return false;
	grid.ResetGrids();
	size_t k = 0;
	for (int16_t y = 0; y < h; y++)
		for (int16_t x = 0; x < w; x++, k += 2)
			if (k + 1 < pts.size() && Valid(pts[k])) grid.AddPoint(pts[k], pts[k + 1], x, y);
	return true;   // (WarpGrid::Dump: the shared empty function 0x40a130)
}

// Render 0x521a20: rows y0 .. y0 + (ch > 0 ? ch : h) - 1, cells x0 .. x0 + (cw > 0 ? cw : w) - 1 of the view, each into the target from
// (dx, dy) on. THE ROW (WarpMap_SpanC 0x521830, the exe's C path; read in its byte-exact source): a marker cell (u in 0xc001 .. 0xc010)
// takes its v as the colour unless v is 0xc001, the colour KEY (here -1) means "leave the pixel"; any other cell samples the image at
// (u + offx, v + offy) clamped to the image, and each 5-bit channel c8 = c5 << 3 becomes min(255, (c8 * mult >> 8) + add) with the cell's
// shading bytes {add, mult}, stored as 5 bits again. The exe runs WarpMap_SpanMMX 0x5216a0 instead when the processor has MMX (its probe
// 0x515ed0): the same arithmetic (pmullw / psrlw 8 / paddusw / packuswb: the same rounding and clamp), but the source point is clamped to
// [0, size] (not size - 1), the cell is read without the bounds test and a marker's colour does not carry to the next cells. NONE OF THE
// THREE IS REACHED BY A LENS: after LoadLens' shift every valid cell's (u, v) lies inside the lens image, every marker is (0xc001, 0xc001)
// (Transform 0x520e70 writes -0x3fff to both), and the paint's rectangle lies inside the map (tests/m38_emu.py runs both of the exe's paths
// on every lens of the disc against this function).
void WarpMap::Render(uint16_t key)
{
	// PORT: no target, image or 16-bit pixels: nothing (the exe locked them unconditionally; the lens paint always has both)
	if (!dst || !tex || !dst->HasPixels() || !tex->HasPixels() || dst->Depth() != 16 || tex->Depth() != 16) return;
	const int n = cw > 0 ? cw : w;
	const int rows = ch > 0 ? ch : h;
	const int ew = tex->Width(), eh = tex->Height();
	const uint8_t *env = tex->Lock();
	const int64_t tpitch = tex->Pitch();
	for (int y = y0; y < y0 + rows; y++) {
		const int ty = dy + (y - y0);
		uint16_t defcol = key;   // (a parameter of each row's call)
		const bool rowIn = ty >= 0 && ty < dst->Height();
		uint16_t *out = rowIn ? (uint16_t *)(dst->Lock() + (int64_t)dst->Pitch() * ty) : nullptr;
		for (int x = x0; x < x0 + n; x++) {
			const int tx = dx + (x - x0);
			int16_t sx = (int16_t)x, sy = (int16_t)y;
			int16_t ta, tb;
			uint8_t lo, hi;
			if (sx >= 0 && sx < w && sy >= 0 && sy < h) {
				size_t idx = (size_t)sy * (size_t)w + (size_t)sx;
				ta = pts[2 * idx];
				tb = pts[2 * idx + 1];
				if (!masks.empty()) {
					lo = masks[2 * idx];
					hi = masks[2 * idx + 1];
				} else {
					lo = 0;
					hi = 1;
				}
			} else {
				ta = sx;
				tb = sy;
				lo = 0;
				hi = 1;
			}
			uint16_t c;
			if (ta >= -0x3fff && ta <= -0x3ff0) {
				if ((uint16_t)tb != 0xc001) defcol = (uint16_t)tb;
				if (defcol == 0xffff) continue;
				c = defcol;
			} else {
				int ix = ta + offx, iy = tb + offy;
				if (ix < 0) ix = 0;
				else if (ix >= ew) ix = ew - 1;
				if (iy < 0) iy = 0;
				else if (iy >= eh) iy = eh - 1;
				unsigned pix = *(const uint16_t *)(env + iy * tpitch + (int64_t)ix * 2);
				int r = (pix >> 7) & 0xf8;
				int g = (pix >> 2) & 0xf8;
				int b = (pix & 0x1f) << 3;
				r = ((r * hi) >> 8) + lo;
				if (r > 0xff) r = 0xff;
				g = ((hi * g) >> 8) + lo;
				if (g > 0xff) g = 0xff;
				b = ((hi * b) >> 8) + lo;
				if (b > 0xff) b = 0xff;
				c = (uint16_t)((((r & 0xf8) << 5 | (g & 0xf8)) << 2) | ((b >> 3) & 0x1f));
			}
			if (out && tx >= 0 && tx < dst->Width()) out[tx] = c;   // PORT: the exe wrote without a test (the lens lies inside the buffer)
		}
	}
}

// ================================================================ CScrButton (TU 38): the lens's arrow button
bool ArrowButton::Load(Directory *dir)   // 0x4710a0
{
	hover = checked = pressed = lit = down = false;
	for (int i = 0; i < 4; i++) {
		if (!names[i].empty()) {
			img[i].Load(names[i], dir, 0, 0, 1);
			// the mask "<stem>a<ext>" (CStr::Find('.'): the FIRST dot): none of the disc's faces has one
			std::string s = names[i];
			size_t dot = s.find('.');
			if (dot == std::string::npos) s += 'a';
			else s = s.substr(0, dot) + "a" + s.substr(dot);
			mask[i].Load(s, dir, 0, 0, 1);
		}
		if (img[i].HasPixels() && !mask[i].HasPixels()) img[i].BuildMask(0xff0000);   // BuildMask 0x480670: the key colour (blue)
	}
	if (!rc.right) rc.right = rc.left + img[0].Width();
	if (!rc.bottom) rc.bottom = rc.top + img[0].Height();
	return true;
}

LRESULT ArrowButton::WndProc(HWND, UINT msg, WPARAM, LPARAM lp)   // 0x470bb0 (the DefWindowProcA it ends with does nothing for these)
{
	POINT pt{(int)(lp & 0xffff), (int)((lp >> 16) & 0xffff)};   // LOWORD / HIWORD: unsigned
	switch (msg) {
	case WM_MOUSEMOVE:
		if (pressed) {
			if (PtInRect(&rc, pt)) {
				if (!lit) {
					lit = true;
					InvalidateRect(wnd, &rc, 0);
				}
			} else if (lit) {
				lit = false;
				InvalidateRect(wnd, &rc, 0);
			}
		} else if (PtInRect(&rc, pt)) {
			if (!hover && ((GetCapture() == wnd) ^ !pressed)) {   // OnEnter 0x470e30
				hover = true;
				InvalidateRect(wnd, &rc, 0);
			}
		} else if (hover) {   // OnLeave 0x470e50
			hover = false;
			InvalidateRect(wnd, &rc, 0);
		}
		break;
	case WM_LBUTTONDOWN:
		if (PtInRect(&rc, pt)) {
			SetCapture(wnd);
			lit = true;
			pressed = true;
			InvalidateRect(wnd, &rc, 0);
		}
		break;
	case WM_LBUTTONUP:
		if (!pressed) break;
		lit = false;
		pressed = false;
		ReleaseCapture();
		InvalidateRect(wnd, &rc, 0);
		if (PtInRect(&rc, pt) && type == 1 && slot) LensBenderObject::OnAttachButton(slot);   // OnClick 0x470b90
		break;
	}
	return 0;
}

void ArrowButton::Draw(Surface &dst)   // 0x470e70 (equivalent row; M38: M32's stand-in took img[lit ? 1 : hover ? 2 : 0], no mask, no frame)
{
	// the face: 1 when down, checked or lit, else 0; under the pointer its hover face (+2) when that one is loaded ("alt": then no frame)
	bool alt = false;
	int i = (down || checked || lit) ? 1 : 0;
	if (hover && img[i + 2].HasPixels()) {
		i += 2;
		alt = true;
	}
	const int w = rc.right - rc.left, h = rc.bottom - rc.top;
	if (mask[i].HasPixels())
		dst.AlphaBlend(rc.left, rc.top, w, h, &img[i], &mask[i], 0, 0, -1, -1);   // Wrap_004816e0 = AlphaBlend 0x4816e0
	else
		dst.BitBlt(rc.left, rc.top, w, h, &img[i], 0, 0, kRopSrcCopy);   // (the face's key mask from Load: a masked copy)
	// the caption (m_caption, TextOutA): empty for a lens's button (BtnText's caption is not set by Setup 0x479380)
	if (hover && !alt) {   // a raised frame four pixels deep: Bevel 0x4847a0 four times, each 1 px inside the last
		Rect r{rc.left, rc.top, rc.right, rc.bottom};
		for (int k = 0; k < 4; k++) {
			if (k) r = Rect{r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};   // InflateRect(&r, -1, -1)
			dst.Bevel(&r, true);
		}
	}
}

// ================================================================ BumpyPiece (TU 43)
void RotatedSize(float a, unsigned w, unsigned h, int &nw, int &nh)   // 0x47ab90's size
{
	// ORIGINAL QUIRK (REF28 oddity 1): the angle is in degrees but sin / cos take radians. FLOAT: sin, cos, the products and sums in the
	// register (double), truncated by __ftol
	double sn = std::fabs(std::sin((double)a));
	double cs = std::fabs(std::cos((double)a));
	double hd = (double)h, wd = (double)w;
	nw = FtoL(wd * cs + hd * sn);
	nh = FtoL(wd * sn + hd * cs);
}

namespace {
// the Xform of RotAny16 / RotAny1: Translate(-dst / 2), RotateZ(a), Translate(src / 2) (Vec3::Set takes floats: the halves rounded there)
slices::Xform RotXform(const Surface &dst, const Surface &src, float a)
{
	slices::Xform m;
	float v[3] = {(float)((double)(unsigned)dst.Width() * -0.5), (float)((double)(unsigned)dst.Height() * -0.5), 0.0f};
	m.Translate(v);
	RotateZ(m, a);
	float u[3] = {(float)((double)(unsigned)src.Width() * 0.5), (float)((double)(unsigned)src.Height() * 0.5), 0.0f};
	m.Translate(u);
	return m;
}
inline bool BitAt(const Surface &s, int x, int y) { const uint8_t *r = s.Lock() + (int64_t)s.Pitch() * y; return (r[x >> 3] >> (7 - (x & 7))) & 1; }
inline void SetBit(Surface &s, int x, int y, bool v)
{
	uint8_t *r = s.Lock() + (int64_t)s.Pitch() * y;
	if (v) r[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
	else r[x >> 3] &= (uint8_t)~(0x80 >> (x & 7));
}
} // namespace

void RotAny16(Surface &dst, const Surface &src, float a, uint32_t bg)   // 0x47b430
{
	if (!dst.HasPixels()) return;
	slices::Xform m = RotXform(dst, src, a);
	int sw = src.Width(), sh = src.Height();
	unsigned W = (unsigned)dst.Width(), H = (unsigned)dst.Height();
	float p[2], o[2];
	p[1] = 0;
	for (unsigned y = 0; (double)H > p[1]; y++, p[1] = (float)((double)p[1] + 1.0)) {
		uint16_t *d = (uint16_t *)(dst.Lock() + (int64_t)dst.Pitch() * y);
		p[0] = 0;
		for (unsigned x = 0; (double)W > p[0]; x++, p[0] = (float)((double)p[0] + 1.0)) {
			Xform2(m, o, p);
			int sx = FtoL(o[0]), sy = FtoL(o[1]);
			uint32_t c = bg;
			if (sx >= 0 && sx < sw && sy >= 0 && sy < sh && src.HasPixels())
				c = ((const uint16_t *)(src.Lock() + (int64_t)src.Pitch() * sy))[sx];
			d[x] = (uint16_t)c;
		}
	}
}

void RotAny1(Surface &dst, const Surface &src, float a, int bg)   // 0x47b6e0 (the source read as 1 bit per pixel whatever its depth)
{
	if (!dst.HasPixels()) return;
	slices::Xform m = RotXform(dst, src, a);
	int sw = src.Width(), sh = src.Height();
	unsigned W = (unsigned)dst.Width(), H = (unsigned)dst.Height();
	float p[2], o[2];
	p[1] = 0;
	for (unsigned y = 0; (double)H > p[1]; y++, p[1] = (float)((double)p[1] + 1.0)) {
		p[0] = 0;
		for (unsigned x = 0; (double)W > p[0]; x++, p[0] = (float)((double)p[0] + 1.0)) {
			Xform2(m, o, p);
			int sx = FtoL(o[0]), sy = FtoL(o[1]);
			bool v;
			if (sx < 0 || sx >= sw || sy < 0 || sy >= sh || !src.HasPixels()) v = bg != 0;
			else v = BitAt(src, sx, sy);
			SetBit(dst, (int)x, (int)y, v);
		}
	}
}

void Piece::Rotate(float a)   // 0x47ab90 (equivalent row)
{
	imgRot = imgSrc;   // d = s (shared)
	if (a == 0.0f) return;
	imgRot.MakeUnique();
	if (a == 90.0f || a == 180.0f || a == 270.0f) {
		// PORT: the quarter turns (Rot16 0x47afb0 modes 1 .. 3, Flip16a 0x47ba80) are NOT PORTED: no configuration of the disc has a
		// positive 90 / 180 / 270 (tools/BLD5/lbinventory.py); the image is left unturned and the case is said in docs/PORT_M32.md
		return;
	}
	int nw = 0, nh = 0;
	RotatedSize(a, (unsigned)imgSrc.Width(), (unsigned)imgSrc.Height(), nw, nh);
	// Resize 0x522da0: a new surface only when the size or depth differs; a mask surface again when the copy had one
	if (imgRot.Width() != nw || imgRot.Height() != nh || imgRot.Depth() != 16) {
		bool locked = imgRot.Mask() != nullptr;
		imgRot.Create(nw, nh, 16);
		if (locked) imgRot.CreateMaskSurface();
	}
	RotAny16(imgRot, imgSrc, a, 0);
	if (imgSrc.Mask() && imgRot.Mask()) RotAny1(*imgRot.Mask(), *imgSrc.Mask(), a, 1);
}

void Piece::RebuildSurface()   // 0x47acf0
{
	imgShown = IsLarge() ? imgSrc : imgRot;
	imgShown.MakeUnique();
	if (state == 2) imgShown.AddColor(0, 0, imgShown.Width(), imgShown.Height(), &imgShown, 0, 0, 0x0a0a0a, 1, 1, 1, nullptr);
	sprite.SetSurface(&imgShown);
}

bool Piece::LoadImages(Directory *dir, const std::string &name, int n)   // 0x47ad60
{
	std::string c1 = name + "_spr" + std::to_string(n) + ".bmp", c2 = name + "_spr" + std::to_string(n) + "A.bmp";
	if (!imgSrc.Load(c1, dir, 0, 0, 1)) return false;
	if (!imgSrc.SetBitDepth(16)) return false;
	if (!imgSrc.LoadMask(c2, dir, 0, 0)) return false;
	Rotate(0);
	RebuildSurface();
	return true;
}

// ================================================================ CBumpyLensSlot (TU 42)
bool LensSlot::Setup(int idx, LensBenderObject *o, Directory *dir, const std::string &lensFile, POINT p, bool hasButton, POINT buttonPos)   // 0x479380
{
	index = idx;
	owner = o;
	if (!LoadLens(dir, lensFile, kAngles[idx])) return false;
	pos = p;
	if (!background.Create(width, height, 16)) return false;
	// the tile copy (TileCopy, the drawing): the owner's tile repeated from (0, 0)
	if (owner->m_tile.HasPixels() && owner->m_tile.Depth() == 16)
		for (int y = 0; y < height; y++) {
			uint16_t *d = (uint16_t *)(background.Lock() + (int64_t)background.Pitch() * y);
			const uint16_t *s = (const uint16_t *)(owner->m_tile.Lock() + (int64_t)owner->m_tile.Pitch() * (y % owner->m_tile.Height()));
			for (int x = 0; x < width; x++) d[x] = s[x % owner->m_tile.Width()];
		}
	layer.SetBackground(&background);
	if (image.Create(width, height, 16)) {
		if (hasButton) {
			int num = (int)std::floor(std::fmod((double)kAngles[index] + 180.0, 360.0) + 0.5);
			char t[16];
			std::snprintf(t, sizeof t, "slide%03d", num);
			button.reset(new ArrowButton);
			button->wnd = owner->Wnd();
			button->rc = RECT{buttonPos.x, buttonPos.y, 0, 0};
			button->slot = this;
			button->names[0] = std::string(t) + "_u.bmp";
			button->names[1] = std::string(t) + "_d.bmp";
			button->names[2] = std::string(t) + "_uh.bmp";
			button->names[3] = std::string(t) + "_dh.bmp";
			if (!button->Load(owner->m_dirType)) return false;
		}
		return true;
	}
	background.Destroy();
	return false;
}

bool LensSlot::LoadLens(Directory *dir, const std::string &file, float a)   // 0x479b30 (WarpMap::Load 0x51fab0 first)
{
	std::vector<uint8_t> b;
	bool got = false;
	std::string e = Lower(Ext(file));
	if (e == ".rtrt" || e == ".rtr") {
		// WarpMap::LoadFolder 0x51ecf0 of the name without its extension comes first. PORT: the folder form (3D Skin's camera folder) is not
		// read for a lens: no lens of the disc is a folder (tools/BLD5/lbinventory.py); a folder of that name is reported and skipped
		MultiDirectory md;
		if (dir && md.Open(StripExt(file), dir)) PG().log.push_back("lens bender: the lens map folder " + StripExt(file) + " is not read (PORT)");
		got = ReadAllBytes(dir, file, b);
	} else {
		PG().log.push_back("lens bender: the lens map " + file + " is not an .rtrt file (PORT: the folder form is not read)");
	}
	return LoadLensBytes(got ? &b : nullptr, a);
}

bool LensSlot::LoadLensBytes(const std::vector<uint8_t> *bytes, float a)
{
	if (!bytes || !lensMap.LoadFile(*bytes)) {
		lensMap.Alloc(150, 150, true);
		lensMap.InitIdentity();
		lensMap.InitMask();
	}
	angle = a;
	int r[4] = {0, 0, 0, 0};
	lensMap.GetBounds(r);
	float v[3];
	if (a != 0.0f) {
		int ox = 0, oy = 0;
		lensMap.GetCell(lensMap.w / 2, lensMap.h / 2, ox, oy);
		v[0] = (float)-ox;
		v[1] = (float)-oy;
		slices::Xform m;
		v[2] = 0;
		m.Translate(v);
		RotateZ(m, a);
		v[0] = (float)ox;
		v[2] = 0;
		v[1] = (float)oy;
		m.Translate(v);
		lensMap.Transform(m);
	}
	lensMap.GetBounds(r);
	v[0] = (float)-r[0];
	v[1] = (float)-r[1];
	slices::Xform m2;
	v[2] = 0;
	m2.Translate(v);
	lensMap.Transform(m2);
	lensMap.GetBounds(r);
	height = r[3] - r[1];
	width = r[2] - r[0];
	lensMap.BuildIndex(width, height, 0, 0);   // 0x51eb20 (M38: the paint's index)
	return true;
}

// M38 (PORT-LB2): the exe's paint (equivalent row; read in src_tu/tu042_lensslot.cpp's DRV2 text). M32's stand-in (the whole lens copied
// through the cells without shading on every paint) is replaced.
//   1. Not full and nothing dirty: nothing (null: the caller adds no rectangle).
//   2. The sprite layer into the lens image: when neither `full` nor the slot's own full-redraw flag (+9) is set, SpriteLayer::Paint
//      0x50c980 (only the sprites' dirty region, its region returned); else the whole image: the region (0, 0, width, height) and
//      SpriteLayer::DrawAll 0x50c620 (background tile, then every shown sprite).
//   3. Every piece's update flag cleared (SetUpdateFlag(0) 0x47af90, the slot's list).
//   4. The region's box (GetRgnBox). Not full: a NULL region, or a box the lens map's index does not cover (QueryRect 0x51ec00 false),
//      paints nothing more and the slot's rectangle becomes QueryRect's answer (the box itself when false; (0, 0, 0, 0) for a NULL region);
//      else the view rectangle r of the box (QueryRect true). Full: r = the whole map (0, 0, w, h).
//   5. A non-empty r is rendered: SetRangeA(the lens image, 0, 0), SetRangeB(the target, the lens's top left + r's corner), SetRangeX(r's
//      corner, r's size), Render(-1) 0x521a20.
//   6. The slot's rectangle +0xc0 = r (full: the whole map), offset to the lens's top left; dirty and full-redraw cleared; the rectangle is
//      the caller's dirty part of the window (RepaintLenses 0x472560 adds it to its region).
bool LensSlot::Paint(Surface &dst, bool full, RECT &out)   // 0x479d90
{
	if (!owner) return false;
	if (!full && !dirty) return false;
	int kind = 0;                   // GetRgnBox: 0 ERROR (a failed layer paint), 1 NULLREGION, 2 / 3 a region
	int box[4] = {0, 0, 0, 0};
	auto boxOf = [&](const std::vector<Rect> &rg) {
		kind = 1;
		for (const Rect &q : rg) {
			if (q.right <= q.left || q.bottom <= q.top) continue;
			if (kind == 1) {
				box[0] = q.left; box[1] = q.top; box[2] = q.right; box[3] = q.bottom;
				kind = 2;
			} else {
				box[0] = std::min(box[0], (int)q.left);
				box[1] = std::min(box[1], (int)q.top);
				box[2] = std::max(box[2], (int)q.right);
				box[3] = std::max(box[3], (int)q.bottom);
			}
		}
	};
	if (!full && !fullRedraw) {
		// GameClock_Seconds 0x514c30 as the sprites' time. PORT: the clock's origin (0x514c20) is not modelled: Update 0x50b860 reads the
		// time only for a sprite with a velocity, and no piece has one
		const std::vector<Rect> *rg = layer.Paint(image, (float)((double)timeGetTime() * 0.001), nullptr);
		if (rg) boxOf(*rg);
	} else {
		std::vector<Rect> whole{Rect{0, 0, width, height}};   // CreateRectRgn(0, 0, +0xb8, +0xbc)
		layer.DrawAll(&image);
		boxOf(whole);
	}
	for (Piece *p : pieces) p->SetUpdateFlag(false);
	int r[4] = {0, 0, 0, 0};
	bool render = true;
	if (!full) {
		if (kind == 1 || !lensMap.QueryRect(box, r)) render = false;
	} else {
		r[0] = 0;
		r[1] = 0;
		r[3] = lensMap.h;
		r[2] = lensMap.w;
	}
	if (render) {
		if (!(r[2] <= r[0] || r[3] <= r[1])) {   // IsRectEmpty
			const int x = pos.x - lensMap.w / 2, y = pos.y - lensMap.h / 2;
			lensMap.SetRangeA(&image, 0, 0);
			lensMap.SetRangeB(&dst, x + r[0], y + r[1]);
			lensMap.SetRangeX(r[0], r[1], r[2] - r[0], r[3] - r[1]);
			lensMap.Render(0xffff);
		}
		if (full) lastRect = RECT{0, 0, lensMap.w, lensMap.h};
		else lastRect = RECT{r[0], r[1], r[2], r[3]};
	} else {
		lastRect = RECT{r[0], r[1], r[2], r[3]};
	}
	dirty = false;
	fullRedraw = false;
	POINT tl = TopLeft();
	out = RECT{lastRect.left + tl.x, lastRect.top + tl.y, lastRect.right + tl.x, lastRect.bottom + tl.y};   // OffsetRect
	return true;
}

void LensSlot::ShowAll()   // 0x479ff0
{
	for (Piece *p : pieces) p->SetShown(true);
}

void LensSlot::ShowOnlyTop()   // 0x47a020
{
	if (pieces.empty()) return;   // PORT: the exe's front() of an empty list touched the list head (never reached: the callers just put a piece in)
	for (auto it = std::next(pieces.begin()); it != pieces.end(); ++it) (*it)->SetShown(false);
	pieces.front()->SetShown(true);
}

void LensSlot::BringToFront(Piece *p)   // 0x47a070
{
	if (pieces.empty()) return;
	auto it = std::find(pieces.begin(), pieces.end(), p);
	if (it == pieces.end()) return;
	pieces.erase(it);
	if (!pieces.empty()) pieces.front()->SetShown(!p->resting);
	p->SetShown(true);
	pieces.push_front(p);
	float &z = ZCounter();
	z = (float)((double)z - (double)kOne);   // FLOAT: g_005ad524 -= g_00586028 (stored)
	layer.SetSpriteZ(&p->sprite, z);          // (no effect while the sprite is not in the layer: Insert's front case)
	dirty = true;
}

int LensSlot::IndexOf(Piece *p) const   // 0x47a160
{
	int i = 0;
	for (Piece *q : pieces) {
		if (q == p) return i;
		i++;
	}
	return -1;
}

bool LensSlot::Reinsert(Piece *p, int at)   // 0x47a190
{
	bool wasResting = p->resting;
	if (!Remove(p)) return false;
	if (!Insert(p, at)) return false;
	if (wasResting) return Drop(p);
	return true;
}

bool LensSlot::Insert(Piece *p, int n)   // 0x47a1e0
{
	if (std::find(pieces.begin(), pieces.end(), p) != pieces.end()) return false;
	auto at = pieces.begin();
	while (n > 0 && at != pieces.end()) {
		++at;
		n--;
	}
	auto w = pieces.insert(at, p);
	double z;   // FLOAT: a register (double) until AddSprite's float argument
	if (w == pieces.begin()) {
		z = (double)ZCounter();
		BringToFront(p);
	} else if (w == std::prev(pieces.end())) {
		z = (double)layer.GetSpriteZ(&(*std::prev(w))->sprite) + 1.0;
	} else {
		z = ((double)layer.GetSpriteZ(&(*std::prev(w))->sprite) + (double)layer.GetSpriteZ(&(*std::next(w))->sprite)) * 0.5;
	}
	layer.AddSprite(&p->sprite, (float)z);
	p->resting = false;
	dirty = true;
	return true;
}

bool LensSlot::Remove(Piece *p)   // 0x47a310
{
	auto it = std::find(pieces.begin(), pieces.end(), p);
	if (it == pieces.end()) return false;
	Lift(p);
	layer.RemoveSprite(&p->sprite);
	pieces.erase(it);
	if (!pieces.empty() && pieces.front()->resting) pieces.front()->SetShown(true);
	dirty = true;
	if (!fullRedraw) fullRedraw = true;
	return true;
}

void LensSlot::Clear()   // 0x47a3c0
{
	pieces.clear();
	layer.RemoveAll();
	dirty = true;
}

void LensSlot::CenterPiece(Piece *p)   // 0x47a420 (equivalent row; integer: the centre per 1/1024)
{
	int r[4] = {0, 0, 0, 0};
	lensMap.GetBounds(r);
	int hw = (r[2] - r[0]) / 2, hh = (r[3] - r[1]) / 2;
	int idx = owner->PieceIndex(p);
	const SpriteConfig &c = idx >= 0 && idx < Config::kMaxSprites ? owner->m_config.sprites[idx] : kNoConfig;
	int a = c.centerX * p->sprite.width;    // (the sprite's +0x10: the shown image's width)
	int b = c.centerY * p->sprite.height;   // (+0x0c: its height)
	p->sprite.SetPosition((float)(hw - a / 1024), (float)(hh - b / 1024));
	dirty = true;
}

bool LensSlot::Lift(Piece *p)   // 0x47a520
{
	if (p->resting) {
		p->SetShown(true);
		p->resting = false;
		dirty = true;
		return true;
	}
	return false;
}

bool LensSlot::Drop(Piece *p)   // 0x47a550
{
	if (!p->resting) {
		p->SetShown(!pieces.empty() && p == pieces.front());
		p->resting = true;
		CenterPiece(p);
		dirty = true;
		return true;
	}
	return false;
}

Piece *LensSlot::PieceFromSprite(const Sprite *s) const   // 0x47a5a0
{
	for (Piece *p : pieces)
		if (&p->sprite == s) return p;
	return nullptr;
}

Piece *LensSlot::HitTest(POINT pt) const   // 0x47a5d0
{
	POINT tl = TopLeft();
	int lx = pt.x - tl.x, ly = pt.y - tl.y;
	if (lx >= 0 && ly >= 0 && lx < lensMap.w && ly < lensMap.h) {
		int u = 0, v = 0;
		if (lensMap.GetCell(lx, ly, u, v))
			if (Sprite *s = layer.HitTest(u, v)) return PieceFromSprite(s);
	}
	return nullptr;
}

RECT LensSlot::GetScreenRect() const   // 0x47a680
{
	POINT tl = TopLeft();
	return RECT{tl.x, tl.y, lensMap.w + tl.x, lensMap.h + tl.y};
}

bool LensSlot::ContainsPoint(POINT pt) const   // 0x47a6c0
{
	POINT tl = TopLeft();
	int lx = pt.x - tl.x, ly = pt.y - tl.y;
	if (lx >= 0 && ly >= 0 && lx < lensMap.w && ly < lensMap.h) {
		int u, v;
		return lensMap.GetCell(lx, ly, u, v);
	}
	return false;
}

void LensSlot::ScreenToLens(POINT pt, POINT *out) const   // 0x47a750 (out unchanged when the point has no cell)
{
	POINT tl = TopLeft();
	int u, v;
	if (lensMap.GetCell(pt.x - tl.x, pt.y - tl.y, u, v)) {
		out->x = u;
		out->y = v;
	}
}

void LensSlot::MovePiece(Piece *p, POINT pt)   // 0x47a7a0
{
	if (!p->resting) {
		p->sprite.SetPosition((float)pt.x, (float)pt.y);
		dirty = true;
	}
}

void LensSlot::PlaceOnBoard(Piece *p)   // 0x47a7d0
{
	if (IndexOf(p) < 0) return;
	int k = owner->PieceIndex(p);
	int r[4] = {0, 0, 0, 0};
	lensMap.GetBounds(r);
	const Config &g = owner->m_config;
	// FLOAT: (float)SolutionWidth * 0.5f in the register, truncated by __ftol
	int ox = FtoL((double)(float)g.solutionWidth * 0.5), oy = FtoL((double)(float)g.solutionHeight * 0.5);
	int cx = (r[0] + r[2]) / 2, cy = (r[3] + r[1]) / 2;
	const SpriteConfig &c = k >= 0 && k < Config::kMaxSprites ? g.sprites[k] : kNoConfig;
	Lift(p);
	MovePiece(p, POINT{cx - ox + c.finalX, cy - oy + c.finalY});
}

void LensSlot::RefreshPieces()   // 0x47a8e0
{
	for (Piece *p : pieces) UpdateVisibility(p);
}

void LensSlot::UpdateVisibility(Piece *p)   // 0x47a910
{
	int idx = owner->PieceIndex(p);
	const SpriteConfig &c = idx >= 0 && idx < Config::kMaxSprites ? owner->m_config.sprites[idx] : kNoConfig;
	bool v;
	if ((!p->resting || p == TopPiece()) && c.visible != 0) v = true;
	else v = owner->m_config.designer != 0;
	p->SetShown(v);
}

Piece *LensSlot::PieceAt(int n) const   // 0x47a9f0
{
	auto it = pieces.begin();
	for (int i = 0; i < n; i++) {
		if (it == pieces.end()) return nullptr;
		++it;
	}
	return it == pieces.end() ? nullptr : *it;
}

// ================================================================ CBumpyGlassObject (TU 39 / 40)
namespace {
std::string WriterText()   // the event log's writer (evlog::SetPuzzleWriter): this type's text while it is the open puzzle, else the other types'
{
	if (LensBenderObject *o = Live()) return HookStateText(*o, false);
	return evlog::PuzzleText();
}
} // namespace

LensBenderObject *Live() { return dynamic_cast<LensBenderObject *>(PG().puzzle.get()); }

LensBenderObject::LensBenderObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x471380
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	m_hintStep = 0;
	m_busy = true;
	evlog::SetPuzzleWriter(&WriterText);   // PORT: the test hook's `pz` text (falls back to the other types' when this one is not open)
}

LensBenderObject::~LensBenderObject()   // 0x4715e0
{
	Teardown();
}

void LensBenderObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	FreeLevel();
	UnloadSounds();
}

HWND LensBenderObject::Start(HINSTANCE inst, HWND parent)   // 0x4716c0
{
	m_busy = true;
	CBasePuzzle::Start(inst, parent);
	CreateBackBuffer(0, 0, 0);
	CreatePuzzleWindow(0, 0);
	m_host->Init("");   // Init_00424ad0(0)
	LoadSounds();
	if (!m_tile.Load("tile.bmp", m_dirType, 0, 0, 1)) return nullptr;
	if (!m_tile.SetBitDepth(16)) return nullptr;
	if (!m_back.Load("BGback.bmp", m_dirType, 0, 0, 1)) return nullptr;
	if (!m_back.SetBitDepth(16)) return nullptr;
	// the command line's first word not starting with '-' names another puzzle file (a developer's start): PORT: the port has no such
	// command line; puzzle.bgl of the puzzle's folder, as the game always loads it
	if (!LoadPuzzle(m_dirPuzzle, "puzzle.bgl")) return nullptr;
	if (AnyPieceMoved()) RepaintLenses(false);
	m_busy = false;
	return m_hwndPuzzle;
}

bool LensBenderObject::LoadSounds()   // 0x471920
{
	if (m_host->IsAudioAvailable()) {
		m_soundOk = true;
		for (int id : kSounds) {
			std::string s = ExeString((uint32_t)id);
			if (!(!s.empty() && Music_LoadSound(id, s, m_dirType))) m_soundOk = false;
		}
	} else {
		m_soundOk = false;
	}
	return m_soundOk;
}

void LensBenderObject::UnloadSounds()   // 0x471b20
{
	for (int id : kSounds) Music_FreeSound(id);
}

bool LensBenderObject::LoadPuzzle(Directory *dir, const std::string &file)   // 0x471b70 (equivalent row)
{
	std::string name = file;
	if (Ext(name).empty()) name += ".bgl";
	FreeLevel();
	bool ok = true;
	{
		MultiFile f;
		if (!dir || !f.Open(name, dir, true)) {
			m_config.Reset();   // h79c.v2(): every option at its default
		} else {
			LineReader rd;
			rd.get = [&f](std::string &d) { return f.ReadLine(d, 0x100); };
			if (!m_config.Load(rd)) ok = false;
		}
	}
	// new BumpyPiece[ObjectCount]. PORT: a count outside 0 .. 30 (the configuration's sprite table) is clamped; the exe indexed past the table
	int n = std::max(0, std::min(m_config.objectCount, (int)Config::kMaxSprites));
	m_pieces = std::vector<Piece>((size_t)n);
	std::string c = StripExt(file);
	{
		MultiFile f2;
		if (dir && f2.Open("tile.bmp", dir, true)) {
			f2.Close();
			if (!m_tile.Load("tile.bmp", dir, 0, 0, 1)) ok = false;
			else if (!m_tile.SetBitDepth(16)) ok = false;
		}
	}
	bool prog = OpenProgress();   // NCProg: OpenProgress(g_005ba3c8, g_005ac744, 0, 100) (the texts are not read by the box)
	if (!LoadForDifficulty()) ok = false;
	if (!LoadPieceImages(dir, c)) ok = false;
	if (prog) CloseProgress();
	PlaceInitialPieces();
	CenterFixup();
	return ok;
}

void LensBenderObject::CenterFixup()   // 0x471b70's tail
{
	bool any = false;
	for (size_t i = 0; i < m_pieces.size(); i++) {
		SpriteConfig &c = m_config.sprites[i];
		Piece *e = &m_pieces[i];
		if (c.centerX < 0 || c.centerY < 0) {
			if (c.centroidX >= 0 && c.centroidY >= 0) {
				unsigned w = (unsigned)e->sprite.width, h = (unsigned)e->sprite.height;
				// (CentroidX << 10) / width: an UNSIGNED division (the sprite's size is unsigned). PORT: a zero size (a missing image)
				// divided by zero in the exe; 0x200 here
				c.centerX = w ? (int)(((unsigned)(c.centroidX << 10)) / w) : 0x200;
				if (c.centerX < 0) c.centerX = 0;
				else if (c.centerX > 0x3ff) c.centerX = 0x3ff;
				c.centerY = h ? (int)(((unsigned)(c.centroidY << 10)) / h) : 0x200;
				if (c.centerY < 0) c.centerY = 0;
				else if (c.centerY > 0x3ff) c.centerY = 0x3ff;
			} else {
				c.centerY = 0x200;
				c.centerX = 0x200;
			}
			any = true;
			int k = FindSlotOfPiece(e);
			if (k != 6 && k >= 0) m_slots[k].CenterPiece(e);   // PORT: a piece in no slot (k = -1) indexed before the slots in the exe
		}
	}
	if (any)
		for (LensSlot &s : m_slots) s.Invalidate();
}

bool LensBenderObject::LoadPieceImages(Directory *dir, const std::string &name)   // 0x472080 (equivalent row)
{
	SendMessageA(m_hwndPuzzle, WM_SETCURSOR, (WPARAM)(uintptr_t)m_hwndPuzzle, 0);   // UpdateCursor 0x472b80
	int n = (int)m_pieces.size();
	for (int i = 0; i < n; i++) {
		m_pieces[i].LoadImages(dir, name, i);   // (its result is not read)
		SetProgress((i + 1) * 50 / n + 50);
	}
	if (m_config.solutionWidth == 0 || m_config.solutionHeight == 0) SolutionSizeFromPieces();
	return true;
}

void LensBenderObject::SolutionSizeFromPieces()
{
	for (size_t i = 0; i < m_pieces.size(); i++) {
		int x = m_config.sprites[i].finalX + m_pieces[i].sprite.width;
		int y = m_config.sprites[i].finalY + m_pieces[i].sprite.height;
		if (x > m_config.solutionWidth) m_config.solutionWidth = x;
		if (y > m_config.solutionHeight) m_config.solutionHeight = y;
	}
}

bool LensBenderObject::LoadForDifficulty()   // 0x472150 (byte-exact row)
{
	std::string name;
	switch (m_config.difficulty) {
	case 0: name = "tutor"; break;
	case 2: name = "medium"; break;
	case 3: name = "hard"; break;
	default: name = "easy"; break;
	}
	m_layout.sec.Reset();
	{
		MultiFile f;
		if (m_dirType && f.Open(name + ".ini", m_dirType, true)) {
			LineReader rd;
			rd.get = [&f](std::string &d) { return f.ReadLine(d, 0x100); };
			LoadStream(m_layout.sec, rd);
		}
	}
	for (int i = 0; i < 7; i++) {
		char s[64];
		std::snprintf(s, sizeof s, "%s_lens%d.rtrt", name.c_str(), i);
		if (!m_slots[i].Setup(i, this, m_dirType, s, POINT{m_layout.lensX[i], m_layout.lensY[i]}, i != 6,
		                      POINT{m_layout.buttonX[i], m_layout.buttonY[i]}))
			return false;
		SetProgress((i + 1) * 50 / 7);
	}
	return true;
}

bool LensBenderObject::MovePieceToSlot(Piece *p, int to, bool silent)   // 0x472450
{
	int cur = FindSlotOfPiece(p);
	if (cur != to) {
		if (cur >= 0) m_slots[cur].Remove(p);
		if (to >= 0) {
			LensSlot &s = m_slots[to];
			s.Insert(p, 0);
			if (!silent && to != 6) s.Drop(p);
		}
		return true;
	}
	return false;
}

void LensBenderObject::CheckSolved()   // 0x4724d0
{
	if (m_solved) return;
	m_solved = true;
	for (int i = 0; i < 6; i++)
		if (!m_slots[i].pieces.empty()) {
			m_solved = false;
			break;
		}
	if (!m_config.designer && m_solved) {
		m_host->SetMode(0);
		SetHintStep(0);
		m_slots[6].ShowAll();
		RepaintLenses(true);
		m_host->NotifyFinish();
	}
}

void LensBenderObject::RepaintLenses(bool full)   // 0x472560
{
	if (full && m_back.HasPixels()) m_work.BitBlt(0, 0, m_back.Width(), m_back.Height(), &m_back, 0, 0, kRopSrcCopy);
	std::vector<RECT> dirty;
	for (LensSlot &s : m_slots) {
		RECT r;
		if (s.Paint(m_work, full, r)) dirty.push_back(r);
	}
	if (full) InvalidateRect(m_hwndPuzzle, nullptr, 0);
	else
		for (const RECT &r : dirty) InvalidateRect(m_hwndPuzzle, &r, 0);   // InvalidateRgn of their union
	UpdateWindow(m_hwndPuzzle);
}

void LensBenderObject::RefreshAllSlots()   // 0x472ba0
{
	for (LensSlot &s : m_slots) s.RefreshPieces();
}

void LensBenderObject::PlaceInitialPieces()   // 0x472bc0
{
	int n = (int)m_pieces.size();
	for (int i = 0; i < n; i++) {
		Piece *p = &m_pieces[i];
		const SpriteConfig &c = m_config.sprites[i];
		MovePieceToSlot(p, c.initialStack, false);
		if (c.initialStack == 6) {
			m_slots[6].PlaceOnBoard(p);
			if (p->state == 0) p->state = 1;
			RefreshPiece(p, false);
		}
	}
	for (int i = 0; i < n; i++) {
		Piece *p = &m_pieces[i];
		int k = FindSlotOfPiece(p);
		// PORT: an InitialStack outside 0 .. 6 left the piece in no slot (k = -1): the exe indexed before the slots; skipped here
		if (m_config.sprites[i].initialStack != 6 && k >= 0) m_slots[k].Reinsert(p, m_config.sprites[i].initialOrder);
	}
	RefreshAllSlots();
	RotateAllPieces();
	Rect r{0, 0, 0x288, 0x21c};
	m_work.FillRect(&r, 0);
	RepaintLenses(true);
	SetHintStep(0);
	SetHintStep(1);
}

void LensBenderObject::FreeLevel()   // 0x472cf0
{
	for (LensSlot &s : m_slots) s.Clear();
	m_pieces.clear();
}

void LensBenderObject::RotateAllPieces()   // 0x473fa0
{
	for (size_t i = 0; i < m_pieces.size(); i++) {
		Piece *p = &m_pieces[i];
		p->Rotate(m_config.sprites[i].angle);
		p->RebuildSurface();
		if (p->resting) {
			int k = FindSlotOfPiece(p);
			if (k >= 0) m_slots[k].CenterPiece(p);   // PORT: k = -1 indexed before the slots in the exe (a piece in no slot)
		}
	}
}

void LensBenderObject::RefreshPiece(Piece *p, bool repaint)   // 0x474030
{
	if (!p) return;
	p->RebuildSurface();
	int k = FindSlotOfPiece(p);
	if (k >= 0) m_slots[k].dirty = true;
	if (repaint) RepaintLenses(false);
}

bool LensBenderObject::TryAttach(Piece *p)   // 0x474070
{
	int k = PieceIndex(p);
	int v = FindSlotOfPiece(p);
	if (HasNeighbourInSlot(p, 6) && k >= 0 && k < Config::kMaxSprites && m_config.sprites[k].finalStack == v) {
		Music_PlaySound(kSndAttach);
		AttachAndFlash(p, true);
		// (THE ORIGINAL FAULTS here when the game was closed inside AttachAndFlash's success box: the puzzle is deleted and SetHintStep reads
		// it (REF28's lb_probe1). The port keeps the object until the outer loop ends (KeepShutdownLeftovers, docs/PORT_M16.md) and goes on.)
		if (!SetHintStep(5) && !SetHintStep(3)) SetHintStep(2);
		return true;
	}
	Music_PlaySound(kSndWrong);
	int idx = v >= 0 && v <= 6 ? kOpposite[v] : -1;   // PORT: a piece in no slot (v = -1) read before the table in the exe
	MovePieceToSlot(p, idx, false);
	if (idx >= 0) {
		LensSlot &s = m_slots[idx];
		s.Drop(p);
		s.ShowOnlyTop();
		s.Invalidate();
	}
	RepaintLenses(false);
	SetHintStep(4);
	return false;
}

void LensBenderObject::AttachAndFlash(Piece *p, bool animate)   // 0x474170
{
	MovePieceToSlot(p, 6, false);
	m_slots[6].PlaceOnBoard(p);
	p->SetShown(true);
	if (p->state == 0) p->state = 1;
	if (animate) {
		// FrameLimiter: 200 ms (g_005acffc) per half flash measured on timeGetTime, the rest slept (the harness's clock does not see Sleep)
		auto limited = [&](int st) {
			DWORD start = timeGetTime();
			timeBeginPeriod(1);
			p->state = st;
			p->SetUpdateFlag(true);
			RefreshPiece(p, true);
			DWORD e = timeGetTime() - start;
			if (e < kFlashMs) Sleep(kFlashMs - e);
			timeEndPeriod(1);
		};
		for (int i = 0; i < m_config.flashCount; i++) {
			limited(2);
			limited(1);
		}
	} else {
		RefreshPiece(p, false);
	}
	if (animate) RepaintLenses(false);
	CheckSolved();
}

int LensBenderObject::FindSlotOfPiece(Piece *p) const   // 0x474300
{
	for (int i = 0; i < 7; i++)
		if (m_slots[i].IndexOf(p) >= 0) return i;
	return -1;
}

int LensBenderObject::HitTestSlot(POINT pt) const   // 0x474340
{
	for (int i = 0; i < 7; i++)
		if (m_slots[i].ContainsPoint(pt)) return i;
	return -1;
}

bool LensBenderObject::HasNeighbourInSlot(Piece *p, int slot) const   // 0x474410 -> HasNeighbourInSlotByIndex 0x474380
{
	int idx = PieceIndex(p);
	if (idx < 0 || idx >= Config::kMaxSprites) return false;
	const std::string &s = m_config.sprites[idx].adjacency;
	for (size_t k = 0; k < std::strlen(s.c_str()); k++) {
		int c = s[k] - 'A';
		// PORT: a letter outside the pieces read past the tables in the exe; skipped (none on the disc: tools/BLD5/lbinventory.py)
		if (c < 0 || c >= (int)m_pieces.size()) continue;
		if (m_config.sprites[c].visible != 0)
			if (m_slots[slot].IndexOf(const_cast<Piece *>(&m_pieces[(size_t)c])) >= 0) return true;
	}
	return false;
}

void LensBenderObject::OnAttachButton(LensSlot *s)   // 0x4767d0
{
	LensBenderObject *o = s->owner;
	Piece *p = s->TopPiece();
	if (!p) {
		Music_PlaySound(kSndWrong);
		return;
	}
	o->TryAttach(p);
}

void LensBenderObject::PaintSlots(HDC hdc, const RECT &rc)   // 0x476800
{
	if (m_busy) return;
	if (m_host->GetPauseCount() > 0) {
		PaintBackdropDC(hdc);
		return;
	}
	for (LensSlot &s : m_slots)
		if (s.button) s.button->Draw(m_work);   // PrePaint 0x479d40
	if (m_work.HasPixels()) {
		HDC src = CreateSurfaceDC(m_work);
		BitBlt(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
		DeleteDC(src);
	}
	// DrawDebugLabels 0x4777e0: only with the configuration's Debug (0 in every file of the disc). PORT: not ported (a designer's aid)
	PaintOverlays(hdc);
}

bool LensBenderObject::OnSetCursor()   // 0x4768e0 (the cursors of the exe's resources: not state)
{
	if (m_hintMode) {
		SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA(0x2db6)));
		return true;
	}
	if (m_drag.dragging && m_drag.overNothing) {
		SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA(0x2cef)));
		return true;
	}
	if (m_config.designer) {
		SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA(0x2cee)));
		return true;
	}
	return CBasePuzzle::HandleMsg(m_hwndPuzzle, WM_SETCURSOR, (WPARAM)(uintptr_t)m_hwndPuzzle, MAKELPARAM(1, 1)) != 0;
}

void LensBenderObject::ForwardMouse(UINT msg, WPARAM keys, POINT pt)
{
	for (LensSlot &s : m_slots)
		if (s.button) s.button->WndProc(m_hwndPuzzle, msg, keys, MAKELPARAM(pt.x, pt.y));
}

void LensBenderObject::OnLButtonDown(UINT keys, POINT pt)   // 0x4769a0
{
	bool ctrl = m_host->GetFlag4B1() && (keys & MK_CONTROL) != 0;
	int k = HitTestSlot(pt);
	if (k < 0) {
		ForwardMouse(WM_LBUTTONDOWN, keys, pt);
		return;
	}
	if (k == 6) {
		if (!ctrl) {
			Music_PlaySound(kSndWrong);
			RepaintLenses(false);
			return;
		}
		Piece *q = m_slots[6].HitTest(pt);   // (the developer's Ctrl+click: g_005ba4b1 is never set in the retail exe)
		if (q && q->IsLarge()) q->state = 0;
	}
	Piece *p = m_slots[k].HitTest(pt);
	if (!p) {
		ForwardMouse(WM_LBUTTONDOWN, keys, pt);
		RepaintLenses(false);
		return;
	}
	if (!m_hintMode && (!m_host->GetFlag4B1() || !(keys & MK_SHIFT))) {
		Music_PlaySound(kSndLift);
		m_drag.dragging = true;
		m_drag.fromSlot = k;
		m_drag.held = p;
		m_drag.startPt = pt;
		if (k == 6) {
			m_drag.hoverSlot = -1;
			m_drag.fromMiddle = true;
		} else {
			m_drag.hoverSlot = k;
			m_drag.fromMiddle = false;
		}
		m_drag.overNothing = false;
		POINT off{0, 0};
		m_slots[k].ScreenToLens(pt, &off);
		POINT ip{FtoL(p->sprite.x), FtoL(p->sprite.y)};   // the sprite's place truncated (__ftol)
		m_drag.dragOffset = POINT{ip.x - off.x, ip.y - off.y};
		m_slots[k].Lift(p);
		m_slots[k].BringToFront(p);
		SetCapture(m_hwndPuzzle);
		RepaintLenses(false);
		return;
	}
	if (m_hintMode) {
		m_host->AfterHintUsed(true);
		ShowHint(false);
	}
	AttachAndFlash(p, true);   // the hint: attached without the lens / neighbour rule (REF28 oddity 6)
	RepaintLenses(false);
	CheckSolved();
	RepaintLenses(false);
}

void LensBenderObject::OnLButtonUp(UINT keys, POINT pt)   // 0x476c50
{
	(void)pt;
	bool ctrl = m_host->GetFlag4B1() && (keys & MK_CONTROL);
	if (!m_drag.dragging) {
		ForwardMouse(WM_LBUTTONUP, keys, pt);
	} else {
		ReleaseCapture();
		m_drag.dragging = false;
		bool done = false;
		if (m_drag.fromMiddle) {
			if (ctrl) {
				Music_PlaySound(kSndAttach);
				MovePieceToSlot(m_drag.held, 6, false);
				m_slots[6].PlaceOnBoard(m_drag.held);
				m_drag.held->SetShown(true);
				done = true;
			}
		} else if (m_drag.hoverSlot >= 0) {
			// ORIGINAL QUIRK (REF28 oddity 2): released over no lens, the piece drops into the last lens it passed (hoverSlot is kept)
			Music_PlaySound(kSndDrop);
			LensSlot &s = m_slots[m_drag.hoverSlot];
			s.Drop(m_drag.held);
			s.ShowOnlyTop();
			s.Invalidate();
			m_drag.hoverSlot = -1;
			done = true;
		}
		if (!done) {
			Music_PlaySound(kSndBack);
			if (m_drag.hoverSlot == m_drag.fromSlot) m_slots[m_drag.fromSlot].Drop(m_drag.held);
			else MovePieceToSlot(m_drag.held, m_drag.fromSlot, false);
		}
	}
	RepaintLenses(false);
	CheckSolved();
}

void LensBenderObject::OnRButtonDown(UINT, POINT pt)   // 0x476e00
{
	if (!m_drag.dragging) {
		int i = HitTestSlot(pt);
		if (i >= 0 && i != 6)
			if (Piece *p = m_slots[i].TopPiece()) {
				TryAttach(p);
				return;
			}
	}
	Music_PlaySound(kSndWrong);
}

void LensBenderObject::OnMouseMove(UINT keys, POINT pt)   // 0x476e50 (byte-exact row)
{
	if (GetCapture()) OnSetCursor();
	if (!m_drag.dragging) {
		ForwardMouse(WM_MOUSEMOVE, keys, pt);
		return;
	}
	int k = HitTestSlot(pt);
	if (k < 0) {
		m_drag.overNothing = true;
		m_drag.fromMiddle = false;
	} else if (k == 6) {
		m_drag.overNothing = true;
		m_drag.fromMiddle = true;
	} else {
		m_drag.overNothing = false;
		m_drag.fromMiddle = false;
		if (k != m_drag.hoverSlot) {
			Music_PlaySound(kSndEnter);
			MovePieceToSlot(m_drag.held, k, true);
			m_drag.hoverSlot = k;
			m_slots[k].BringToFront(m_drag.held);
		}
	}
	if (m_drag.hoverSlot >= 0) {
		// the pointer in the hovered lens's turned space. FLOAT: the centre and the half size as floats; Translate(-c), RotateZ(angle of
		// g_00589740), Translate(half size); the point through XformPoint2 0x4dc220; truncated (__ftol)
		LensSlot &s = m_slots[m_drag.hoverSlot];
		float ang = kAngles[m_drag.hoverSlot];
		float c[2] = {(float)s.pos.x, (float)s.pos.y};
		RECT r = s.GetScreenRect();
		slices::Xform mat;
		float t1[3] = {-c[0], -c[1], 0.0f};
		mat.Translate(t1);
		RotateZ(mat, ang);
		float t2[3] = {(float)((r.right - r.left) / 2), (float)((r.bottom - r.top) / 2), 0.0f};
		mat.Translate(t2);
		float p[2] = {(float)pt.x, (float)pt.y}, q[2];
		Xform2(mat, q, p);
		POINT ip{FtoL(q[0]), FtoL(q[1])};
		s.MovePiece(m_drag.held, POINT{m_drag.dragOffset.x + ip.x, m_drag.dragOffset.y + ip.y});
	}
	RepaintLenses(false);
}

void LensBenderObject::OnKeyDown(UINT vk, int, int)   // 0x477130
{
	// the designer keys need the developer flag g_005ba4b1 (never set in the retail exe): Space / Enter / B / R beep, C / D / L / S / U
	// beep; the arrows do nothing; other keys go to the base class. PORT: MessageBeep has no sound and no event in the port (the hook's is
	// silent too)
	(void)vk;
}

LRESULT LensBenderObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x477590
{
	if (m_host->GetPauseCount() > 0 && msg != WM_PAINT && msg != WM_SETCURSOR) return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	POINT pt{(int16_t)(lp & 0xffff), (int16_t)((lp >> 16) & 0xffff)};   // MAKEPOINTS: signed
	switch (msg) {
	case WM_PAINT: {
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		PaintSlots(ps.hdc, ps.rcPaint);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_ERASEBKGND: return 1;
	case WM_SETCURSOR: return OnSetCursor() ? 1 : 0;
	case WM_KEYDOWN:
		switch (wp) {
		case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_SPACE: case VK_RETURN: case 'B': case 'C': case 'D': case 'L': case 'R':
		case 'S': case 'U':
			OnKeyDown((UINT)wp, (int)(lp & 0xffff), (int)((lp >> 16) & 0xffff));
			break;
		default:
			CBasePuzzle::HandleMsg(m_hwndPuzzle, WM_KEYDOWN, wp, lp);
			break;
		}
		return 0;
	case WM_MOUSEMOVE: OnMouseMove((UINT)wp, pt); return 0;
	case WM_LBUTTONDOWN: OnLButtonDown((UINT)wp, pt); return 0;
	case WM_LBUTTONUP: OnLButtonUp((UINT)wp, pt); return 0;
	case WM_RBUTTONDOWN: OnRButtonDown((UINT)wp, pt); return 0;
	case WM_RBUTTONUP: return 0;     // OnRButtonUp: empty (the folded `ret 0xc` 0x574460)
	case WM_MOUSEWHEEL: return 0;    // OnMouseWheel 0x477120: empty
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

void LensBenderObject::OnPause() { InvalidateRect(m_hwndPuzzle, nullptr, 0); }    // v12 0x4777c0
void LensBenderObject::OnResume() { InvalidateRect(m_hwndPuzzle, nullptr, 0); }   // v13 0x4777c0 (folded)

bool LensBenderObject::SaveBgl(Directory *dir, const std::string &file)   // 0x478530 (byte-exact row)
{
	std::string name = file;
	if (Ext(name).empty()) name += ".bgl";
	for (size_t k = 0; k < m_pieces.size(); k++) {
		Piece *p = &m_pieces[k];
		int s = FindSlotOfPiece(p);
		m_config.sprites[k].initialStack = s;
		m_config.sprites[k].initialOrder = s == 6 ? 0 : (s >= 0 ? m_slots[s].IndexOf(p) : -1);   // PORT: s = -1 read before the slots in the exe
	}
	MultiFile f;
	if (!dir || !f.Create(name, dir)) return false;
	std::string t = m_config.SaveText();
	size_t a = 0;
	bool ok = true;
	while (a < t.size() && ok) {   // one WriteString (slot 26: LF written as CR LF) per line, as SaveStream writes them
		size_t e = t.find('\n', a);
		ok = f.WriteString(t.substr(a, e - a + 1));
		a = e + 1;
	}
	f.Close();
	return ok;
}

void LensBenderObject::AutoSolve()   // v22 0x478790 (Free Puzzle)
{
	for (size_t i = 0; i < m_pieces.size(); i++) AttachAndFlash(&m_pieces[i], false);
	RepaintLenses(true);
	CheckSolved();
}

void LensBenderObject::ShowHint(bool on)   // v25 0x4787e0
{
	if (on) {
		m_hintMode = true;
		std::string s;
		LangText(0x2e94, s);
		ShowPrompt(s, kTipPos, 0x270);
	} else {
		m_hintMode = false;
		UpdateWindow(m_hwndPuzzle);
		ShowPrompt("", kTipPos, 0x270);
	}
}

bool LensBenderObject::SaveState(Directory *dir) { return SaveBgl(dir, "puzzle.bgl"); }   // v26 0x4789f0

bool LensBenderObject::Restart()   // v27 0x478770 (ORIGINAL QUIRK, REF28 oddity 3: m_solved and the pieces' m_nState are not reset)
{
	PlaceInitialPieces();
	RepaintLenses(true);
	return true;
}

bool LensBenderObject::SetHintStep(int n)   // 0x4788c0 (the lesson's tips 0x2eae .. at g_005bb4a0, width 0x270)
{
	if (m_lessonMode) {
		if (n == 0) {
			m_hintStep = 0;
			ShowTip("", kTipPos, 0x270, 1);
			return true;
		}
		if (m_hintStep + 1 == n) {
			m_hintStep = n;
			std::string s;
			if (!LangText((uint32_t)(m_hintStep + 0x2ead), s)) return false;
			ShowTip(s, kTipPos, 0x270, 1);
			return true;
		}
	}
	return false;
}

bool LensBenderObject::AnyPieceMoved() const   // 0x478a60
{
	for (const LensSlot &s : m_slots)
		if (s.dirty) return true;
	return false;
}

// ================================================================ the hook's texts and commands (REF28's th_lbtext / th_lbpoint / th_lbcmd)
namespace {
int F2i(float f) { return (int)(f < 0 ? (double)f - 0.5f : (double)f + 0.5f); }   // th_f2i (its float argument)

int SlotOf(const LensBenderObject &o, const Piece *p, int *at)
{
	for (int s = 0; s < 7; s++) {
		int i = 0;
		for (const Piece *q : o.m_slots[s].pieces) {
			if (q == p) {
				if (at) *at = i;
				return s;
			}
			i++;
		}
	}
	return -1;
}

bool LayerZ(const LensSlot &s, const Sprite *spr, float &z)   // th_lbz: the sprite's z in the slot's layer
{
	for (const SpriteLayer::ZEnt &e : s.layer.sprites)
		if (e.s == spr) {
			z = e.z;
			return true;
		}
	return false;
}

POINT ScriptPoint(const LensBenderObject &o, POINT p)   // ClientToScreen of the puzzle window (pbwin: screen = the main window's client)
{
	if (HWND w = o.Wnd()) ClientToScreen(w, &p);
	return p;
}
} // namespace

bool HookPoint(const LensBenderObject &o, int slot, int want, POINT &out)   // th_lbpoint (script coordinates)
{
	const LensSlot &s = o.m_slots[slot];
	int cx = s.pos.x, cy = s.pos.y, w = s.lensMap.w, h = s.lensMap.h;
	int rmax = (w > h ? w : h) / 2 + 2;
	auto tryAt = [&](int x, int y) {
		POINT p{x, y};
		if (want < 0) return s.ContainsPoint(p);
		const Piece *hit = s.HitTest(p);
		return hit && o.PieceIndex(hit) == want;
	};
	POINT bp{0, 0};
	bool found = false;
	for (int r = 0; r <= rmax && !found; r += 2) {
		for (int k = -r; k <= r && !found; k += 2) {
			if (tryAt(cx + k, cy - r)) { bp = POINT{cx + k, cy - r}; found = true; }
			else if (r && tryAt(cx + k, cy + r)) { bp = POINT{cx + k, cy + r}; found = true; }
		}
		for (int k = -r + 2; k <= r - 2 && !found; k += 2) {
			if (tryAt(cx - r, cy + k)) { bp = POINT{cx - r, cy + k}; found = true; }
			else if (tryAt(cx + r, cy + k)) { bp = POINT{cx + r, cy + k}; found = true; }
		}
	}
	if (!found) return false;
	out = ScriptPoint(o, bp);
	return true;
}

std::string HookStateText(LensBenderObject &o, bool dump)   // th_lbtext
{
	char line[900];
	std::string t;
	const int n = std::max(0, std::min(o.m_config.objectCount, 64));
	const Drag &d = o.m_drag;
	// HOOK91 begin (docs/EVENT_LOG.md v9.1, docs/HOOK_M91.md): from / hover / frommiddle / overnothing print `-` until the first drag, as
	// th_lbtext: the exe's test is the held piece +0x77c (0 from the constructor 0x471380, set only at a drag's start in OnLButtonDown
	// 0x4769a0); the port's is the same field, Drag::held (nullptr until that start, never cleared).
	char fr[16], hv[16], fm[16], on[16];
	if (d.held) {
		std::snprintf(fr, sizeof fr, "%d", d.fromSlot); std::snprintf(hv, sizeof hv, "%d", d.hoverSlot);
		std::snprintf(fm, sizeof fm, "%d", (int)d.fromMiddle); std::snprintf(on, sizeof on, "%d", (int)d.overNothing);
	} else { std::snprintf(fr, sizeof fr, "-"); std::snprintf(hv, sizeof hv, "-"); std::snprintf(fm, sizeof fm, "-"); std::snprintf(on, sizeof on, "-"); }
	std::snprintf(line, sizeof line, "lens: pieces %d hint %d solved %d hintstep %d busy %d drag %d from %s held %d hover %s frommiddle %s overnothing %s start %ld,%ld "
	              "offset %ld,%ld z %d designer %d lesson %d", n, (int)o.m_hintMode, (int)o.m_solved, o.m_hintStep, (int)o.m_busy, (int)d.dragging, fr,
	              d.held ? o.PieceIndex(d.held) : -1, hv, fm, on, (long)d.startPt.x, (long)d.startPt.y,
	              (long)d.dragOffset.x, (long)d.dragOffset.y, F2i(ZCounter() * 1000), o.m_config.designer, (int)o.m_lessonMode);
	// HOOK91 end
	t += line;
	if (dump) {
		POINT w = ScriptPoint(o, POINT{0, 0});
		std::snprintf(line, sizeof line, " window origin %ld,%ld", (long)w.x, (long)w.y);
		t += line;
	}
	t += "\n";
	for (int k = 0; k < 7; k++) {
		const LensSlot &s = o.m_slots[k];
		std::snprintf(line, sizeof line, " slot %d count %d pieces ", k, (int)s.pieces.size());
		t += line;
		if (s.pieces.empty()) t += "-";
		bool first = true;
		for (const Piece *p : s.pieces) {
			t += (first ? "" : ",") + std::to_string(o.PieceIndex(p));
			first = false;
		}
		if (dump) {
			POINT c{-1, -1};
			HookPoint(o, k, -1, c);
			std::snprintf(line, sizeof line, " centre %d,%d size %dx%d angle %d click %ld,%ld", s.pos.x, s.pos.y, s.lensMap.w, s.lensMap.h, F2i(s.angle), (long)c.x,
			              (long)c.y);
			t += line;
		}
		t += "\n";
	}
	int mid = 0;
	for (int i = 0; i < n && i < (int)o.m_pieces.size(); i++) {
		const Piece &p = o.m_pieces[(size_t)i];
		const SpriteConfig &c = i < Config::kMaxSprites ? o.m_config.sprites[i] : kNoConfig;
		int at = -1, s = SlotOf(o, &p, &at);
		float z = 0;
		bool hz = s >= 0 && LayerZ(o.m_slots[s], &p.sprite, z);
		mid += s == 6;
		std::snprintf(line, sizeof line, " piece %d slot %d at %d state %d resting %d shown %d pos %d,%d z %s", i, s, at, p.state, (int)p.resting, (int)p.Shown(),
		              F2i(p.sprite.x * 1000), F2i(p.sprite.y * 1000), hz ? "" : "-");
		t += line;
		if (hz) t += std::to_string(F2i(z * 1000));
		t += " final " + std::to_string(c.finalStack);
		if (dump) {
			POINT q{-1, -1};
			if (s >= 0 && s < 6) HookPoint(o, s, i, q);
			std::snprintf(line, sizeof line, " visible %d finalpos %d,%d initial %d,%d angle %d adj %s size %dx%d click %ld,%ld", c.visible, c.finalX, c.finalY,
			              c.initialStack, c.initialOrder, F2i(c.angle), c.adjacency.c_str(), p.sprite.width, p.sprite.height, (long)q.x, (long)q.y);
			t += line;
		}
		t += "\n";
	}
	std::snprintf(line, sizeof line, "lens: %d of %d pieces in the middle\n", mid, n);
	t += line;
	return t;
}

namespace {
struct HookState { long left = 0, waitN = 0, wait = 40; int k = 0; };
HookState &HS()
{
	static HookState h;
	return h;
}
std::string Pt(POINT p) { return std::to_string(p.x) + "," + std::to_string(p.y); }
void Ev(const std::string &what, int k, POINT a, POINT b, bool hasB)   // th_lbev: `cmd.lb@script NAME K X,Y [X2,Y2]`
{
	if (evlog::On(1)) evlog::EmitAt("cmd.lb", "script", what + " " + std::to_string(k) + " " + Pt(a) + (hasB ? " " + Pt(b) : std::string()));
}
void DragPush(const HookIo &io, POINT a, POINT b, int steps)   // th_lbdragpush
{
	io.push(WM_MOUSEMOVE, a.x, a.y);
	io.push(WM_LBUTTONDOWN, a.x, a.y);
	for (int i = 1; i <= steps; i++) io.push(WM_MOUSEMOVE, a.x + (b.x - a.x) * i / steps, a.y + (b.y - a.y) * i / steps);
	io.push(WM_LBUTTONUP, b.x, b.y);
}
void RClickPush(const HookIo &io, POINT a)
{
	io.push(WM_MOUSEMOVE, a.x, a.y);
	io.push(WM_RBUTTONDOWN, a.x, a.y);
	io.push(WM_RBUTTONUP, a.x, a.y);
}
int PieceSlot(const LensBenderObject &o, int k, int *at)   // th_lbslotof
{
	if (k < 0 || k >= (int)o.m_pieces.size()) return -1;
	return SlotOf(o, &o.m_pieces[(size_t)k], at);
}
bool Neighbour(const LensBenderObject &o, int k)   // th_lbnbr
{
	if (k < 0 || k >= Config::kMaxSprites) return false;
	const std::string &adj = o.m_config.sprites[k].adjacency;
	int n = std::max(0, std::min(o.m_config.objectCount, 64));
	for (size_t i = 0; i < adj.size() && i < 64; i++) {
		int c = adj[i] - 'A';
		if (c < 0 || c >= n || c >= Config::kMaxSprites) continue;
		if (o.m_config.sprites[c].visible && PieceSlot(o, c, nullptr) == 6) return true;
	}
	return false;
}
int Atoi(const std::vector<std::string> &t, size_t i, int def) { return t.size() > i ? std::atoi(t[i].c_str()) : def; }
} // namespace

bool HookIsCommand(const std::string &c) { return c == "lbdrag" || c == "lbattach" || c == "lbhome"; }
void HookSetWait(long frames) { if (frames >= 1 && frames <= 1000) HS().wait = frames; }
void HookReset() { HS() = HookState(); }

void HookCommand(const std::string &c, const std::vector<std::string> &t, const HookIo &io)   // th_lbcmd
{
	LensBenderObject *o = Live();
	int k = Atoi(t, 1, -1);
	std::string tok = t.empty() ? c : t[0];
	if (!o) { io.log(tok + ": no Lens Bender puzzle open"); return; }
	if (c == "lbhome") {
		HookState &h = HS();
		h.k = k;
		h.left = 13;
		h.waitN = 0;
		io.log("lbhome " + std::to_string(k));
		return;
	}
	POINT a{0, 0}, b{0, 0};
	if (c == "lbattach") {
		if (k < 0 || k > 5 || !HookPoint(*o, k, -1, a)) { io.log("lbattach " + std::to_string(k) + ": no point"); return; }
		io.log("lbattach " + std::to_string(k) + ": right click " + Pt(a));
		Ev(tok, k, a, a, false);
		RClickPush(io, a);
		return;
	}
	if (c == "lbdrag") {
		int to = Atoi(t, 2, -1), steps = Atoi(t, 3, 12), s = PieceSlot(*o, k, nullptr);
		if (steps < 1 || steps > 100) steps = 12;
		if (s < 0 || s > 5 || to < 0 || to > 6 || !HookPoint(*o, s, k, a) || !HookPoint(*o, to, -1, b)) {
			io.log("lbdrag " + std::to_string(k) + " " + std::to_string(to) + ": no point (piece in slot " + std::to_string(s) + ")");
			return;
		}
		io.log("lbdrag " + std::to_string(k) + ": lens " + std::to_string(s) + " -> " + std::to_string(to) + ": " + Pt(a) + " -> " + Pt(b) + " in " +
		       std::to_string(steps) + " steps");
		Ev(tok, k, a, b, true);
		DragPush(io, a, b, steps);
	}
}

bool HookIdle(const HookIo &io)   // th_lbhome (th_idle: while `lbhome` has actions left)
{
	HookState &h = HS();
	if (h.left <= 0) return false;
	if (h.waitN > 0) { h.waitN--; return true; }
	LensBenderObject *o = Live();
	std::string K = std::to_string(h.k);
	if (!o) { io.log("lbhome " + K + ": no Lens Bender puzzle open"); h.left = 0; return false; }
	int n = std::max(0, std::min(o->m_config.objectCount, 64)), at = -1;
	if (h.k < 0 || h.k >= n || h.k >= (int)o->m_pieces.size()) { io.log("lbhome " + K + ": no such piece (" + std::to_string(n) + ")"); h.left = 0; return false; }
	int s = PieceSlot(*o, h.k, &at), f = h.k < Config::kMaxSprites ? o->m_config.sprites[h.k].finalStack : -1;
	if (s == 6) { io.log("lbhome " + K + ": in the middle"); h.left = 0; return false; }
	if (--h.left <= 0) { io.log("lbhome " + K + ": not in the middle after 12 actions; going on"); return false; }
	if (s < 0 || f < 0 || f > 5) { io.log("lbhome " + K + ": slot " + std::to_string(s) + ", final lens " + std::to_string(f) + ": going on"); h.left = 0; return false; }
	POINT a{0, 0}, b{0, 0};
	if (at != 0) {
		const Piece *top = o->m_slots[s].pieces.front();
		int tk = o->PieceIndex(top), tf = tk < Config::kMaxSprites ? o->m_config.sprites[tk].finalStack : -1;
		int to = (tf >= 0 && tf <= 5 && tf != s) ? tf : (s + 3) % 6;   // g_00589624: the opposite lens
		if (!HookPoint(*o, s, tk, a) || !HookPoint(*o, to, -1, b)) { io.log("lbhome " + K + ": covered by " + std::to_string(tk) + ", no point; going on"); h.left = 0; return false; }
		io.log("lbhome " + K + ": covered in lens " + std::to_string(s) + " by piece " + std::to_string(tk) + ": drag " + std::to_string(tk) + " to lens " +
		       std::to_string(to) + " (" + Pt(a) + " -> " + Pt(b) + ")");
		Ev("lbhome.uncover", tk, a, b, true);
		DragPush(io, a, b, 12);
	} else if (s != f) {
		if (!HookPoint(*o, s, h.k, a) || !HookPoint(*o, f, -1, b)) { io.log("lbhome " + K + ": no point in lens " + std::to_string(s) + " / " + std::to_string(f) + "; going on"); h.left = 0; return false; }
		io.log("lbhome " + K + ": lens " + std::to_string(s) + ", final lens " + std::to_string(f) + ": drag " + Pt(a) + " -> " + Pt(b));
		Ev("lbhome.drag", h.k, a, b, true);
		DragPush(io, a, b, 12);
	} else if (Neighbour(*o, h.k)) {
		if (!HookPoint(*o, s, -1, a)) { io.log("lbhome " + K + ": no point of lens " + std::to_string(s) + "; going on"); h.left = 0; return false; }
		io.log("lbhome " + K + ": on top of its final lens " + std::to_string(s) + " with a neighbour in the middle: right click " + Pt(a));
		Ev("lbhome.attach", h.k, a, a, false);
		RClickPush(io, a);
	} else {
		io.log("lbhome " + K + ": in its final lens " + std::to_string(s) + " but no visible neighbour in the middle; going on");
		h.left = 0;
		return false;
	}
	h.waitN = h.wait;
	return true;
}

} // namespace lb
} // namespace pb
