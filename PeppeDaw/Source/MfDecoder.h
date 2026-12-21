#pragma once
// Windows: legge M4A / AAC / ALAC con Media Foundation (gia dentro Windows) e scrive i campioni
// float interlacciati tramite 'sink'. Le DLL si caricano al momento: se mancano (es. Windows N)
// PalcoDaw parte lo stesso e l'importazione dice che il formato non si apre.
#if defined(_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <functional>
#include <vector>

namespace MfDecoder
{
    template <typename T> struct Ptr
    {
        T* p = nullptr;
        ~Ptr() { if (p != nullptr) p->Release(); }
        T* operator->() const { return p; }
        T** out() { return &p; }
    };

    // GUID scritti qui per non dover collegare altre librerie
    static const GUID kMajorType  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
    static const GUID kSubtype    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
    static const GUID kAudio      = { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
    static const GUID kFloat      = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
    static const GUID kChannels   = { 0x37e48bf5, 0x645e, 0x4c5b, { 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a } };
    static const GUID kRate       = { 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba } };

    // start(frequenza, canali) una volta, poi sink(campioni, numero di frame) a blocchi
    inline bool decode (const wchar_t* path, std::function<bool (double, int)> start,
                        std::function<bool (const float*, int)> sink)
    {
        const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        struct CoGuard { bool on; ~CoGuard() { if (on) CoUninitialize(); } } coGuard { SUCCEEDED (co) };

        HMODULE plat = LoadLibraryW (L"mfplat.dll"), rw = LoadLibraryW (L"mfreadwrite.dll");
        struct LibGuard { HMODULE a, b; ~LibGuard() { if (b) FreeLibrary (b); if (a) FreeLibrary (a); } } libs { plat, rw };
        if (plat == nullptr || rw == nullptr) return false;

        using StartupFn  = HRESULT (WINAPI*) (ULONG, DWORD);
        using ShutdownFn = HRESULT (WINAPI*) ();
        using TypeFn     = HRESULT (WINAPI*) (IMFMediaType**);
        using ReaderFn   = HRESULT (WINAPI*) (LPCWSTR, IMFAttributes*, IMFSourceReader**);
        auto startup  = (StartupFn)  (void*) GetProcAddress (plat, "MFStartup");
        auto shutdown = (ShutdownFn) (void*) GetProcAddress (plat, "MFShutdown");
        auto newType  = (TypeFn)     (void*) GetProcAddress (plat, "MFCreateMediaType");
        auto open     = (ReaderFn)   (void*) GetProcAddress (rw, "MFCreateSourceReaderFromURL");
        if (startup == nullptr || shutdown == nullptr || newType == nullptr || open == nullptr) return false;
        if (FAILED (startup (MF_VERSION, 1 /* senza rete */))) return false;
        struct MfGuard { ShutdownFn f; ~MfGuard() { f(); } } mf { shutdown };

        Ptr<IMFSourceReader> reader;
        if (FAILED (open (path, nullptr, reader.out()))) return false;
        const DWORD allStreams = 0xFFFFFFFE, firstAudio = 0xFFFFFFFD;
        reader->SetStreamSelection (allStreams, FALSE);
        if (FAILED (reader->SetStreamSelection (firstAudio, TRUE))) return false;

        Ptr<IMFMediaType> want;
        if (FAILED (newType (want.out()))) return false;
        want->SetGUID (kMajorType, kAudio);
        want->SetGUID (kSubtype, kFloat);
        if (FAILED (reader->SetCurrentMediaType (firstAudio, nullptr, want.p))) return false;

        UINT32 chans = 0, rate = 0;
        {
            Ptr<IMFMediaType> got;
            if (FAILED (reader->GetCurrentMediaType (firstAudio, got.out()))) return false;
            got->GetUINT32 (kChannels, &chans);
            got->GetUINT32 (kRate, &rate);
        }
        if (chans < 1 || rate < 1 || ! start ((double) rate, (int) chans)) return false;

        bool any = false;
        for (;;)
        {
            DWORD flags = 0;
            Ptr<IMFSample> sample;
            if (FAILED (reader->ReadSample (firstAudio, 0, nullptr, &flags, nullptr, sample.out()))) return false;
            if ((flags & 0x1) != 0) return false;                  // errore
            if (sample.p != nullptr)
            {
                Ptr<IMFMediaBuffer> buf;
                if (FAILED (sample->ConvertToContiguousBuffer (buf.out()))) return false;
                BYTE* data = nullptr;
                DWORD len = 0;
                if (FAILED (buf->Lock (&data, nullptr, &len))) return false;
                const int frames = (int) (len / (sizeof (float) * chans));
                const bool ok = frames == 0 || sink ((const float*) data, frames);
                buf->Unlock();
                if (! ok) return false;
                any = any || frames > 0;
            }
            if ((flags & 0x2) != 0) break;                         // fine del file
        }
        return any;
    }
}
#endif
