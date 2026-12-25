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
F (jboolean, unpack) (JNIEnv* e, jclass, jstring in, jstring out, jboolean mono, jfloat head, jint per, jobject cb) { return pm::unpack (str (e, in), str (e, out), mono, head, per, Cb (e, cb)); }
F (jstring, bounce) (JNIEnv* e, jclass, jlong h, jstring out, jdouble sr, jlong a, jlong b, jint kbps, jboolean norm, jobject cb) { return e->NewStringUTF (pm::bounce (*M (h), str (e, out), sr, a, b, kbps, norm, "", Cb (e, cb)).c_str()); }
