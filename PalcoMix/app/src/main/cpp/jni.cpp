#define DR_FLAC_IMPLEMENTATION
#include "files.h"
#include "clean.h"
#include "midi.h"
#include "import.h"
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
    std::vector<pm::Seg> v ((size_t) e->GetArrayLength (g)); std::vector<jlong> p (v.size() * 5); std::vector<jfloat> q (v.size());
    if ((size_t) e->GetArrayLength (sab) < p.size()) return;
    e->GetLongArrayRegion (sab, 0, (jsize) p.size(), p.data()); e->GetFloatArrayRegion (g, 0, (jsize) q.size(), q.data());
    for (size_t i = 0; i < v.size(); ++i) v[i] = { p[5 * i], p[5 * i + 1], p[5 * i + 2], q[i], p[5 * i + 3], p[5 * i + 4] };
    M (h)->setCuts (str (e, who), whole, std::move (v));
}
F (jbyteArray, wave) (JNIEnv* e, jclass, jstring path, jboolean mono, jfloat head, jint per, jlong a, jlong b, jint cols) { const auto v = pm::wave (str (e, path), mono, head, per, a, b, cols); auto o = e->NewByteArray ((jsize) v.size()); e->SetByteArrayRegion (o, 0, (jsize) v.size(), reinterpret_cast<const jbyte*> (v.data())); return o; }
F (jbyteArray, levels) (JNIEnv* e, jclass, jstring path, jboolean mono, jfloat head, jint frame, jobject cb) { const auto v = pm::levels (str (e, path), mono, head, frame, Cb (e, cb)); auto o = e->NewByteArray ((jsize) v.size()); e->SetByteArrayRegion (o, 0, (jsize) v.size(), reinterpret_cast<const jbyte*> (v.data())); return o; }
F (jstring, bounce) (JNIEnv* e, jclass, jlong h, jstring out, jdouble sr, jlong a, jlong b, jint kbps, jboolean norm, jint stem, jobject cb) { M (h)->stem = stem; const auto r = pm::bounce (*M (h), str (e, out), sr, a, b, kbps, norm, "", Cb (e, cb)); M (h)->stem = -1; return e->NewStringUTF (r.c_str()); }

// ---------------------------------------------------------------- audio importato
F (void, extra) (JNIEnv* e, jclass, jlong h, jint t, jint k, jstring p, jboolean mono) { M (h)->setExtra (t, k, std::make_unique<pm::Pcm> (str (e, p), mono)); }
F (jlong, importNew) (JNIEnv* e, jclass, jstring p, jboolean mono, jfloat head, jdouble from, jdouble to) { return reinterpret_cast<jlong> (new pm::Importer (str (e, p), mono, head, from, to)); }
F (jboolean, importPut) (JNIEnv* e, jclass, jlong h, jfloatArray d, jint n) { std::vector<float> v ((size_t) n * 2); e->GetFloatArrayRegion (d, 0, n * 2, v.data()); return reinterpret_cast<pm::Importer*> (h)->put (v.data(), n); }
F (jlong, importEnd) (JNIEnv*, jclass, jlong h, jboolean keep) { std::unique_ptr<pm::Importer> i (reinterpret_cast<pm::Importer*> (h)); return i->finish (keep); }
F (jboolean, toWav) (JNIEnv* e, jclass, jstring in, jboolean mono, jfloat head, jdouble sr, jstring out) { return pm::toWav (str (e, in), mono, head, sr, str (e, out)); }

// ---------------------------------------------------------------- Pulisci
struct Job { pm::clean::Cleaner c; std::shared_ptr<pm::clean::Cleaner::Piece> piece; int64_t at = 0; };
static Job* J (jlong h) { return reinterpret_cast<Job*> (h); }
F (jlong, cleanNew) (JNIEnv* e, jclass, jobjectArray paths, jbooleanArray mono, jfloat head, jdouble sr, jlong len)        // la prima e quella da pulire
{
    auto* j = new Job { { sr, head, len }, nullptr, 0 }; const jsize n = e->GetArrayLength (paths); std::vector<jboolean> m ((size_t) n); e->GetBooleanArrayRegion (mono, 0, n, m.data());
    for (jsize i = 0; i < n; ++i) { auto p = static_cast<jstring> (e->GetObjectArrayElement (paths, i)); pm::clean::Cleaner::Source s; s.path = str (e, p); s.mono = m[(size_t) i]; e->DeleteLocalRef (p); if (i == 0) { j->c.target = s; j->c.channels = s.mono ? 1 : 2; } else j->c.refs.push_back (s); }
    return reinterpret_cast<jlong> (j);
}
F (void, cleanFree) (JNIEnv*, jclass, jlong h) { delete J (h); }
// ascolta le tracce: per ognuna, 1 se contiene anche quella da pulire, e quanto e forte. Vuoto = annullato
F (jfloatArray, cleanGuess) (JNIEnv* e, jclass, jlong h, jobject cb)
{
    const Cb go (e, cb); bool stop = false; int k = 0; J (h)->c.guess ([&] { if (! stop && ! go (std::min (0.95f, (float) k++ / (float) (9 * J (h)->c.refs.size() + 1)))) stop = true; return stop; });
    std::vector<float> v; if (! stop) for (auto& s : J (h)->c.refs) { v.push_back (s.dirty); v.push_back (s.loud); } return arr (e, v);
}
F (void, cleanSet) (JNIEnv* e, jclass, jlong h, jfloatArray a)                                                              // per ogni traccia: togli, sporca, forte
{
    std::vector<float> v ((size_t) e->GetArrayLength (a)); e->GetFloatArrayRegion (a, 0, (jsize) v.size(), v.data()); auto& r = J (h)->c.refs;
    for (size_t i = 0; i < r.size() && 3 * i + 2 < v.size(); ++i) { r[i].use = v[3 * i] > 0.5f; r[i].dirty = v[3 * i + 1] > 0.5f; r[i].loud = v[3 * i + 2]; } J (h)->piece.reset();
}
F (jboolean, cleanTry) (JNIEnv* e, jclass, jlong h, jlong at, jint len, jobject cb) { const Cb go (e, cb); J (h)->at = at; try { J (h)->piece = J (h)->c.analyse (at, len, [&] { return ! go (0); }); } catch (const std::bad_alloc&) { J (h)->piece.reset(); } return J (h)->piece != nullptr; }
F (jboolean, cleanHear) (JNIEnv* e, jclass, jlong h, jfloat amount, jstring out)
{
    if (J (h)->piece == nullptr) return false; std::vector<std::vector<float>> o; pm::clean::Cleaner::render (*J (h)->piece, amount, o); if (o.empty()) return false;
    pm::clean::PcmWriter w (str (e, out), o.size() == 1, J (h)->c.head); const bool ok = w.put (o[0].data(), o.back().data(), (int) o[0].size()); return w.close (ok);
}
F (jstring, cleanAll) (JNIEnv* e, jclass, jlong h, jlong a, jlong b, jfloat amount, jstring out, jint threads, jobject cb) { auto& c = J (h)->c; c.from_ = a; c.to = b; J (h)->piece.reset(); return e->NewStringUTF (c.cleanAll (str (e, out), amount, threads, Cb (e, cb)).c_str()); }
F (void, parts) (JNIEnv* e, jclass, jlong h, jint t, jobjectArray files, jlongArray at, jboolean mono)
{
    std::vector<pm::Source::Part> v; const jsize n = e->GetArrayLength (files); std::vector<jlong> p ((size_t) n); e->GetLongArrayRegion (at, 0, n, p.data());
    for (jsize i = 0; i < n; ++i) { auto s = static_cast<jstring> (e->GetObjectArrayElement (files, i)); auto f = std::make_unique<pm::Pcm> (str (e, s), mono); e->DeleteLocalRef (s); if (f->ok()) { pm::Source::Part q; q.f = std::move (f); q.at = p[(size_t) i]; v.push_back (std::move (q)); } }
    M (h)->setParts (t, std::move (v));
}
F (void, trial) (JNIEnv* e, jclass, jlong h, jint t, jstring file, jlong at, jboolean mono, jboolean on) { const auto p = str (e, file); std::unique_ptr<pm::Pcm> f; if (! p.empty()) { f = std::make_unique<pm::Pcm> (p, mono); if (! f->ok()) f.reset(); } M (h)->setTrial (t, std::move (f), at, on); }

// ---------------------------------------------------------------- strumenti SF2
F (void, setPcm) (JNIEnv* e, jclass, jlong h, jint t, jstring file, jboolean mono) { M (h)->setPcm (t, std::make_unique<pm::Pcm> (str (e, file), mono)); }
// "!errore" oppure una riga per suono: banco, programma, nome
F (jstring, fontList) (JNIEnv* e, jclass, jstring file)
{
    std::string err; auto f = notes::Font::open (str (e, file), err); if (f == nullptr) return e->NewStringUTF (("!" + err).c_str());
    std::string s; for (auto& x : f->sounds) s += std::to_string (x.bank) + "\t" + std::to_string (x.program) + "\t" + x.name + "\n"; return e->NewStringUTF (s.c_str());
}
F (jstring, renderNotes) (JNIEnv* e, jclass, jstring sf2, jfloatArray set, jstring notesFile, jdouble rate, jfloat head, jlong length, jstring out, jobject cb)
{
    float v[8]; e->GetFloatArrayRegion (set, 0, 8, v); notes::Setup k; k.bank = (int) v[0]; k.program = (int) v[1]; k.volume = v[2]; k.attack = v[3]; k.release = v[4]; k.semis = (int) v[5]; k.threshold = (int) v[6]; k.doubleMs = v[7];
    std::string r; try { r = pm::renderNotes (str (e, sf2), k, str (e, notesFile), rate, head, length, str (e, out), Cb (e, cb)); } catch (const std::bad_alloc&) { r = "memoria"; } return e->NewStringUTF (r.c_str());
}
