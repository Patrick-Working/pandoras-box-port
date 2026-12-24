// slices_scene.cpp -- milestone M16 (PORT16): the Slices puzzle's object: the transform maths of TU 98 (Xform), the degree sine table
// of TU 99, and the VRML 1.0 reader with its one prepare pass (TU 90 - 95, the parts QvLib's files of the game need: pb/slices.h).
// FLOAT RULE: pb/slices.h. The board's matrices hold only 0, +-1 and translations (quarter turns, flips), so every product here is exact;
// the order of the stores is still the exe's (read at 0x4dc0f0: row 0 adds the unrounded first product, rows 1 and 2 store each step).
#include "pb/slices.h"

#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace pb {
namespace slices {

// ---------------------------------------------------------------- the degree sine table (g_005c3aa8, TU 99 $E 0x4ddd40)
namespace {
struct SinTable {
	float lo, hi, step, scale;
	float t[2048];
	// PORT36 (docs/PORT_M36.md job E): THE EXE'S FORMULA, read in the instructions of $E 0x4ddd40 (lo / hi / step / scale folded to
	// constants 0, 90, 0x3d340000 = 45/1024, 0x41b60b61): entry 0 = fsin of the double 0.0; then x = step (a float load) held IN THE
	// REGISTER, `x += step` there (fadd of the stored float; x87 at 53 bits; every x is a multiple of 45/1024 below 90, exact); each entry =
	// fsin((x * pi) * k), pi = PB_PI_F 0x58ad80 (float), k = 1/180 AS A FLOAT (0x3bb60b61 at 0x58ad94), both products rounded at 53 bits,
	// the sine stored as a float; entry 2047 = fsin((hi * pi) * k). Was (M16): x * pi / 180 (a division by 180): 428 of the 2048 entries
	// one unit off (measured by tests/m16_emu.py --trig against the exe's own initialiser; now 0).
	SinTable()
	{
		const float pi = 3.1415927f;   // PB_PI_F 0x58ad80 (a float in memory)
		const float k = 1.0f / 180;    // 0x3bb60b61 at 0x58ad94
		lo = 0;
		hi = 90;
		step = F(((double)hi - lo) / 2048);
		scale = F(2048 / ((double)hi - lo));
		float *p = t;
		*p++ = F(std::sin(0.0));       // fld qword 0.0; fsin
		double x = step;               // fld dword step: kept in the register
		for (int i = 1; i < 2047; i++) {
			*p++ = F(std::sin((x * (double)pi) * (double)k));
			x += (double)step;
		}
		*p = F(std::sin(((double)hi * (double)pi) * (double)k));
	}
	float Lookup(float x) const   // 0x4dbf90: truncated index, clamped, no interpolation
	{
		int i = (int)(((double)x - lo) * scale);
		if (i < 0) return t[0];
		if (i >= 0x800) return t[2047];
		return t[i];
	}
};
const SinTable &Sin()
{
	static SinTable s;
	return s;
}
const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};   // g_005b1148
} // namespace

float SinD(float deg) { return Sin().Lookup(deg); }
const float *SinDTable() { return &Sin().lo; }   // PORT36: lo, hi, step, scale, t[2048] in g_005c3aa8's layout (tests/m16_test.cpp)

// ---------------------------------------------------------------- Mat4 / Xform (TU 98)
void Mat4::Identity() { std::memcpy(v, kIdentity, sizeof v); }

void Mat4::XformVector(float *out, const float *in) const   // 0x4dc0f0
{
	double p0 = (double)in[0] * v[0];
	out[0] = F(p0);
	out[0] = F(p0 + (double)v[1] * in[1]);           // fadd st, st(1): the first product unrounded
	out[0] = F((double)out[0] + (double)in[2] * v[2]);
	for (int r = 1; r < 3; r++) {
		const float *m = v + 4 * r;
		out[r] = F((double)m[0] * in[0]);
		out[r] = F((double)out[r] + (double)m[1] * in[1]);
		out[r] = F((double)out[r] + (double)in[2] * m[2]);
	}
}

void Mat4::XformPoint(float *out, const float *in) const   // 0x4dc180 (each statement stores)
{
	for (int r = 0; r < 3; r++) {
		const float *m = v + 4 * r;
		out[r] = F((double)in[0] * m[0]);
		out[r] = F((double)out[r] + (double)m[1] * in[1]);
		out[r] = F((double)out[r] + (double)in[2] * m[2]);
		out[r] = F((double)out[r] + m[3]);
	}
}

void Xform::Reset()   // 0x47ba30 (the constructor's store order)
{
	kind = 0;
	singular = false;
	invValid = true;
	ortho = true;
	dirty = true;
}

Xform Xform::Raw16(const float *src)   // 0x4dc260
{
	Xform x;
	x.dirty = false;
	std::memcpy(x.m.v, src, sizeof x.m.v);
	x.invValid = false;
	x.singular = false;
	x.kind = 4;
	x.ortho = true;
	x.Classify();
	return x;
}

void Xform::SetFromArray(const float *src)   // 0x4dc320
{
	std::memcpy(m.v, src, sizeof m.v);
	kind = 4;
	invValid = false;
	singular = false;
	ortho = true;
	Classify();
	dirty = true;
}

void Xform::Assign(const Xform &s)   // 0x4dc370
{
	if (s.kind == 0 || s.kind == 1) {
		Reset();
		return;
	}
	kind = s.kind;
	singular = s.singular;
	invValid = s.invValid;
	ortho = s.ortho;
	m = s.m;
	if (invValid) inv = s.inv;
	dirty = true;
}

void Xform::SetIdentity()   // 0x4dc400
{
	kind = 1;
	m.Identity();
	inv.Identity();
}

void Xform::PostMultiply(const Xform &o)   // 0x4dc450
{
	if (kind != 0 && kind != 1) {
		if (o.kind == 0 || o.kind == 1) return;
		if (kind < o.kind) {
			kind = o.kind;
			if (kind > 3) ortho = false;
		}
		if (!o.ortho) ortho = false;
		float t[4];
		for (int r = 0; r < 16; r += 4) {
			std::memcpy(t, m.v + r, sizeof t);
			for (int k = 0; k < 4; k++) {
				float &d = m.v[r + k];
				d = F((double)t[0] * o.m.v[k]);
				d = F((double)d + (double)t[1] * o.m.v[4 + k]);
				d = F((double)d + (double)t[2] * o.m.v[8 + k]);
				d = F((double)d + (double)t[3] * o.m.v[12 + k]);
			}
		}
		if (o.singular) {
			singular = true;
		} else if (invValid && o.invValid) {
			for (int c = 0; c < 4; c++) {
				for (int k = 0; k < 4; k++) t[k] = inv.v[c + 4 * k];
				const float *q = o.inv.v;
				for (int r = 0; r < 4; r++) {
					float &d = inv.v[c + 4 * r];
					d = F((double)t[0] * q[0]);
					d = F((double)d + (double)t[1] * q[1]);
					d = F((double)d + (double)t[2] * q[2]);
					d = F((double)d + (double)t[3] * q[3]);
					q += 4;
				}
			}
			dirty = true;
			return;
		}
		invValid = false;
		dirty = true;
		return;
	}
	if (o.kind == 0 || o.kind == 1) {
		Reset();
	} else {
		kind = o.kind;
		singular = o.singular;
		invValid = o.invValid;
		ortho = o.ortho;
		m = o.m;
		if (invValid) inv = o.inv;
	}
	dirty = true;
}

void Xform::Translate(const float *v)   // 0x4dc650
{
	if (kind == 0) {
		kind = 1;
		m.Identity();
		inv.Identity();
	}
	if (kind == 1) {
		m.v[3] = v[0];
		m.v[7] = v[1];
		m.v[11] = v[2];
		if (!singular) {
			inv.v[3] = -v[0];
			inv.v[7] = -v[1];
			inv.v[11] = -v[2];
		}
		kind = 3;
		dirty = true;
		return;
	}
	if (kind == 2) {
		m.v[3] = v[0];
		m.v[7] = v[1];
		m.v[11] = v[2];
		if (!singular) {
			float *p = inv.v;
			for (int i = 0; i < 4; i++, p += 4) {
				float t = F((double)p[0] * v[0]);
				t = F((double)t + (double)p[1] * v[1]);
				t = F((double)t + (double)p[2] * v[2]);
				p[3] = -t;
			}
		}
		kind = 3;
		dirty = true;
		return;
	}
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 4; k++) m.v[4 * r + k] = F((double)m.v[4 * r + k] + (double)v[r] * m.v[12 + k]);
	if (!singular) {
		float *p = inv.v;
		for (int i = 0; i < 4; i++, p += 4) {
			float t = F((double)p[0] * v[0]);
			t = F((double)t + (double)p[1] * v[1]);
			t = F((double)t + (double)p[2] * v[2]);
			p[3] = F((double)p[3] - t);
		}
	}
	if (kind < 3) kind = 3;
	dirty = true;
}

namespace {
// the cosine and sine of RotateY / RotateZ: quadrant folding over the 0..90 degree table
void CosSin(float ang, float &c, float &s)
{
	float d = F(std::fmod((double)ang, 360.0));
	float y = d;
	if (d < 0.0f) d = F((double)d + 360.0f);
	if (d <= 90.0f) c = SinD(F(90.0 - d));
	else if (d <= 180.0f) c = -SinD(F((double)d - 90.0));
	else if (d <= 270.0f) c = -SinD(F(270.0 - d));
	else c = SinD(F((double)d - 270.0));
	if (y < 0.0f) y = F((double)y + 360.0f);
	if (y <= 90.0f) s = SinD(y);
	else if (y <= 180.0f) s = SinD(F(180.0 - y));
	else if (y <= 270.0f) s = -SinD(F((double)y - 180.0));
	else s = -SinD(F(360.0 - y));
}
} // namespace

void Xform::RotateY(float ang)   // 0x4dc870
{
	float c, s;
	CosSin(ang, c, s);
	if (kind == 0) {
		kind = 1;
		m.Identity();
		inv.Identity();
	}
	if (kind == 1) {
		m.v[0] = c;
		m.v[8] = -s;
		m.v[2] = s;
		m.v[10] = c;
		if (!singular) {
			inv.v[0] = c;
			inv.v[2] = -s;
			inv.v[8] = s;
			inv.v[10] = c;
		}
		kind = 2;
		dirty = true;
		return;
	}
	for (int k = 0; k < 4; k++) {
		double a = m.v[k], t = m.v[8 + k];
		m.v[8 + k] = F(c * t - s * a);
		m.v[k] = F(s * t + c * a);
	}
	if (!singular)
		for (int r = 0; r < 16; r += 4) {
			double t = inv.v[r], u = inv.v[r + 2];
			inv.v[r] = F(s * u + c * t);
			inv.v[r + 2] = F(c * u - s * t);
		}
	if (kind < 2) kind = 2;
	dirty = true;
}

void Xform::RotateZ(float ang)   // 0x4dcb00
{
	float c, s;
	CosSin(ang, c, s);
	if (kind == 0) {
		kind = 1;
		m.Identity();
		inv.Identity();
	}
	if (kind == 1) {
		m.v[0] = c;
		m.v[1] = -s;
		m.v[4] = s;
		m.v[5] = c;
		if (!singular) {
			inv.v[0] = c;
			inv.v[4] = -s;
			inv.v[1] = s;
			inv.v[5] = c;
		}
		kind = 2;
		dirty = true;
		return;
	}
	for (int k = 0; k < 4; k++) {
		double a = m.v[k], t = m.v[4 + k];
		m.v[4 + k] = F(c * t + s * a);
		m.v[k] = F(c * a - s * t);
	}
	if (!singular)
		for (int r = 0; r < 16; r += 4) {   // PORT: the exe's loop steps p by 3 after its two writes (p += 3 with one p++ inside: 4 per row)
			double t = inv.v[r], u = inv.v[r + 1];
			inv.v[r] = F(c * t - s * u);
			inv.v[r + 1] = F(c * u + s * t);
		}
	if (kind < 2) kind = 2;
	dirty = true;
}

bool Xform::DropTranslation()   // 0x4dd810
{
	switch (kind) {
	case 4:
		m.v[12] = m.v[13] = m.v[14] = 0.0f;
		m.v[15] = 1.0f;
		inv.v[12] = inv.v[13] = inv.v[14] = 0.0f;
		inv.v[15] = 1.0f;
		// fall through
	case 3:
		m.v[3] = m.v[7] = m.v[11] = 0.0f;
		inv.v[3] = inv.v[7] = inv.v[11] = 0.0f;
	}
	if (kind > 2) kind = 2;
	return true;
}

void Xform::Transpose()   // 0x4dd870
{
	if (kind == 0 || kind == 1) return;
	static const int sw[6][2] = {{1, 4}, {2, 8}, {3, 12}, {6, 9}, {7, 13}, {11, 14}};
	for (auto &p : sw) std::swap(m.v[p[0]], m.v[p[1]]);
	if (invValid)
		for (auto &p : sw) std::swap(inv.v[p[0]], inv.v[p[1]]);
	if (kind == 3) {
		kind = 4;
		ortho = false;
		dirty = true;
		return;
	}
	if (kind == 4) Classify();
	dirty = true;
}

void Xform::Classify()   // 0x4dd960 (the comparisons with 0.0f; 1.0 by its bits 0x3f800000)
{
	auto one = [](float f) { uint32_t b; std::memcpy(&b, &f, 4); return b == 0x3f800000u; };
	if (kind == 0) return;
	if (kind > 3) {
		if (m.v[12] != 0.0f || m.v[13] != 0.0f || m.v[14] != 0.0f || !one(m.v[15])) {
			ortho = false;
			return;
		}
		kind = 3;
	}
	if (kind > 2) {
		if (m.v[3] != 0.0f || m.v[7] != 0.0f || m.v[11] != 0.0f) return;
		kind = 2;
	}
	if (kind > 1 && m.v[1] == 0.0f && m.v[2] == 0.0f && m.v[4] == 0.0f && m.v[6] == 0.0f && m.v[8] == 0.0f && m.v[9] == 0.0f && one(m.v[0]) &&
	    one(m.v[5]) && one(m.v[10])) {
		kind = 0;
		singular = false;
		invValid = true;
		ortho = true;
		dirty = true;
	}
}

void Xform::Apply(float *out, const float *in) const
{
	switch (kind) {
	case 0:
	case 1: std::memcpy(out, in, 12); break;
	case 2: m.XformVector(out, in); break;
	default: m.XformPoint(out, in); break;
	}
}

void Xform::ApplyVector(float *out, const float *in) const
{
	if (kind < 0 || kind > 1) m.XformVector(out, in);
	else std::memcpy(out, in, 12);
}

Xform::Xform(Vec3 p, Ori o)   // 0x4c23b0
{
	Xform t;
	if (o.flip) t.RotateZ(180.0f);
	switch (o.rot % 4) {
	case 1: t.RotateY(90.0f); break;
	case 2: t.RotateY(180.0f); break;
	case 3: t.RotateY(270.0f); break;
	}
	float v[3] = {p.x, p.y, p.z};
	t.Translate(v);
	dirty = false;
	Assign(t);
}

// ---------------------------------------------------------------- the VRML reader (QvLib's QzInput / QzDB::read, tu090)
namespace {
struct Input {
	const std::string &s;
	size_t pos = 0;
	explicit Input(const std::string &t) : s(t) {}
	int Get() { return pos < s.size() ? (unsigned char)s[pos++] : -1; }
	void Back() { if (pos) pos--; }
	int Peek() { return pos < s.size() ? (unsigned char)s[pos] : -1; }
	// skipWhiteSpace: spaces, and `#` comments to the end of the line (also right after a number: "1.#INF00" reads 1.)
	void Skip()
	{
		for (;;) {
			int c = Get();
			while (c >= 0 && std::isspace(c)) c = Get();
			if (c < 0) return;
			if (c != '#') { Back(); return; }
			while (c >= 0 && c != '\n') c = Get();
		}
	}
	bool Char(int want)   // readChar: the next non-space character, put back when it is not WANT
	{
		Skip();
		int c = Get();
		if (c == want) return true;
		if (c >= 0) Back();
		return false;
	}
	// readReal: [-+] digits [. digits] [(e|E) [-+] digits], then atof
	bool Real(float &out)
	{
		Skip();
		size_t start = pos;
		std::string b;
		int c = Peek();
		if (c == '-' || c == '+') b += (char)Get();
		bool got = false;
		while (std::isdigit(Peek())) { b += (char)Get(); got = true; }
		if (Peek() == '.') {
			b += (char)Get();
			while (std::isdigit(Peek())) { b += (char)Get(); got = true; }
		}
		if (!got) { pos = start; return false; }
		if (Peek() == 'e' || Peek() == 'E') {
			b += (char)Get();
			if (Peek() == '-' || Peek() == '+') b += (char)Get();
			bool d = false;
			while (std::isdigit(Peek())) { b += (char)Get(); d = true; }
			if (!d) { pos = start; return false; }
		}
		out = F(std::atof(b.c_str()));
		return true;
	}
	// readInteger: [-+] digits or 0x hex (strtol base 0)
	bool Int(int32_t &out)
	{
		Skip();
		size_t start = pos;
		std::string b;
		if (Peek() == '-' || Peek() == '+') b += (char)Get();
		if (!std::isdigit(Peek())) { pos = start; return false; }
		while (std::isalnum(Peek())) b += (char)Get();
		out = (int32_t)std::strtol(b.c_str(), nullptr, 0);
		return true;
	}
	std::string Name()   // an identifier [A-Za-z_][A-Za-z0-9_]*
	{
		Skip();
		std::string b;
		int c = Peek();
		if (c >= 0 && (std::isalpha(c) || c == '_')) {
			while (c >= 0 && (std::isalnum(c) || c == '_')) { b += (char)Get(); c = Peek(); }
		}
		return b;
	}
	std::string Word()   // a whitespace-delimited string (DEF names)
	{
		Skip();
		std::string b;
		while (Peek() >= 0 && !std::isspace(Peek())) b += (char)Get();
		return b;
	}
};

struct Parser {
	Input in;
	std::string err;
	explicit Parser(const std::string &t) : in(t) {}
	bool Fail(const std::string &e) { if (err.empty()) err = e + " at byte " + std::to_string(in.pos); return false; }
	bool Header()   // checkHeader: the first line must begin "#VRML V1.0 ascii" ('\r' dropped)
	{
		std::string l;
		int c;
		while ((c = in.Get()) >= 0 && c != '\n')
			if (c != '\r') l += (char)c;
		return l.compare(0, 16, "#VRML V1.0 ascii") == 0 || Fail("no VRML 1.0 header");
	}
	template <class T, class Fn> bool MField(std::vector<T> &out, Fn one)   // QzMField::readValue: '[' v (',' v)* [','] ']' or one value
	{
		out.clear();
		if (in.Char('[')) {
			if (in.Char(']')) return true;
			for (;;) {
				T v;
				if (!one(v)) return Fail("bad value");
				out.push_back(v);
				if (in.Char(']')) return true;
				if (!in.Char(',')) return Fail("',' or ']' expected");
				if (in.Char(']')) return true;
			}
		}
		T v;
		if (!one(v)) return Fail("bad value");
		out.push_back(v);
		return true;
	}
	bool Vec(Vec3 &v) { return in.Real(v.x) && in.Real(v.y) && in.Real(v.z); }
	// a node's body after `{` up to its `}`: fields of the class, children of the groups
	bool Body(Node &n)
	{
		for (;;) {
			if (in.Char('}')) return true;
			if (in.Peek() < 0) return Fail("EOF inside a node");
			if (n.kind == Node::Group || n.kind == Node::Separator) {
				size_t at = in.pos;
				std::string f = in.Name();
				if (n.kind == Node::Separator && f == "renderCulling") { in.Name(); continue; }
				in.pos = at;
				std::unique_ptr<Node> c;
				if (!ReadNode(c)) return false;
				n.children.push_back(std::move(c));
				continue;
			}
			std::string f = in.Name();
			if (f.empty()) return Fail("field name expected");
			bool ok = true;
			switch (n.kind) {
			case Node::MatrixTransform:
				if (f != "matrix") return Fail("unknown field " + f);
				for (int i = 0; i < 16 && ok; i++) ok = in.Real(n.matrix[i]);
				break;
			case Node::Coordinate3:
				if (f != "point") return Fail("unknown field " + f);
				ok = MField(n.points, [&](Vec3 &v) { return Vec(v); });
				break;
			case Node::Normal: {
				std::vector<Vec3> skip;   // the normals are never used for drawing (SCENE3D.md 6)
				if (f != "vector") return Fail("unknown field " + f);
				ok = MField(skip, [&](Vec3 &v) { return Vec(v); });
				break;
			}
			case Node::NormalBinding:
				if (f != "value") return Fail("unknown field " + f);
				ok = !in.Name().empty();
				break;
			case Node::IndexedFaceSet: {
				std::vector<int32_t> v;
				if (f != "coordIndex" && f != "materialIndex" && f != "normalIndex" && f != "textureCoordIndex") return Fail("unknown field " + f);
				ok = MField(v, [&](int32_t &x) { return in.Int(x); });
				if (f == "coordIndex") n.coordIndex = v;
				break;
			}
			case Node::Light: {   // on intensity color location direction dropOffRate cutOffAngle: read, never used (SCENE3D.md 2.1)
				float x;
				Vec3 v;
				if (f == "on") { int32_t b; ok = in.Int(b) || !in.Name().empty(); }
				else if (f == "intensity" || f == "dropOffRate" || f == "cutOffAngle") ok = in.Real(x);
				else if (f == "color" || f == "location" || f == "direction") ok = Vec(v);
				else return Fail("unknown field " + f);
				break;
			}
			default: return Fail("fields in a group");
			}
			if (!ok) {
				// QzNode::readNode: a field that does not read ends the node: the input is flushed to the matching `}`, the node
				// stays with what was read (SHANGHAI 07's SpotLight "direction 1.#INF00 ...": 1. and then a comment; SCENE3D.md 3.1)
				if (n.kind != Node::Light) return Fail("bad value of " + f);
				int depth = 1, c;
				while (depth > 0 && (c = in.Get()) >= 0) {
					if (c == '#') { while (c >= 0 && c != '\n') c = in.Get(); continue; }
					if (c == '{') depth++;
					if (c == '}') depth--;
				}
				return depth == 0 || Fail("EOF inside a node");
			}
		}
	}
	bool ReadNode(std::unique_ptr<Node> &out)
	{
		std::string w = in.Name();
		std::string def;
		if (w == "DEF") {
			def = in.Word();
			w = in.Name();
		}
		std::unique_ptr<Node> n(new Node);
		n->def = def;
		if (w == "Separator") n->kind = Node::Separator;
		else if (w == "Group") n->kind = Node::Group;
		else if (w == "MatrixTransform") n->kind = Node::MatrixTransform;
		else if (w == "Coordinate3") n->kind = Node::Coordinate3;
		else if (w == "Normal") n->kind = Node::Normal;
		else if (w == "NormalBinding") n->kind = Node::NormalBinding;
		else if (w == "IndexedFaceSet") n->kind = Node::IndexedFaceSet;
		else if (w == "SpotLight" || w == "PointLight" || w == "DirectionalLight") n->kind = Node::Light;
		else return Fail("node class not ported: \"" + w + "\"");
		if (n->kind == Node::Coordinate3) n->points.assign(1, Vec3(0, 0, 0));   // the field's default
		if (!in.Char('{')) return Fail("'{' expected");
		if (!Body(*n)) return false;
		out = std::move(n);
		return true;
	}
};

// ---------------------------------------------------------------- the prepare pass (slot 4 "traverse", tu093)
struct Pass {
	Xform stack[16];   // g_005bea08
	int depth = 0;
	Xform *Top() { return depth < 0 || depth >= 16 ? nullptr : &stack[depth]; }
	static void Lo(Vec3 &a, const Vec3 &b) { if (b.x < a.x) a.x = b.x; if (b.y < a.y) a.y = b.y; if (b.z < a.z) a.z = b.z; }
	static void Hi(Vec3 &a, const Vec3 &b) { if (b.x > a.x) a.x = b.x; if (b.y > a.y) a.y = b.y; if (b.z > a.z) a.z = b.z; }
	void BBox(Vec3 a, Vec3 b, Vec3 &mn, Vec3 &mx)   // TransformBBox 0x4da020: two corners only (wrong under rotation: kept)
	{
		Vec3 ta, tb;
		Top()->Apply(&ta.x, &a.x);
		Top()->Apply(&tb.x, &b.x);
		mn = Vec3(ta.x < tb.x ? ta.x : tb.x, ta.y < tb.y ? ta.y : tb.y, ta.z < tb.z ? ta.z : tb.z);
		mx = Vec3(ta.x > tb.x ? ta.x : tb.x, ta.y > tb.y ? ta.y : tb.y, ta.z > tb.z ? ta.z : tb.z);
	}
	// QzGroup::traverse 0x4d9d30 (the state depth is never 0 here: the wrapping Separator pushed). COORD = the state's Coordinate3
	// element in force (QzState: a Separator's scope ends at its pop; a Group shares its parent's)
	void Group(Node &n, const Node *&coord)
	{
		n.worldMin = Vec3(FLT_MAX, FLT_MAX, FLT_MAX);
		n.worldMax = Vec3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
		for (auto &c : n.children) {
			Traverse(*c, coord);
			if (c->hasBox) {
				n.hasBox = true;
				Lo(n.worldMin, c->worldMin);
				Hi(n.worldMax, c->worldMax);
			}
		}
		if (n.hasBox) {
			n.boxMin = n.worldMin;
			n.boxMax = n.worldMax;
		}
	}
	void Traverse(Node &n, const Node *&coord)
	{
		switch (n.kind) {
		case Node::Group: Group(n, coord); break;
		case Node::Separator: {   // 0x4d9e80: the state and the transform pushed, both popped at the end
			Xform *cur = Top();
			depth++;
			if (Xform *t = Top()) {
				if (cur) { if (cur->kind != 0 && cur->kind != 1) *t = *cur; else t->Reset(); t->dirty = true; }
				else t->Reset();
			}
			const Node *inner = coord;
			Group(n, inner);
			if (depth > 0) depth--;
			else if (depth == 0) stack[0].Reset();
			if (n.hasBox) BBox(n.boxMin, n.boxMax, n.worldMin, n.worldMax);
			break;
		}
		case Node::MatrixTransform: {   // 0x4daca0: current = current * T(file matrix transposed); the 3x3 reset, the translation kept
			Xform t(n.matrix);
			t.Transpose();
			t.ortho = false;
			Top()->PostMultiply(t);
			for (int i = 0; i < 3; i++)
				for (int j = 0; j < 4; j++) n.matrix[i * 4 + j] = i == j ? 1.0f : 0.0f;
			n.matrix[15] = 1.0f;
			Top()->DropTranslation();
			break;
		}
		case Node::Coordinate3: {   // 0x4da220: points baked into the current transform, their box
			coord = &n;
			for (Vec3 &p : n.points) {
				Vec3 o;
				Top()->Apply(&o.x, &p.x);
				p = o;
			}
			if (n.points.empty()) {
				n.boxMin = n.boxMax = Vec3(0, 0, 0);
			} else {
				n.boxMin = Vec3(FLT_MAX, FLT_MAX, FLT_MAX);
				n.boxMax = Vec3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
				for (const Vec3 &q : n.points) {
					Lo(n.boxMin, q);
					Hi(n.boxMax, q);
				}
			}
			break;
		}
		case Node::IndexedFaceSet:   // 0x4dadb0: the box of the coordinates in force (the face normals are never used)
			if (!coord) break;   // (the exe writes "no vertices" to cerr)
			n.boxMin = coord->boxMin;
			n.boxMax = coord->boxMax;
			BBox(n.boxMin, coord->boxMax, n.worldMin, n.worldMax);
			n.hasBox = true;
			break;
		default: break;   // Normal (never rotated: original defect, SCENE3D.md 10.1), NormalBinding, lights: no box
		}
	}
};

Node *Find(Node *n, const std::string &name)   // Partfinding: depth first; a Separator matches its own DEF name
{
	if (!n) return nullptr;
	if (n->kind == Node::Separator && n->def == name) return n;
	if (n->kind == Node::Group || n->kind == Node::Separator)
		for (auto &c : n->children)
			if (Node *r = Find(c.get(), name)) return r;
	return nullptr;
}
Node *FirstTransform(Node *n)   // Gettransform: a MatrixTransform returns itself; groups recurse
{
	if (!n) return nullptr;
	if (n->kind == Node::MatrixTransform) return n;
	if (n->kind == Node::Group || n->kind == Node::Separator)
		for (auto &c : n->children)
			if (Node *r = FirstTransform(c.get())) return r;
	return nullptr;
}
} // namespace

bool Scene::Read(const std::string &text)
{
	root.reset();
	error.clear();
	Parser p(text);
	if (!p.Header()) { error = p.err; return false; }
	std::unique_ptr<Node> top(new Node);   // QzDB::read: every top-level node into an implicit QzGroup
	top->kind = Node::Group;
	for (;;) {
		p.in.Skip();
		if (p.in.Peek() < 0) break;
		std::unique_ptr<Node> n;
		if (!p.ReadNode(n)) { error = p.err; return false; }
		top->children.push_back(std::move(n));
	}
	if (top->children.empty()) { error = "no node"; return false; }
	// SliceScene::Load 0x4cef10: wrapped in Separator { MatrixTransform {} root }, then one traversal with a fresh state
	std::unique_ptr<Node> sep(new Node), xf(new Node);
	sep->kind = Node::Separator;
	xf->kind = Node::MatrixTransform;
	sep->children.push_back(std::move(xf));
	sep->children.push_back(std::move(top));
	Pass pass;
	const Node *coord = nullptr;
	pass.Traverse(*sep, coord);
	root = std::move(sep);
	return true;
}

Node *Scene::FindPart(const std::string &name) const { return Find(root.get(), name); }
Node *Scene::TransformOf(Node *part) { return FirstTransform(part); }

} // namespace slices
} // namespace pb
