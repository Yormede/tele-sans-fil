// Son du PC : capture en boucle de la sortie par défaut, sans la changer. Blocs de 5 ms datés à la capture.
#pragma once
#include "com.hpp"
#include "../commun/lecteur.hpp"
#include "../commun/niveau.hpp"
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <functional>
#include <thread>
#include <vector>
#pragma comment(lib, "ole32")

class SoundCapture {
public:
    using Out = std::function<void(const tvson::Block&)>;
    ~SoundCapture() { stop(); }
    void start(Out o) { stop(); out_ = std::move(o); run_ = true; th_ = std::thread([this] { loop(); }); }
    void stop() { run_ = false; if (th_.joinable()) th_.join(); }
    bool capturing() const { return ok_; }
    tvson::Leveler level;

private:
    void loop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        nextUs_ = nowUs() - 5000;
        while (run_) { try { session(); } catch (const std::exception&) {} ok_ = false; for (int i = 0; i < 20 && run_; ++i) { Sleep(10); silenceTo(nowUs() - 25000); } }   // sortie débranchée ou changée : silence puis reprise
        CoUninitialize();
    }
    static std::wstring defaultId(IMMDeviceEnumerator* en) { ComPtr<IMMDevice> d; wchar_t* id = nullptr; std::wstring s; if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) { s = id; CoTaskMemFree(id); } return s; }
    void session() {
        ComPtr<IMMDeviceEnumerator> en; hr(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)), "audio"); ComPtr<IMMDevice> d; hr(en->GetDefaultAudioEndpoint(eRender, eConsole, &d), "sortie audio"); const std::wstring id = defaultId(en.Get());
        ComPtr<IAudioClient> c; hr(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &c), "audio");
        WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
        hr(c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 1000000, 0, &f, nullptr), "capture du son");
        ComPtr<IAudioCaptureClient> cap; hr(c->GetService(IID_PPV_ARGS(&cap)), "capture du son"); hr(c->Start(), "capture du son"); ok_ = true; int64_t check = nowUs();
        while (run_) {
            UINT32 n = 0; hr(cap->GetNextPacketSize(&n), "capture du son");
            if (!n) { silenceTo(nowUs() - 25000); if (nowUs() - check > 1000000) { check = nowUs(); if (defaultId(en.Get()) != id) return; } Sleep(2); continue; }
            BYTE* p; DWORD fl; UINT64 pos, q; hr(cap->GetBuffer(&p, &n, &fl, &pos, &q), "capture du son");
            const int64_t at = (fl & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) ? nowUs() - int64_t(n) * 1000000 / 48000 : int64_t(q / 10);
            add(fl & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : reinterpret_cast<int16_t*>(p), int(n), at); cap->ReleaseBuffer(n);
        }
    }
    int64_t head() const { return nextUs_ + int64_t(fill_) * 1000000 / 48000; }   // heure du prochain échantillon attendu
    void silenceTo(int64_t us) { if (us - head() > 3000000) nextUs_ += us - head(); while (head() + 5000 <= us) add0(tvson::kBlock); }
    void add0(int n) { while (n-- > 0) push(0, 0, false); }
    void add(const int16_t* p, int n, int64_t at) {
        const int64_t d = at - head();
        if (d > 15000) add0(int(d * 48 / 1000));                                     // trou réel : silence
        else if (d < -15000) { const int k = int(std::min<int64_t>(n, -d * 48 / 1000)); if (p) p += 2 * k; n -= k; }   // recouvre du silence déjà envoyé
        else nextUs_ += d / 64;                                                      // dérive lente entre la carte son et l'horloge
        for (int i = 0; i < n; ++i) p ? push(p[2 * i], p[2 * i + 1], true) : push(0, 0, false);
    }
    void push(int16_t l, int16_t r, bool real) {
        b_.pcm[2 * fill_] = l; b_.pcm[2 * fill_ + 1] = r; loud_ |= real && (l || r);
        if (++fill_ < tvson::kBlock) return;
        b_.index = index_++; b_.captureUs = nextUs_; level.process(b_.pcm, tvson::kBlock); b_.silence = !loud_; out_(b_); fill_ = 0; loud_ = false; nextUs_ += tvson::kBlockUs;
    }
    Out out_; std::thread th_; std::atomic<bool> run_{false}, ok_{false}; tvson::Block b_; int fill_ = 0; bool loud_ = false; uint32_t index_ = 0; int64_t nextUs_ = 0;
};
