// Le son est-il toujours capturé quand la sortie du PC est coupée ? Et est-il rétabli après un arrêt brutal ?
#include "../pc/muet.hpp"
#include "../pc/son.hpp"
#include <shellapi.h>
#include <cstdio>
#include <cmath>
int main(int c, char** v) { if (c == 5) { wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &c); return LocalMute::guardMain(DWORD(_wtoi(a[2])), HANDLE(uintptr_t(_wtoi64(a[3]))), a[4]); }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IAudioEndpointVolume> ev; ComPtr<IAudioClient> cl; ComPtr<IAudioRenderClient> r; WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0}; BOOL m = 0;
    hr(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)), "a"); hr(en->GetDefaultAudioEndpoint(eRender, eConsole, &d), "b"); d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &ev); ev->GetMute(&m); printf("avant : muet=%d\n", m); if (c > 1 && !strcmp(v[1], "etat")) return 0;
    d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &cl); hr(cl->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 1000000, 0, &f, nullptr), "c"); cl->GetService(IID_PPV_ARGS(&r)); UINT32 n = 0, pad = 0; cl->GetBufferSize(&n); cl->Start();
    std::atomic<int> peak{0}; SoundCapture s; s.start([&](const tvson::Block& b) { for (int16_t x : b.pcm) peak = std::max<int>(peak, abs(x)); }); LocalMute lm; double ph = 0; Sleep(700); if (peak > 0) { printf("un son est en cours sur le PC : essai annule\n"); return 3; }
    for (int i = 0; i < 90; ++i) { if (i == 40) { printf("sortie active : crete %d\n", peak.load()); printf("coupure : %d\n", lm.on()); } if (i == 50) peak = 0; cl->GetCurrentPadding(&pad); BYTE* p; if (n - pad && SUCCEEDED(r->GetBuffer(n - pad, &p))) { auto* q = reinterpret_cast<int16_t*>(p); for (UINT32 k = 0; k < n - pad; ++k) { q[2 * k] = q[2 * k + 1] = int16_t(30 * sin(ph)); ph += .0576; } r->ReleaseBuffer(n - pad, 0); } Sleep(20); }
    ev->GetMute(&m); printf("sortie coupee (muet=%d) : crete %d\n", m, peak.load()); fflush(stdout); if (c > 1 && !strcmp(v[1], "plante")) TerminateProcess(GetCurrentProcess(), 9); s.stop(); lm.off(); ev->GetMute(&m); printf("apres : muet=%d\n", m); }
