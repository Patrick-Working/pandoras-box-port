// android_calls.cpp -- ISO2 (android_calls.h, image_fetch.h): the calls into Disc.java. Any thread may come here: SDL joins it to the Java machine.
#ifdef __ANDROID__
#include "android_calls.h"
#include "image_fetch.h"

#include <SDL3/SDL.h>
#include <jni.h>

#include <vector>

namespace pbapp {
namespace {

// the class, found once through the activity (a thread of our own would only see Android's classes with FindClass)
struct Java {
	JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
	jobject activity = (jobject)SDL_GetAndroidActivity();
	jclass disc = nullptr;
	bool ok = false;
	explicit Java(const char *name = "org.pbport.game.Disc")
	{
		if (!e || !activity || e->PushLocalFrame(32) != 0) return;
		ok = true;
		jclass c = e->GetObjectClass(activity);
		jmethodID m = e->GetMethodID(c, "getClassLoader", "()Ljava/lang/ClassLoader;");
		// (GetObjectClass gives the activity's class; its method getClassLoader is Context's: the loader of the app)
		jobject loader = m ? e->CallObjectMethod(activity, m) : nullptr;
		if (Failed() || !loader) return;
		jmethodID load = e->GetMethodID(e->GetObjectClass(loader), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
		disc = (jclass)e->CallObjectMethod(loader, load, e->NewStringUTF(name));
		if (Failed()) disc = nullptr;
	}
	~Java()
	{
		if (activity && e && !ok) e->DeleteLocalRef(activity);
		if (ok) { e->PopLocalFrame(nullptr); e->DeleteLocalRef(activity); }
	}
	bool Failed()
	{
		if (!e->ExceptionCheck()) return false;
		e->ExceptionClear();
		return true;
	}
	std::string Text(jobject s)
	{
		if (Failed() || !s) return "";
		const char *p = e->GetStringUTFChars((jstring)s, nullptr);
		std::string t = p ? p : "";
		if (p) e->ReleaseStringUTFChars((jstring)s, p);
		return t;
	}
};

bool Ask(const char *what, const std::string &uri)
{
	Java j;
	if (!j.disc) return false;
	jmethodID m = j.e->GetStaticMethodID(j.disc, what, "(Landroid/content/Context;Ljava/lang/String;)Z");
	if (j.Failed() || !m) return false;
	const bool r = j.e->CallStaticBooleanMethod(j.disc, m, j.activity, j.e->NewStringUTF(uri.c_str()));
	return !j.Failed() && r;
}

} // namespace

namespace android {
std::string Name(const std::string &uri)
{
	Java j;
	if (!j.disc) return "";
	jmethodID m = j.e->GetStaticMethodID(j.disc, "name", "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;");
	if (j.Failed() || !m) return "";
	return j.Text(j.e->CallStaticObjectMethod(j.disc, m, j.activity, j.e->NewStringUTF(uri.c_str())));
}
bool CanDelete(const std::string &uri) { return Ask("canDelete", uri); }
bool Delete(const std::string &uri) { return Ask("delete", uri); }
bool HdStart(const std::string &data, const std::string &out, const std::vector<int> &first, bool gui, bool again)
{
	Java j("org.pbport.game.GameActivity");
	if (!j.disc) return false;
	jmethodID m = j.e->GetStaticMethodID(j.disc, "hdStart", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;[IZZ)Z");
	if (j.Failed() || !m) return false;
	jintArray a = j.e->NewIntArray((jsize)first.size());
	if (!a) { j.Failed(); return false; }
	std::vector<jint> v(first.begin(), first.end());
	j.e->SetIntArrayRegion(a, 0, (jsize)v.size(), v.data());
	const bool r = j.e->CallStaticBooleanMethod(j.disc, m, j.activity, j.e->NewStringUTF(data.c_str()), j.e->NewStringUTF(out.c_str()), a, (jboolean)gui, (jboolean)again);
	return !j.Failed() && r;
}
void HdLook(const std::string &data, const std::string &out)
{
	Java j("org.pbport.game.HdService");
	jmethodID m = j.disc ? j.e->GetStaticMethodID(j.disc, "look", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V") : nullptr;
	if (j.Failed() || !m) return;
	j.e->CallStaticVoidMethod(j.disc, m, j.activity, j.e->NewStringUTF(data.c_str()), j.e->NewStringUTF(out.c_str()));
	j.Failed();
}
void HdStop()
{
	Java j("org.pbport.game.HdService");
	jmethodID m = j.disc ? j.e->GetStaticMethodID(j.disc, "end", "(Landroid/content/Context;)V") : nullptr;
	if (j.Failed() || !m) return;
	j.e->CallStaticVoidMethod(j.disc, m, j.activity);
	j.Failed();
}
} // namespace android

bool CanFetch() { return true; }

Http HttpGet(const std::string &url, uint64_t from, const std::string &same, const HttpCalls &c, std::string *why)
{
	auto broken = [&](const std::string &t) { if (why) *why = t.empty() ? "the connection was lost" : t; return Http::Broken; };
	Java j;
	if (!j.disc) return broken("this app cannot reach Android's network functions");
	JNIEnv *e = j.e;
	jmethodID open = e->GetStaticMethodID(j.disc, "open", "(Ljava/lang/String;JLjava/lang/String;)Lorg/pbport/game/Disc;");
	jmethodID ready = open ? e->GetMethodID(j.disc, "ready", "(I)I") : nullptr, head = ready ? e->GetMethodID(j.disc, "head", "(Ljava/lang/String;)Ljava/lang/String;") : nullptr;
	jmethodID read = head ? e->GetMethodID(j.disc, "read", "([BI)I") : nullptr, reason = read ? e->GetMethodID(j.disc, "why", "()Ljava/lang/String;") : nullptr;
	jmethodID close = reason ? e->GetMethodID(j.disc, "close", "()V") : nullptr;
	if (j.Failed() || !close) return broken("");
	jobject d = e->CallStaticObjectMethod(j.disc, open, e->NewStringUTF(url.c_str()), (jlong)from, e->NewStringUTF(same.c_str()));
	if (j.Failed() || !d) return broken("");
	// Disc.java reads on a thread of its own; here nothing waits longer than 50 ms, so that Cancel works whatever the server does
	auto done = [&](Http r) {
		std::string t;
		if (r == Http::Broken) t = j.Text(e->CallObjectMethod(d, reason));
		e->CallVoidMethod(d, close);
		j.Failed();
		return r == Http::Broken ? broken(t) : r;
	};
	int state = 0;
	while (!(state = e->CallIntMethod(d, ready, 50))) {
		if (j.Failed()) return done(Http::Broken);
		if (c.stop()) return done(Http::Stopped);
	}
	if (j.Failed() || state < 0) return done(Http::Broken);
	HttpHead h;
	auto line = [&](const char *n) {
		jstring k = e->NewStringUTF(n);
		jobject v = e->CallObjectMethod(d, head, k);
		std::string t = j.Text(v);
		e->DeleteLocalRef(k);
		if (v) e->DeleteLocalRef(v);
		return t;
	};
	h.status = SDL_atoi(line("status").c_str());
	const std::string length = line("Content-Length");
	if (!length.empty()) h.length = SDL_strtoll(length.c_str(), nullptr, 10);
	h.type = line("Content-Type");
	h.tag = line("ETag");
	h.date = line("Last-Modified");
	h.range = line("Content-Range");
	if (!c.head(h)) return done(Http::Whole);
	std::vector<uint8_t> buffer(64 << 10);
	jbyteArray bytes = e->NewByteArray((jsize)buffer.size());
	if (!bytes) { j.Failed(); return done(Http::Broken); }
	for (;;) {
		const int k = e->CallIntMethod(d, read, bytes, 50);     // 0: nothing yet, -1: the end, -2: broken
		if (j.Failed() || k == -2) return done(Http::Broken);
		if (c.stop()) return done(Http::Stopped);
		if (k == -1) return done(Http::Whole);
		if (k <= 0) continue;
		e->GetByteArrayRegion(bytes, 0, k, (jbyte *)buffer.data());
		if (!c.take(buffer.data(), (size_t)k)) return done(Http::Whole);
	}
}

} // namespace pbapp
#endif
