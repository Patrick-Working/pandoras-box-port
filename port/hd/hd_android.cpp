// hd_android.cpp -- HDP1 (docs/PORT_HDPHONE.md): the engine behind HdService.java, a library and a process of its own (libpb_hd.so, ":hd"): when it fails or
// Android takes its memory away, the game goes on.
#ifdef __ANDROID__
#include "hd_maker.h"
#include "pb/game_files.h"
#include "pb/os_files.h"

#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>

#include <mutex>

using namespace pb;
using namespace pb::hd;

namespace {
Stop g_stop;
std::mutex g_lock;
MakeProgress g_now;
std::string g_why, g_model;
void Say(const std::string &s) { __android_log_print(ANDROID_LOG_INFO, "pbhd", "%s", s.c_str()); }

std::string Text(JNIEnv *e, jstring s)
{
	const char *p = s ? e->GetStringUTFChars(s, nullptr) : nullptr;
	std::string t = p ? p : "";
	if (p) e->ReleaseStringUTFChars(s, p);
	return t;
}
} // namespace

extern "C" {
// works until it is done or stopped. DATA: the player's own game files; OUT: where hdui and hdpics lie. -> 0 done, 1 stopped, 2 no room, 3 failed
// LOOK: nothing is made, only counted; + 4 when that is about the interface
JNIEXPORT jint JNICALL Java_org_pbport_game_HdService_run(JNIEnv *e, jclass, jobject assets, jstring data, jstring out, jintArray first, jobjectArray only, jstring dump, jboolean gui, jboolean look, jint tileSlow, jint tileFast, jint way)
{
	AAssetManager *m = AAssetManager_fromJava(e, assets);
	MakeOptions o;
	NcnnOptions n;
	o.out = Text(e, out);
	o.dump = Text(e, dump);
	o.gui = gui != 0;
	n.tileSlow = tileSlow;
	n.tileFast = tileFast;
	n.gpu = way == 0;
	for (jsize i = 0; first && i < e->GetArrayLength(first); i++) { jint q; e->GetIntArrayRegion(first, i, 1, &q); o.first.push_back(q); }
	for (jsize i = 0; only && i < e->GetArrayLength(only); i++) o.only.push_back(Text(e, (jstring)e->GetObjectArrayElement(only, i)));
	auto load = [m](const std::string &name, std::vector<uint8_t> &v) {
		AAsset *a = AAssetManager_open(m, ("models/" + name).c_str(), AASSET_MODE_STREAMING);
		if (!a) return false;
		v.resize((size_t)AAsset_getLength64(a));
		size_t at = 0;
		for (int k; at < v.size() && (k = AAsset_read(a, v.data() + at, v.size() - at)) > 0;) at += (size_t)k;
		AAsset_close(a);
		return at == v.size() && at > 0;
	};
	std::string why;
	MakeEnd end = MakeEnd::Failed;
	try {
		std::error_code ec;
		std::filesystem::create_directories(o.out, ec);
		if (!o.dump.empty()) std::filesystem::create_directories(o.dump, ec);
		const std::unique_ptr<Model> model = look ? nullptr : NewNcnnModel(load, n, why);
		GameFiles g;
		const std::string from = Text(e, data);
		if (!model && !look) {}
		else if (g.Init(RootConfig{o.out, from}) != GameFiles::Status::Ok) why = "the game's files are not there";
		else if (look) {
			MakeProgress p;
			bool part = true;
			end = LookAt(g, o.out, part, p, why);
			std::lock_guard<std::mutex> q(g_lock);
			g_now = p;
			g_why.clear();
			Say("looked: " + std::to_string(p.done) + " of " + std::to_string(p.all) + (part ? ", interface" : ""));
			if (end != MakeEnd::Failed) return (jint)end + (part ? 4 : 0);
		} else {
			Maker k(g, *model, o);
			k.log = Say;
			if (k.Plan(why)) {
				{ std::lock_guard<std::mutex> q(g_lock); g_now = k.Now(); }
				int last = -1;
				end = k.Run(g_stop, [&](const MakeProgress &p) {
					{ std::lock_guard<std::mutex> q(g_lock); g_now = p; g_model = model->What(); }
					if (p.done != last) { last = p.done; char s[160]; std::snprintf(s, sizeof s, "%.1f %% %d of %d %s, about %.0f s", p.share * 100, p.done, p.all, p.name.c_str(), p.left); Say(s); }
				}, why);
			}
		}
	} catch (const std::exception &x) { why = x.what(); }
	Say("end " + std::to_string((int)end) + " " + why + "; " + g_model);
	std::lock_guard<std::mutex> q(g_lock);
	g_why = why;
	return (jint)end;
}
JNIEXPORT void JNICALL Java_org_pbport_game_HdService_stop(JNIEnv *, jclass) { g_stop.now = true; }
JNIEXPORT void JNICALL Java_org_pbport_game_HdService_pause(JNIEnv *, jclass, jboolean on) { g_stop.pause = on != 0; }
JNIEXPORT void JNICALL Java_org_pbport_game_HdService_ease(JNIEnv *, jclass, jdouble warm) { g_stop.warm = warm; }
JNIEXPORT void JNICALL Java_org_pbport_game_HdService_thrift(JNIEnv *, jclass, jdouble cores) { g_stop.thrift = cores; }
JNIEXPORT jdouble JNICALL Java_org_pbport_game_HdService_cores(JNIEnv *, jclass) { return CoreSeconds(); }
// share, seconds left, pictures done, pictures in all
JNIEXPORT jdoubleArray JNICALL Java_org_pbport_game_HdService_now(JNIEnv *e, jclass)
{
	double v[4];
	{ std::lock_guard<std::mutex> q(g_lock); v[0] = g_now.share; v[1] = g_now.left; v[2] = g_now.done; v[3] = g_now.all; }
	jdoubleArray a = e->NewDoubleArray(4);
	if (a) e->SetDoubleArrayRegion(a, 0, 4, v);
	return a;
}
JNIEXPORT jstring JNICALL Java_org_pbport_game_HdService_why(JNIEnv *e, jclass) { std::lock_guard<std::mutex> q(g_lock); return e->NewStringUTF(g_why.c_str()); }
}
#endif
