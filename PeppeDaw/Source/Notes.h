#pragma once
// Note MIDI: trasponi, gate sulla velocity, doppi colpi e lettore SF2. C++ puro, in comune con l'app Android
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#if defined (_MSC_VER)
 #pragma warning (push, 0)
#elif defined (__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wunused-function"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wold-style-cast"
#endif
#define TSF_STATIC
#define TSF_IMPLEMENTATION
#include "../ThirdParty/tsf/tsf.h"
#if defined (_MSC_VER)
 #pragma warning (pop)
#elif defined (__GNUC__)
 #pragma GCC diagnostic pop
#endif

namespace notes
{
struct Ev { int64_t at = 0; uint8_t s = 0, a = 0, b = 0; };                 // posizione in campioni e i tre byte del messaggio

// trasponi e gate. Le note che stanno gia suonando si chiudono sempre con l'altezza con cui erano partite
struct Filter
{
    int semis = 0, threshold = 1; float doubleMs = 0;
    enum Fate { pass, soft, twice };
    Fate fate = pass;                                                       // com'e finita l'ultima nota
    Filter() { reset(); }
    void reset() { for (auto& c : held) c.fill (-1); for (auto& c : last) c.fill (-1000000000); }
    // true = il messaggio va avanti (con le modifiche)
    bool run (Ev& e, double rate)
    {
        const int kind = e.s & 0xf0, ch = e.s & 15, key = e.a & 127; auto& h = held[(size_t) ch][(size_t) key];
        if (kind == 0x90 && e.b > 0)
        {
            fate = pass;
            if (e.b < threshold) { fate = soft; return false; }
            auto& l = last[(size_t) ch][(size_t) key];
            if (doubleMs > 0 && e.at - l < (int64_t) (doubleMs * 0.001 * rate) && e.at >= l) { fate = twice; return false; }
            l = e.at;
            const int to = key + semis; if (to < 0 || to > 127) return false;
            h = (int16_t) to; e.a = (uint8_t) to; return true;
        }
        if (kind == 0x80 || kind == 0x90) { if (h < 0) return false; e.a = (uint8_t) h; h = -1; return true; }
        if (kind == 0xa0) { if (h < 0) return false; e.a = (uint8_t) h; return true; }
        if (kind == 0xb0 && (e.a == 120 || e.a == 123)) held[(size_t) ch].fill (-1);
        return true;
    }
private:
    std::array<std::array<int16_t, 128>, 16> held; std::array<std::array<int64_t, 128>, 16> last;
};

// un file .sf2 aperto: i campioni si caricano una volta sola anche se lo usano piu tracce
class Font
{
public:
    struct Sound { int index, bank, program; std::string name; };
    std::vector<Sound> sounds; std::string path;
    ~Font() { const std::lock_guard<std::mutex> g (lock()); tsf_close (f); }
    static std::shared_ptr<Font> open (const std::string& path, std::string& err, FILE* file = nullptr)
    {
        static std::mutex m; static std::map<std::string, std::weak_ptr<Font>> all;
        const std::lock_guard<std::mutex> g (m);
        if (auto p = all[path].lock()) { if (file != nullptr) std::fclose (file); return p; }
        FILE* in = file != nullptr ? file : std::fopen (path.c_str(), "rb");
        if (in == nullptr) { err = "manca"; return {}; }
        // i file SF3 hanno la stessa struttura ma i campioni compressi
        char head[512] = {}; const size_t n = std::fread (head, 1, sizeof (head), in); std::rewind (in);
        if (n < 12 || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "sfbk", 4) != 0) { std::fclose (in); err = "rovinato"; return {}; }
        for (size_t i = 12; i + 10 < n; ++i) if (std::memcmp (head + i, "ifil", 4) == 0) { if (head[i + 8] == 3) { std::fclose (in); err = "sf3"; return {}; } break; }
        tsf_stream st { in, (int (*) (void*, void*, unsigned int)) &tsf_stream_stdio_read, (int (*) (void*, unsigned int)) &tsf_stream_stdio_skip };
        tsf* t = tsf_load (&st); std::fclose (in);
        if (t == nullptr || t->presetNum <= 0) { if (t != nullptr) tsf_close (t); err = "rovinato"; return {}; }
        auto p = std::shared_ptr<Font> (new Font (t)); p->path = path;
        for (int i = 0; i < t->presetNum; ++i) { std::string s (t->presets[i].presetName, strnlen (t->presets[i].presetName, 20)); while (! s.empty() && (unsigned char) s.back() <= ' ') s.pop_back(); for (auto& c : s) if ((unsigned char) c < 32 || (unsigned char) c > 126) c = ' '; p->sounds.push_back ({ i, t->presets[i].bank, t->presets[i].preset, s }); }
        std::stable_sort (p->sounds.begin(), p->sounds.end(), [] (auto& a, auto& b) { return a.bank != b.bank ? a.bank < b.bank : a.program < b.program; });
        all[path] = p; return p;
    }
    int find (int bank, int program) const { for (auto& s : sounds) if (s.bank == bank && s.program == program) return s.index; return sounds.empty() ? -1 : sounds[0].index; }
private:
    friend class Synth;
    explicit Font (tsf* t) : f (t) {}
    static std::mutex& lock() { static std::mutex m; return m; }
    tsf* f;
};

class Synth
{
public:
    // da un filo qualsiasi, mai da quello audio
    Synth (std::shared_ptr<Font> fo, int bank, int program, double rate, int voices = 128) : font (std::move (fo))
    {
        { const std::lock_guard<std::mutex> g (Font::lock()); t = tsf_copy (font->f); }
        tsf_set_output (t, TSF_STEREO_INTERLEAVED, (int) rate, 0); tsf_set_max_voices (t, voices);
        const int k = font->find (bank, program);
        for (int c = 0; c < 16; ++c) tsf_channel_set_presetindex (t, c, k);
        buf.resize (2 * block);
    }
    ~Synth() { const std::lock_guard<std::mutex> g (Font::lock()); tsf_close (t); }
    Synth (const Synth&) = delete;
    void shape (float attackMs, float releasePercent) { t->attackAdd = attackMs * 0.001f; t->releaseMul = releasePercent * 0.01f; }
    void event (int s, int a, int b)
    {
        const int kind = s & 0xf0, ch = s & 15;
        if (kind == 0x90 && b > 0) tsf_channel_note_on (t, ch, a, ((float) b + 0.01f) / 127.0f);
        else if (kind == 0x80 || kind == 0x90) tsf_channel_note_off (t, ch, a);
        else if (kind == 0xe0) tsf_channel_set_pitchwheel (t, ch, a | (b << 7));
        else if (kind == 0xb0 && a != 0 && a != 32) { if (a == 121) tsf_channel_set_sustain (t, ch, 0); tsf_channel_midi_control (t, ch, a, b); }     // un suono per traccia: niente cambi di banco
    }
    void quiet() { for (int c = 0; c < 16; ++c) { tsf_channel_set_sustain (t, c, 0); tsf_channel_sounds_off_all (t, c); } }
    void render (float* l, float* r, int n, float gain)                    // sostituisce
    {
        while (n > 0)
        {
            const int k = std::min (n, block); tsf_render_float (t, buf.data(), k, 0);
            for (int i = 0; i < k; ++i) { l[i] = buf[(size_t) (2 * i)] * gain; r[i] = buf[(size_t) (2 * i + 1)] * gain; }
            l += k; r += k; n -= k;
        }
    }
    int voices() const { return tsf_active_voice_count (t); }
    std::shared_ptr<Font> font;
private:
    static constexpr int block = 64;
    tsf* t; std::vector<float> buf;
};

// quello che serve per far suonare una traccia: lo usa l'app, che riceve le note e il file SF2
struct Setup { int bank = 0, program = 0; float volume = 0, attack = 0, release = 100; int semis = 0, threshold = 1; float doubleMs = 0; };
}
