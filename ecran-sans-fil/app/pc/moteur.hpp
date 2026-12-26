// Moteur du PC : relie capture, encodeur, son et liaison. L'interface ne fait que lire status() et changer les réglages.
#pragma once
#include "ecran_virtuel.hpp"
#include "son.hpp"
#include "video.hpp"
#include "../commun/messages.hpp"
#include "../commun/udp.hpp"
#include "media.hpp"
#include <memory>

struct Settings { enum Kind { Extend, Mirror, Speaker } kind = Extend; bool locked = true, sound = true; int w = 3840, h = 2160, fps = 60, kbps = 60000, volume = 100, reserveMs = 0, offsetMs = 0; double simLoss = 0; bool level = true, nvidia = true, pattern = false, ramp = true, phase = true; int rampMs = 1500; int fillKbps = 60000, fillSize = 1300; };
struct EngineStatus { bool running = false, connected = false; std::string text, error, encoder, gpu; int kbps = 0; double encodeMs = 0, mbps = 0; tvson::Report tv; uint64_t sent = 0, resent = 0, frames = 0; std::string pairError; int pairing = 0; bool away = false; int w = 0, h = 0; std::wstring screen; std::string notice; bool locked = true; int volume = 100; };   // screen : l'écran virtuel, vide en Copie

class Engine {
public:
    std::atomic<bool> muteVideo{false};   // essais : le son part seul
    std::atomic<int> simExtra{0};   // essais : pertes ajoutées, en pour mille
    void testSize(int w, int h) { newW_ = w; newH_ = h; remake_ = true; }   // essais : change la définition en cours
    std::atomic<bool> simCut{false};   // essais : coupure du réseau simulée ici, sans toucher à la télé
    ~Engine() { stop(); }

    struct Found { std::string ip, name; bool pairing; };
    static std::vector<Found> find(int ms, const std::vector<std::string>& hints = {}) {
        std::vector<Found> v; tvson::Udp u; if (!u.open(0, true)) return v; const tvson::Bytes nn = tvson::rnd(8), q = tvson::PcLink::find(nn);
        std::vector<std::string> to(hints); to.push_back("255.255.255.255"); for (auto& a : broadcasts()) to.push_back(a);
        const int64_t t0 = nowUs(); int64_t again = 0; uint8_t b[256]; tvson::Peer p;
        while (nowUs() - t0 < ms * 1000ll) {
            if (nowUs() >= again) { again = nowUs() + 300000; for (auto& a : to) if (tvson::peerOf(a, tvson::kPort, p)) u.send(p, q.data(), q.size()); }
            if (!u.wait(20)) continue;
            const int n = u.receive(b, sizeof b, p); if (n < 11 || b[0] != 'T' || b[1] != tvson::kHere || memcmp(b + 2, nn.data(), 8) || !tvson::isLocal(p)) continue;
            const std::string ip = tvson::ipOf(p); if (std::none_of(v.begin(), v.end(), [&](const Found& f) { return f.ip == ip; })) v.push_back({ip, tvson::clean(b + 11, size_t(n) - 11), b[10] != 0});
        }
        return v;
    }

    // ---- association ----
    bool pairStart(const std::string& ip, const std::string& pcName, uint16_t port = tvson::kPort) { stop(); if (!connectTo(ip, port)) return false; { std::lock_guard<std::mutex> l(lm_); if (!link_.pair(pcName, tx())) return false; } startNet(); return true; }
    bool pairCode(const std::string& c) { std::lock_guard<std::mutex> l(lm_); return link_.enterCode(c, tx()); }
    tvson::PcLink::Pairing pairing() { std::lock_guard<std::mutex> l(lm_); return link_.pairing(); }
    tvson::Key pairKey() { std::lock_guard<std::mutex> l(lm_); return link_.psk(); }
    std::string expectedCodeForTests() { std::lock_guard<std::mutex> l(lm_); return link_.expectedCode(); }

    // ---- diffusion ----
    void start(const std::string& ip, const tvson::Key& psk, const Settings& s, uint16_t port = tvson::kPort) {
        stop(); { std::lock_guard<std::mutex> l(hm_); details_ = jammed_ = false; hintUs_ = jamUs_ = menuUs_ = 0; } remake_ = false; set_ = s; psk_ = psk; kbps_ = s.kbps; if (!connectTo(ip, port)) throw std::runtime_error("Adresse de la télé invalide");
        { std::lock_guard<std::mutex> l(sm_); st_ = EngineStatus(); st_.running = true; st_.text = "Connexion à la télé…"; }
        { std::lock_guard<std::mutex> l(lm_); link_.connect(psk_, tx()); }
        sharpTimer(); media_.start([this](const std::wstring& t) { tell(t, 2500); }); streaming_ = true; startNet();
        if (s.kind != Settings::Speaker) video_ = std::thread([this] { videoLoop(); });
        else { std::lock_guard<std::mutex> l(cm_); cfg_ = base(); cfg_.gen = ++gen_; }
        sound_.level.enabled = s.level;
        if (s.sound || s.kind == Settings::Speaker) sound_.start([this](const tvson::Block& b) { if (up_) say(tvson::audioMsg(b)); });
    }
    void level(bool on) { sound_.level.enabled = on; }
    void live(int volume, int offsetMs) { std::lock_guard<std::mutex> l(cm_); set_.volume = volume; set_.offsetMs = offsetMs; if (cfg_.gen) { cfg_.volume = uint16_t(volume); cfg_.offsetMs = int16_t(offsetMs); cfg_.gen = ++gen_; } }
    void stop() {
        if (up_) for (int i = 0; i < 3; ++i) say(tvson::Bytes{tvson::kBye});
        media_.stop(byTv); streaming_ = false; sound_.stop(); if (video_.joinable()) video_.join();
        run_ = false; if (net_.joinable()) net_.join();
        udp_.close(); up_ = false; std::lock_guard<std::mutex> l(cm_); cfg_ = tvson::StreamConfig(); std::lock_guard<std::mutex> k(sm_); st_.running = st_.connected = false;
    }
    EngineStatus status() { std::lock_guard<std::mutex> l(sm_); EngineStatus s = st_; s.locked = set_.locked; s.volume = set_.volume; return s; }

private:
    static std::vector<std::string> broadcasts() {
        std::vector<std::string> v; SOCKET s = socket(AF_INET, SOCK_DGRAM, 0); INTERFACE_INFO i[32]; DWORD n = 0;
        if (WSAIoctl(s, _IOR('t', 127, u_long), nullptr, 0, i, sizeof i, &n, nullptr, nullptr) == 0) for (DWORD k = 0; k < n / sizeof i[0]; ++k) { tvson::Peer p; p.a = i[k].iiAddress.AddressIn; if (!(i[k].iiFlags & IFF_UP) || !tvson::isLocal(p) || (i[k].iiFlags & IFF_LOOPBACK)) continue; p.a.sin_addr.s_addr |= ~i[k].iiNetmask.AddressIn.sin_addr.s_addr; v.push_back(tvson::ipOf(p)); }
        closesocket(s); return v;
    }
    bool connectTo(const std::string& ip, uint16_t port) { return tvson::peerOf(ip, port, tv_) && tvson::isLocal(tv_) && udp_.open(0); }
    tvson::Secure::Send tx() { return [this](const uint8_t* d, size_t n) { if (simCut || (simExtra > 0 && rand() % 1000 < simExtra) || (set_.simLoss > 0 && double(rand()) / RAND_MAX < set_.simLoss)) return; udp_.send(tv_, d, n); }; }
    void say(const tvson::Bytes& b) { std::lock_guard<std::mutex> l(lm_); link_.sec.send(b, tx()); }
    void startNet() { run_ = true; net_ = std::thread([this] { netLoop(); }); }
    tvson::StreamConfig base() { tvson::StreamConfig c; c.video = set_.kind != Settings::Speaker; c.audio = set_.sound || !c.video; c.locked = set_.locked; c.fps = uint16_t(set_.fps); c.volume = uint16_t(set_.volume); c.reserveMs = uint16_t(set_.reserveMs); c.offsetMs = int16_t(set_.offsetMs); return c; }

    void netLoop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); uint8_t b[2048]; tvson::Peer p; tvson::Bytes plain; int64_t retry = 0, cfgAt = 0, reconnect = 0;
        while (run_) {
            if (udp_.wait(up_ && set_.fillKbps > 0 ? 1 : 5)) for (int i = 0; i < 64; ++i) {
                const int n = udp_.receive(b, sizeof b, p); if (n <= 0) break;
                if (!simCut && p == tv_) { bool m; { std::lock_guard<std::mutex> l(lm_); m = link_.receive(b, size_t(n), nowUs(), plain, tx()); } if (m) message(plain); }
                if (!udp_.wait(0)) break;
            }
            if (up_ && streaming_ && set_.fillKbps > 0) fill();
            const int64_t t = nowUs(); bool up; { std::lock_guard<std::mutex> l(lm_);
                if (t - retry > 250000) { retry = t; link_.retry(tx()); if (link_.sec.up() && !heard_) link_.repeatAuth(tx()); }
                if (streaming_ && link_.sec.up() && t - link_.sec.lastRxUs() > 2500000 && t - reconnect > 2500000) { reconnect = t; heard_ = false; link_.connect(psk_, tx()); }
                up = link_.sec.up() && heard_; }
            if (up && !up_) { upAt_ = t + kWait; ready_ = told_ = warm_ = false; linkAt_ = t; if (set_.ramp) { kbps_ = std::max(6000, set_.kbps * 2 / 5); lastRise_ = t; } keyWanted_ = true; tvGen_ = 0; cfgAt = 0; lastNack_ = lastSent_ = 0; }
            if (up) st_away_ = false;
            if (up != up_) { up_ = up; std::lock_guard<std::mutex> l(sm_); st_.connected = up; st_.away = st_away_; st_.text = up ? "Connecté" : st_away_ ? "L'appli de la télé est fermée ou la télé est en veille. Reprise dès son retour." : "Connexion perdue, nouvel essai…"; }
            if (up) { std::lock_guard<std::mutex> l(cm_); if (cfg_.gen && tvGen_ != cfg_.gen && t - cfgAt > 100000) { cfgAt = t; if (!told_) { told_ = true; warm_ = t - linkAt_ > set_.rampMs; } say(tvson::encode(cfg_)); } }
        }
    }
    // Le Wi-Fi de certaines télés s'endort près de 100 ms à chaque seconde quand le débit est faible.
    // On complète donc le flux jusqu'à un débit plancher, avec des paquets que la télé jette.
    void fill() {
        const int64_t t = nowUs(); if (t - fillAt_ < 2000) return;
        uint64_t sent; { std::lock_guard<std::mutex> l(lm_); sent = link_.sec.stats().bytes; } if (sent < fillSent_) { fillSent_ = sent; fillDue_ = 0; }
        const int plancher = set_.ramp ? int(std::min<int64_t>(set_.fillKbps, !ready_ ? (told_ ? 2000 : 15000 + (t - linkAt_) * 45 / std::max(1, set_.rampMs)) : warm_ ? set_.fillKbps : 15000 + (t - upAt_) * 45 / std::max(1, set_.rampMs))) : set_.fillKbps;   // montée progressive dès la liaison ; presque rien pendant que la télé ouvre son décodeur, car elle ne lit plus le réseau
        fillDue_ += double(std::min<int64_t>(t - fillAt_, 20000)) * plancher / 8000 - double(sent - fillSent_); fillAt_ = t; fillSent_ = sent;
        const double burst = set_.fillKbps * 20 / 8.0;
        fillDue_ = std::max(-burst * 2, std::min(fillDue_, burst));
        tvson::Bytes b(size_t(set_.fillSize), 0); b[0] = tvson::kPad; for (int i = 0; i < 40 && fillDue_ > 0; ++i) { say(b); fillDue_ -= double(b.size()); fillSent_ += b.size() + tvson::kOverhead; }
    }
    void message(const tvson::Bytes& p) {
        if (p.empty()) return;
        heard_ = true; tvson::Reader r{p.data() + 1, p.size() - 1};
        if (p[0] == tvson::kPing) { const int64_t t1 = nowUs(), t0 = r.get<int64_t>(); if (r.ok) { tvson::Bytes b{tvson::kPong}; tvson::put(b, t0); tvson::put(b, t1); tvson::put(b, nowUs()); say(b); } }
        else if (p[0] == tvson::kNack) { std::lock_guard<std::mutex> l(lm_); // Renvois limités à 50 Mbit/s : une rafale de pertes ne doit pas saturer le Wi-Fi à son tour.
            const int64_t t = nowUs(); credit_ = std::min(60000.0, credit_ + double(t - creditAt_) * 6.25); creditAt_ = t;
            while (r.n >= 4 && credit_ > 0) { link_.sec.resend(r.get<uint32_t>(), tx()); credit_ -= 1400; } }
        else if (p[0] == tvson::kKeyRequest) keyWanted_ = true;
        else if (p[0] == tvson::kReport) { tvson::Report x; if (tvson::decode(r, x)) { tvGen_ = x.gen; if (x.gen && !ready_) { ready_ = true; upAt_ = nowUs(); } if (fast()) shift_ += x.shiftUs; if (fast() && x.periodNs > 15000000 && x.periodNs < 18000000) tvPeriodNs_ = x.periodNs; adapt(x); } }
        else if (p[0] == tvson::kHint) hint(r.get<uint8_t>());
        else if (p[0] == tvson::kByeTv) { if (r.n && r.get<uint8_t>() == 1) { st_away_ = true; heard_ = false; } else { std::lock_guard<std::mutex> l(sm_); st_.error = "Arrêté depuis la télé"; byTv = true; } }
    }
    // Ce que la télé voudrait afficher par-dessus la vidéo est écrit dans l'image, ici.
    // Touches de la télécommande : 1 OK, 2 Retour, 3 son coupé (message), 4 gauche, 5 droite, 6 haut, 7 bas.
    void hint(int k) {
        if (k == 3) { tell(L"Le son de la télé est coupé. Il reviendra tout seul.", 6000); return; }
        std::unique_lock<std::mutex> l(hm_); const int64_t t = nowUs(); const bool open = t < menuUs_;
        if (!open) {
            if (k == 2 || k == 6 || k == 7) { item_ = 0; menuUs_ = t + kMenuUs; }
            else { l.unlock(); if (k == 1) media_.act(0); else if (k == 4 || k == 5) media_.act(k == 5 ? 10 : -10); }
            return;
        }
        if (k == 2) { menuUs_ = 0; return; }
        menuUs_ = t + kMenuUs; if (k == 6 || k == 7) { item_ = (item_ + (k == 7 ? 1 : kItems - 1)) % kItems; return; }
        const int way = k == 4 ? -1 : 1, it = item_;
        if (it == 0 && k == 1) menuUs_ = 0;
        else if (it == 1 && set_.sound) { set_.locked = !set_.locked; remake_ = true; }
        else if (it == 2) { l.unlock(); live(std::clamp(set_.volume + way * 5, 0, 100), set_.offsetMs); }
        else if (it == 3) details_ = !details_;
        else if (it == 4 && k == 1) { l.unlock(); { std::lock_guard<std::mutex> g(sm_); st_.error = "Arrêté depuis la télé"; } byTv = true; }
    }
    void tell(const std::wstring& t, int ms) { std::lock_guard<std::mutex> l(hm_); hint_ = t; hintUs_ = nowUs() + ms * 1000ll; }
    std::wstring overlay() {
        std::lock_guard<std::mutex> l(hm_); const int64_t t = nowUs(); std::wstring o;
        if (t < menuUs_) {
            const std::wstring v[kItems] = {L"Reprendre", set_.locked ? L"Son et image : verrouillés ensemble" : L"Son et image : rapide, image d'abord", L"Volume : " + std::to_wstring(set_.volume) + L" %", details_ ? L"Mesures : affichées" : L"Mesures : cachées", L"Quitter"};
            for (int i = 0; i < kItems; ++i) o += (i == item_ ? L"›  " : L"    ") + v[i] + L"\n"; o += L"\nHaut et bas : choisir      OK : valider      Retour : fermer"; return o;
        }
        if (t < hintUs_) o = hint_; if (!details_) return o; std::lock_guard<std::mutex> k(sm_); wchar_t b[300];
        swprintf_s(b, L"Image : %d x %d, %.0f ms de retard, %.0f Mbit/s\nSon : %.0f ms de retard, %u coupure(s)\nRéseau : %.1f ms, %u paquets perdus, %u récupérés", st_.w, st_.h, st_.tv.totalP50 / 10., st_.mbps, st_.tv.audioTotal / 10., st_.tv.underruns, st_.tv.rtt / 10., st_.tv.missing, st_.tv.recovered); return o.empty() ? b : o + L"\n\n" + b;
    }
    // Deux blocages de l'affichage de la télé en 10 minutes : la 4K est trop pour elle en ce moment.
    void jam(const tvson::Report& x) {
        const int64_t t = nowUs(); const bool b = x.blocked != 0; if (b && !jammed_) { const bool again = jamUs_ && t - jamUs_ < 600000000; jamUs_ = t;
            if (again && set_.h > 1440 && set_.kind != Settings::Speaker) { newW_ = 2560; newH_ = 1440; remake_ = true; { std::lock_guard<std::mutex> l(hm_); hint_ = L"La télé n'arrivait plus à suivre en 4K : passage en 1440p."; hintUs_ = t + 15000000; } std::lock_guard<std::mutex> l(sm_); st_.notice = "La télé n'arrivait plus à suivre en 4K : passage en 1440p. Arrête puis démarre pour revenir en 4K."; } }
        jammed_ = b;
    }
    void adapt(const tvson::Report& x) {
        jam(x);
        uint64_t sent, resent; { std::lock_guard<std::mutex> l(lm_); sent = link_.sec.stats().sent; resent = link_.sec.stats().resent; }
        const double loss = sent > lastSent_ ? double(resent - lastNack_) / double(sent - lastSent_ + 1) : 0; lastSent_ = sent; lastNack_ = resent;
        const bool bad = loss > 0.03 || x.rtt > 600; bad_ = bad ? bad_ + 1 : 0; const int64_t t = nowUs(); int k = kbps_;
        if (bad_ >= 2 && t - lastDrop_ > 1000000) { k = std::max(6000, k * 3 / 4); lastDrop_ = t; bad_ = 0; } else if (!bad && t - lastDrop_ > 5000000 && t - lastRise_ > 1000000 && k < set_.kbps) { k = std::min(set_.kbps, k * 27 / 25); lastRise_ = t; }
        if (set_.ramp && t - upAt_ > 1500000 && t - upAt_ < 8000000 && !bad && k < set_.kbps) k = std::min(set_.kbps, k * 23 / 20);   // départ : +15 % toutes les 0,5 s tant que tout passe
        kbps_ = k; std::lock_guard<std::mutex> l(sm_); st_.tv = x; st_.kbps = k; st_.sent = sent; st_.resent = resent;
    }
    void fail(const std::string& e) { std::lock_guard<std::mutex> l(sm_); st_.error = e; }

    bool fast() const { return set_.phase && !set_.locked; }   // envoi calé sur l'affichage de la télé
    void videoLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); timeBeginPeriod(1);
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);   // pas de veille automatique pendant qu'on regarde
        { VirtualDisplay vd; try {
            if (set_.kind == Settings::Extend) for (int hz : {fast() ? 240 : 60, fast() ? 120 : 60, 60}) try { vd.open(set_.w, set_.h, hz); break; } catch (const std::exception&) { if (hz == 60) throw; }   // plus l'écran virtuel est rapide, plus l'image prise est récente
            while (streaming_) { if (remake_.exchange(false) && newW_) { set_.w = newW_; set_.h = newH_; if (set_.kind == Settings::Extend) vd.resize(set_.w, set_.h); } try { vd.ensure(); { std::lock_guard<std::mutex> l(sm_); st_.screen = vd.device(); } session(vd.device()); } catch (const std::exception& e) { fail(e.what()); } for (int i = 0; i < 30 && streaming_; ++i) Sleep(10); }   // verrouillage, changement de mode, UAC : on reprend
        } catch (const std::exception& e) { fail(e.what()); } }
        SetThreadExecutionState(ES_CONTINUOUS); timeEndPeriod(1); CoUninitialize();
    }
    void session(std::wstring dev) {
        if (dev.empty() && !set_.pattern) for (auto& s : screens()) if (s.primary) dev = s.device;
        Capture cap; if (set_.pattern) { UINT a = 0; cap.synthetic(a, set_.w, set_.h); } else cap.open(dev); Encoder enc; int drawn = 0; std::atomic<uint32_t> lastOut{UINT32_MAX}; int64_t encSum = 0, bytes = 0, n = 0, statAt = nowUs();
        int w = set_.w, h = set_.h; if (set_.kind == Settings::Mirror && cap.h < h) { h = cap.h & ~1; w = (h * 16 / 9) & ~1; }
        std::mutex om;
        enc.openBest(cap, w, h, set_.fps, kbps_, set_.nvidia, [&](const Encoded& e) {
            const uint32_t id = frameId_++; const int64_t t = nowUs(); int k = 0; const int64_t t0 = t;
            if (up_) tvson::splitVideo(id, e.captureUs, e.key, e.data, e.size, [&](const tvson::Bytes& b) { if (muteVideo) return; say(b); if (++k % 16 == 0) while (nowUs() - t0 < k * 1400ll * 8 / 500) YieldProcessor(); });   // étalé à 500 Mbit/s
            lastOut = id; std::lock_guard<std::mutex> l(om); encSum += t - e.startUs; bytes += int64_t(e.size); ++n;
        });
        { std::lock_guard<std::mutex> l(cm_); cfg_ = base(); cfg_.codec = enc.hevc ? 0 : 1; cfg_.w = uint16_t(enc.w); cfg_.h = uint16_t(enc.h); cfg_.gen = ++gen_; }
        { std::lock_guard<std::mutex> l(sm_); st_.encoder = enc.name + (enc.hevc ? " (HEVC)" : " (H.264)"); st_.gpu = cap.gpu; st_.w = enc.w; st_.h = enc.h; st_.error.clear(); }
        keyWanted_ = true; int64_t period = 1000000 / set_.fps, due = nowUs(), stamp = 0, markAt = 0; double exact = double(due), step = 1e6 / set_.fps; shift_ = 0; tvPeriodNs_ = 0;
        // Les départs restent sur la grille de la télé, même après un écran immobile.
        auto later = [&] { if (!fast()) { due = std::max(due + period, nowUs() - period / 2); return; } exact += double(shift_.exchange(0)); if (set_.fps == 60 && tvPeriodNs_) step = double(tvPeriodNs_) / 1000; period = int64_t(step); exact += step; const double t = double(nowUs()); while (exact < t - step / 2) exact += step; due = int64_t(exact); };
        int refine = 0, rate = kbps_; bool pending = false, any = false;
        int64_t noteAt = 0;
        while (streaming_) {
            if (nowUs() - noteAt > 50000) { noteAt = nowUs(); cap.note(overlay()); }
            int64_t t = nowUs(), c = 0; const UINT ms = UINT(std::max<int64_t>(0, std::min<int64_t>(period, pending ? due - t : period)) / 1000);
            if (fast() && !set_.pattern && !pending && any && due - t > 3500) { Sleep(DWORD((due - t - 2500) / 1000)); continue; }   // Windows garde la dernière image pour nous : inutile de copier les intermédiaires
            auto g = Capture::Got::Same; if (set_.pattern) { if (!up_ || (set_.ramp && nowUs() - upAt_ < 400000)) { Sleep(5); due = nowUs(); exact = double(due); continue; } while (nowUs() < due) Sleep(1); cap.paint(drawn++); c = nowUs(); g = Capture::Got::New; } else g = cap.next(ms, c); if (g == Capture::Got::Lost || enc.failed() || remake_) break;
            if (g == Capture::Got::New) { pending = any = true; stamp = c; refine = 12; }
            t = nowUs(); if (!any || !up_ || (set_.ramp && t - upAt_ < 400000)) continue;   // la liaison s'échauffe avant la première image
            if (rate != kbps_) { rate = kbps_; enc.bitrate(rate); }
            const bool key = keyWanted_ && t - lastKey_ > 250000;
            if (t < due) { if (pending && due - t < 1500) { while (nowUs() < due) YieldProcessor(); int64_t c2 = 0; if (fast() && !set_.pattern && cap.next(0, c2) == Capture::Got::New) stamp = c2; } else continue; }
            if (pending || key || refine > 0) {   // une image immobile est renvoyée quelques fois pour s'affiner
                if (key) { keyWanted_ = false; lastKey_ = t; }
                if (!pending) { --refine; stamp = t; }
                if (enc.encode(stamp, key, int(period / 1000))) pending = false; else if (key) keyWanted_ = true;
                later();
            } else if (t - markAt > 15000 && lastOut != UINT32_MAX && enc.idle()) { markAt = t; say(tvson::videoMark(lastOut, t - 1000)); }
            if (t - statAt > 1000000) { std::lock_guard<std::mutex> l(om); std::lock_guard<std::mutex> k(sm_); st_.encodeMs = n ? double(encSum) / double(n) / 1000 : 0; st_.mbps = double(bytes) * 8 / double(t - statAt); st_.frames += uint64_t(n); encSum = bytes = n = 0; statAt = t; }
        }
        enc.close();
    }

public:
    std::atomic<bool> byTv{false};
private:
    Settings set_; tvson::Udp udp_; tvson::Peer tv_; tvson::PcLink link_; tvson::Key psk_{}; std::mutex lm_, sm_, cm_; EngineStatus st_; tvson::StreamConfig cfg_; SoundCapture sound_; std::thread net_, video_;
    std::mutex hm_; bool details_ = false, jammed_ = false; std::wstring hint_; int64_t hintUs_ = 0, jamUs_ = 0, menuUs_ = 0; int item_ = 0; static constexpr int kItems = 5; static constexpr int64_t kMenuUs = 15000000; Media media_;
    std::atomic<bool> st_away_{false}, remake_{false}; std::atomic<int> newW_{0}, newH_{0};
    std::atomic<bool> run_{false}, streaming_{false}, up_{false}, keyWanted_{false}, heard_{false}; std::atomic<int> kbps_{0}, shift_{0}; std::atomic<uint32_t> tvPeriodNs_{0}; std::atomic<uint32_t> tvGen_{0}, frameId_{0}; uint32_t gen_ = 0; uint64_t lastSent_ = 0, lastNack_ = 0, fillSent_ = 0; int64_t fillAt_ = 0, creditAt_ = 0; std::atomic<int64_t> upAt_{0}; std::atomic<bool> ready_{false}; bool told_ = false, warm_ = false; int64_t linkAt_ = 0; static constexpr int64_t kWait = 3000000; double fillDue_ = 0, credit_ = 0; int bad_ = 0; int64_t lastDrop_ = 0, lastRise_ = 0, lastKey_ = 0;
};
