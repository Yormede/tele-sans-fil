// Chaîne complète sur le PC : vraie capture, vrai encodeur, vrai réseau UDP local, vrai récepteur ;
// seuls l'écran et le haut-parleur de la télé sont simulés (décodage 14 ms, sortie son 88 ms).
//   essai_boucle ecran|virtuel|hp verrouille|rapide secondes [perte] [coupure] [LxH]
#include "../pc/moteur.hpp"
#include "fausse_tele.hpp"
#include <cstdio>
// Son d'essai à environ -60 dB sur la sortie par défaut, sans rien changer à ses réglages.
static void whisper(std::atomic<bool>& run) { CoInitializeEx(nullptr, COINIT_MULTITHREADED); ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IAudioClient> c; ComPtr<IAudioRenderClient> r; WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) || FAILED(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &c)) || FAILED(c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 1000000, 0, &f, nullptr)) || FAILED(c->GetService(IID_PPV_ARGS(&r)))) { printf("son d'essai impossible\n"); return; }
    UINT32 n = 0, pad = 0; c->GetBufferSize(&n); double ph = 0; c->Start(); while (run) { c->GetCurrentPadding(&pad); BYTE* p; if (n - pad && SUCCEEDED(r->GetBuffer(n - pad, &p))) { auto* s = reinterpret_cast<int16_t*>(p); for (UINT32 i = 0; i < n - pad; ++i) { s[2 * i] = s[2 * i + 1] = int16_t(30 * sin(ph)); ph += 0.0576; } r->ReleaseBuffer(n - pad, 0); } Sleep(20); } c->Stop(); }
int main(int c, char** v) try {
    if (c < 4) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION); timeBeginPeriod(1); if (getenv("BASSE")) SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS); setvbuf(stdout, nullptr, _IONBF, 0);
    Settings s; s.kind = !strcmp(v[1], "hp") ? Settings::Speaker : !strcmp(v[1], "virtuel") ? Settings::Extend : Settings::Mirror; s.film = !strcmp(v[2], "film"); s.locked = s.film || !strcmp(v[2], "verrouille"); const int secs = atoi(v[3]); s.simLoss = c > 4 ? atof(v[4]) : 0; const bool cut = c > 5 && atoi(v[5]); if (c > 6) sscanf_s(v[6], "%dx%d", &s.w, &s.h);
    if (getenv("RESERVE")) s.reserveMs = atoi(getenv("RESERVE")); s.pattern = getenv("MIRE") != nullptr; s.hdr = getenv("HDR") != nullptr; if (getenv("PLAFOND")) s.topKbps = atoi(getenv("PLAFOND"));
    const uint16_t port = uint16_t(48000 + GetCurrentProcessId() % 1000);
    std::atomic<bool> tone{getenv("SON") != nullptr}; std::thread wh; if (tone) wh = std::thread([&] { whisper(tone); });
    FakeDecoder d; FakeAudio a; Receiver r(d, a); r.link.name = "Télé simulée"; r.caps = getenv("HDR") ? atoi(getenv("HDR")) : 0; if (!r.open(port, true)) return 3; const char* out = getenv("FLUX"); if (out) fopen_s(&d.f, out, "wb");
    std::atomic<bool> run{true}; std::thread tv([&] { while (run) { r.step(nowUs, 1); if (const auto k = r.takeAsk(nowUs())) { printf("  demande a l'ecran : %s\n", k == Receiver::NewSurface ? "nouvelle surface" : "reouverture"); r.detach(); Sleep(k == Receiver::NewSurface ? 150 : 1200); d.freshSurface = true; r.attach(); } } });
    Engine e; e.pairStart("127.0.0.1", "PC", port); bool done = false;
    for (int i = 0; i < 100 && !done; ++i) { Sleep(50); if (e.pairing() == PcLink::Pairing::Code && r.status().pairing == 2) { const bool same = e.expectedCodeForTests() == r.status().code; printf("codes identiques : %d\n", same); e.pairCode(r.status().code); r.userAccept(); } done = e.pairing() == PcLink::Pairing::Done; }
    if (!done) { printf("ECHEC association\n"); run = false; tv.join(); return 1; }
    const Key k = e.pairKey(); e.muteVideo = getenv("RETARD") != nullptr; const int64_t went = nowUs(); e.start("127.0.0.1", k, s, port); if (getenv("RELANCE")) { Sleep(20000); e.stop(); Sleep(500); e.start("127.0.0.1", k, s, port); printf("  relance apres 20 s\n"); } const int64_t t0 = nowUs(); bool cutDone = false; uint32_t worst = 0; int worstErr = 0;
    while (nowUs() - t0 < secs * 1000000ll) {
        Sleep(1000); const int sec = int((nowUs() - t0) / 1000000); const auto x = e.status(); const Report& q = x.tv; worst = std::max<uint32_t>(worst, q.totalP99); if (sec > 3) worstErr = std::max(worstErr, abs(int(q.avError)));
        if (sec % 5 == 0 || secs <= 12 || getenv("DETAIL")) printf("  %2ds co=%d images=%u jetees=%u total=%.1f/%.1f ms decod=%.1f rtt=%.1f son=%.1f ms ecart=%.1f ms figes=%u manques son=%u | encod=%.1f ms %.1f Mbit/s cible %d resent=%llu etat=%d %s\n", sec, x.connected, q.shown, q.dropped, q.totalP50 / 10., q.totalP99 / 10., q.decodeP50 / 10., q.rtt / 10., q.audioTotal / 10., q.avError / 10., q.stalls, q.underruns, x.encodeMs, x.mbps, x.kbps, (unsigned long long)x.resent, q.state, x.error.c_str());
        if (getenv("CACHEE") && sec == 10) { WNDCLASSW w{}; w.lpfnWndProc = DefWindowProcW; w.lpszClassName = L"EssaiCache"; RegisterClassW(&w); ShowWindow(CreateWindowExW(WS_EX_NOACTIVATE, w.lpszClassName, L"Essai", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr, nullptr, nullptr), SW_SHOWMINNOACTIVE); if (!strcmp(getenv("CACHEE"), "avant")) sharpTimer(false); printf("  fenetre reduite\n"); }
        if (getenv("CACHEE") && sec == 40) { sharpTimer(); printf("  exemption active\n"); }
        if (getenv("RAFALE")) e.simExtra = sec >= 2 && sec < 4 ? atoi(getenv("RAFALE")) : 0;   // pertes du démarrage, comme sur le vrai Wi-Fi
        if (getenv("DEFINITION") && sec == secs / 2) { printf("  definition changee en cours\n"); e.testSize(1280, 720); }
        if (getenv("SONCOUPE") && sec == atoi(getenv("SONCOUPE"))) { printf("  service son bloque 3 s, puis perdu\n"); r.testSound(getenv("SONDUREE") ? atoi(getenv("SONDUREE")) : 3000); }
        if (getenv("SANSSON") && sec == atoi(getenv("SANSSON"))) { printf("  continuer sans son\n"); r.userNoSound(); }
        if (getenv("MENU") && sec >= 12) { static int n = 0; static const Receiver::Hint suite[] = {Receiver::Down, Receiver::Down, Receiver::Right, Receiver::Down, Receiver::Down, Receiver::Left, Receiver::Right, Receiver::Down, Receiver::Ok, Receiver::Down, Receiver::Down, Receiver::Down, Receiver::Ok, Receiver::Back, Receiver::Back, Receiver::Back}; r.hint(suite[n++ % 16]); }   // parcourt tout le menu, une touche par seconde
        if (getenv("CHANGE") && sec >= 14 && sec % 8 == 6) { static int n = 0; static const int suite[] = {2, 0, 1, 0, 2, 1}; printf("  passe en %s, plus long trou avant : %lld ms\n", suite[n % 6] == 2 ? "film" : suite[n % 6] ? "verrouille" : "rapide", d.hole / 1000); d.hole = 0; e.sync(suite[n++ % 6]); }
        if (getenv("RETARD")) e.muteVideo = sec < atoi(getenv("RETARD"));
        if (cut && !cutDone && sec >= (getenv("COUPURE") ? atoi(getenv("COUPURE")) : secs / 2)) { cutDone = true; printf("  coupure simulee de 6 s\n"); e.simCut = true; Sleep(6000); e.simCut = false; }
    }
    tone = false; if (wh.joinable()) wh.join();
    const auto x = e.status(); e.stop(); Sleep(300); run = false; tv.join(); a.close(); if (d.f) fclose(d.f);
    printf("encodeur %s sur %s ; affichees %d, ordre %d, tampons tenus max %d, son plein %lld, silence %lld, ecart max %.1f ms, connecte a la fin %d, reprises forcees %d, relances de l'affichage %d\n", x.encoder.c_str(), x.gpu.c_str(), d.shows, d.ordered, d.maxHeld, a.loud, a.quiet, worstErr / 10., x.connected, r.restarts_, r.unblocks_);
    printf("premiere image apres %lld ms, plus long trou %lld ms\n", d.firstShow ? (d.firstShow - went) / 1000 : -1, d.hole / 1000);
    if (d.waits.size() > 600) { std::vector<int64_t> w(d.waits.begin() + 450, d.waits.end()); std::sort(w.begin(), w.end()); printf("attente avant la releve de l'ecran simule, apres calage : mediane %.1f ms, p99 %.1f ms\n", double(w[w.size() / 2]) / 1000, double(w[w.size() * 99 / 100]) / 1000); }
    return x.connected && d.ordered ? 0 : 1;
} catch (const std::exception& e) { printf("ECHEC : %s\n", e.what()); return 1; }
