#define DR_FLAC_IMPLEMENTATION
#include "files.h"
#include <jni.h>
using pm::Mixer;
static std::string str (JNIEnv* e, jstring s) { const char* c = e->GetStringUTFChars (s, nullptr); std::string r (c); e->ReleaseStringUTFChars (s, c); return r; }
static Mixer* M (jlong h) { return reinterpret_cast<Mixer*> (h); }
struct Cb { JNIEnv* e; jobject o; jmethodID m; Cb (JNIEnv* en, jobject ob) : e (en), o (ob), m (en->GetMethodID (en->GetObjectClass (ob), "step", "(F)Z")) {} bool operator() (float f) const { return e->CallBooleanMethod (o, m, f) != JNI_FALSE; } };
static jfloatArray arr (JNIEnv* e, const std::vector<float>& v) { jfloatArray a = e->NewFloatArray ((jsize) v.size()); e->SetFloatArrayRegion (a, 0, (jsize) v.size(), v.data()); return a; }
#define F(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_peppe_palcodawmix_Native_##name
F (jlong, create) (JNIEnv*, jclass, jdouble sr, jlong len, jfloat head) { auto* m = new Mixer(); m->start (sr, len, head); return reinterpret_cast<jlong> (m); }
F (void, destroy) (JNIEnv*, jclass, jlong h) { delete M (h); }
F (jint, addTrack) (JNIEnv* e, jclass, jlong h, jstring p, jboolean mono) { return M (h)->addTrack (str (e, p), mono); }
F (jint, addFx) (JNIEnv*, jclass, jlong h) { return M (h)->addFx(); }
F (jboolean, setCommon) (JNIEnv* e, jclass, jlong h, jint f, jstring p) { return M (h)->setCommon (f, str (e, p)); }
F (jboolean, addWet) (JNIEnv* e, jclass, jlong h, jint t, jint f, jstring p, jboolean pre) { return M (h)->addWet (t, f, str (e, p), pre); }
F (void, set) (JNIEnv* e, jclass, jlong h, jstring k, jfloat v) { M (h)->set (str (e, k), v); }
F (void, seek) (JNIEnv*, jclass, jlong h, jlong p) { M (h)->seek (p); }
F (void, loop) (JNIEnv*, jclass, jlong h, jlong a, jlong b) { M (h)->setLoop (a, b); }
F (jlong, position) (JNIEnv*, jclass, jlong h) { return M (h)->position(); }
F (jboolean, finished) (JNIEnv*, jclass, jlong h) { return M (h)->finished(); }
F (void, render) (JNIEnv* e, jclass, jlong h, jfloatArray out, jint n) { jfloat* p = e->GetFloatArrayElements (out, nullptr); M (h)->render (p, n); e->ReleaseFloatArrayElements (out, p, 0); }
F (jfloatArray, meters) (JNIEnv* e, jclass, jlong h) { return arr (e, M (h)->meters()); }
F (jfloatArray, measure) (JNIEnv* e, jclass, jlong h, jint t) { return arr (e, M (h)->measure (t)); }
F (jfloatArray, hum) (JNIEnv* e, jclass, jlong h, jint t) { return arr (e, M (h)->hum (t)); }
struct Ready { std::unique_ptr<pm::Tone> tone; std::unique_ptr<pm::Cab> cab; std::string note; };
F (jlong, makeAmp) (JNIEnv* e, jclass, jstring nam, jstring ir, jboolean full, jdouble rate)
{
    auto* r = new Ready(); const auto n = str (e, nam), c = str (e, ir); std::string err;
    if (! n.empty()) { r->tone = pm::loadTone (n, full, Mixer::maxN, err); if (! r->tone) r->note = "nam:" + err; else r->note = std::string (r->tone->sizes ? "due" : "uno") + (std::fabs (r->tone->rate - rate) > 1 ? ":" + std::to_string ((int) r->tone->rate) : ""); }
    if (! c.empty()) { r->cab = pm::Cab::load (c, rate); if (! r->cab) r->note = "ir"; }
    return reinterpret_cast<jlong> (r);
}
F (jstring, ampNote) (JNIEnv* e, jclass, jlong r) { return e->NewStringUTF (reinterpret_cast<Ready*> (r)->note.c_str()); }
F (void, giveAmp) (JNIEnv* e, jclass, jlong h, jlong r, jstring who, jint at) { std::unique_ptr<Ready> p (reinterpret_cast<Ready*> (r)); if (h != 0) M (h)->giveAmp (str (e, who), at, std::move (p->tone), std::move (p->cab)); }
F (jboolean, unpack) (JNIEnv* e, jclass, jstring in, jstring out, jboolean mono, jfloat head, jint per, jobject cb) { return pm::unpack (str (e, in), str (e, out), mono, head, per, Cb (e, cb)); }
F (void, cuts) (JNIEnv* e, jclass, jlong h, jstring who, jboolean whole, jlongArray sab, jfloatArray g)
{
    std::vector<pm::Seg> v ((size_t) e->GetArrayLength (g)); std::vector<jlong> p (v.size() * 3); std::vector<jfloat> q (v.size());
    if ((size_t) e->GetArrayLength (sab) < p.size()) return;
    e->GetLongArrayRegion (sab, 0, (jsize) p.size(), p.data()); e->GetFloatArrayRegion (g, 0, (jsize) q.size(), q.data());
    for (size_t i = 0; i < v.size(); ++i) v[i] = { p[3 * i], p[3 * i + 1], p[3 * i + 2], q[i] };
    M (h)->setCuts (str (e, who), whole, std::move (v));
}
F (jbyteArray, wave) (JNIEnv* e, jclass, jstring path, jboolean mono, jfloat head, jint per, jlong a, jlong b, jint cols) { const auto v = pm::wave (str (e, path), mono, head, per, a, b, cols); auto o = e->NewByteArray ((jsize) v.size()); e->SetByteArrayRegion (o, 0, (jsize) v.size(), reinterpret_cast<const jbyte*> (v.data())); return o; }
F (jbyteArray, levels) (JNIEnv* e, jclass, jstring path, jboolean mono, jfloat head, jint frame, jobject cb) { const auto v = pm::levels (str (e, path), mono, head, frame, Cb (e, cb)); auto o = e->NewByteArray ((jsize) v.size()); e->SetByteArrayRegion (o, 0, (jsize) v.size(), reinterpret_cast<const jbyte*> (v.data())); return o; }
F (jstring, bounce) (JNIEnv* e, jclass, jlong h, jstring out, jdouble sr, jlong a, jlong b, jint kbps, jboolean norm, jobject cb) { return e->NewStringUTF (pm::bounce (*M (h), str (e, out), sr, a, b, kbps, norm, "", Cb (e, cb)).c_str()); }
