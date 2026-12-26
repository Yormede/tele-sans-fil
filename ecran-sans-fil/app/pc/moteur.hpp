// Moteur du PC : relie capture, encodeur, son et liaison. L'interface ne fait que lire status() et changer les réglages.
#pragma once
#include "ecran_virtuel.hpp"
#include "son.hpp"
#include "video.hpp"
#include "../commun/debit.hpp"
#include "../commun/messages.hpp"
#include "../commun/udp.hpp"
#include "media.hpp"
#include "feuilles.hpp"
#include <memory>

struct Settings { enum Kind { Extend, Mirror, Speaker } kind = Extend; bool locked = true, sound = true, film = false /* verrouillés, avec une grande réserve fixe */; int w = 3840, h = 2160, fps = 60, kbps = 60000, topKbps = 0 /* 0 : jamais au-dessus de kbps */, volume = 100, reserveMs = 0, offsetMs = 0; double simLoss = 0; bool hdr = false /* HDR10 si l'écran, l'encodeur et la télé l'acceptent */; bool level = true, nvidia = true, pattern = false, ramp = true, phase = true; int rampMs = 1500; int fillKbps = 60000, fillSize = 1300; };
struct EngineStatus { bool running = false, connected = false; std::string text, error, encoder, gpu; int kbps = 0; double encodeMs = 0, ageMs = 0, mbps = 0; tvson::Report tv; uint64_t sent = 0, resent = 0, frames = 0; double gapIn = 0, gapOut = 0; std::string pairError; int pairing = 0; bool away = false; int w = 0, h = 0; std::wstring screen; std::string notice; bool locked = true, film = false, hdr = false; int kind = 0; int volume = 100; };   // screen : l'écran virtuel, vide en Copie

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
        stop(); tvHdr_ = capsKnown_ = hdrOff_ = false; { std::lock_guard<std::mutex> l(hm_); details_ = jammed_ = false; hintUs_ = jamUs_ = menuUs_ = capsuleUs_ = 0; jams_ = 0; effets_ = false; media_e_ = {}; voix_ = {}; } remake_ = false; set_ = s; psk_ = psk; kbps_ = s.kbps; if (!connectTo(ip, port)) throw std::runtime_error("Adresse de la télé invalide");
        { std::lock_guard<std::mutex> l(sm_); st_ = EngineStatus(); st_.running = true; st_.text = "Connexion à la télé…"; }
        { std::lock_guard<std::mutex> l(lm_); link_.connect(psk_, tx()); }
        sharpTimer(); media_.start([this](const Media::Etat& e) { video(e); }); streaming_ = true; startNet();
        if (s.kind != Settings::Speaker) { hauteur_ = 0; video_ = std::thread([this] { videoLoop(); }); ui_ = std::thread([this] { panneaux(); }); }
        else { std::lock_guard<std::mutex> l(cm_); cfg_ = base(); cfg_.gen = ++gen_; }
        sound_.level.enabled = s.level; if (s.film && s.locked && s.sound && s.kind != Settings::Speaker) filmNote();
        if (s.sound || s.kind == Settings::Speaker) sound_.start([this](const tvson::Block& b) { if (up_) say(tvson::audioMsg(b)); });
    }
    // Hors diffusion : liaison légère avec la télé associée, pour que son accueil montre les réglages du PC et puisse lancer la diffusion.
    void idle(const std::string& ip, const tvson::Key& psk) {
        stop(); set_ = Settings(); set_.fillKbps = 0; psk_ = psk; if (!connectTo(ip, tvson::kPort)) return; { std::lock_guard<std::mutex> l(sm_); st_ = EngineStatus(); } { std::lock_guard<std::mutex> l(lm_); link_.connect(psk_, tx()); }
        idle_ = streaming_ = true; startNet();
    }
    bool idling() const { return idle_; }
    void home(const tvson::Home& h) { std::lock_guard<std::mutex> l(hm_); home_ = h; }
    bool wished(tvson::Home& h) { std::lock_guard<std::mutex> l(hm_); if (!wish_) return false; wish_ = false; h = wishHome_; return true; }
    void volume(int v) { live(v, set_.offsetMs); }
    // Son et image : 0 rapide, 1 verrouillés, 2 film.
    bool sync(int k) { std::lock_guard<std::mutex> l(hm_); if (!set_.sound || set_.kind == Settings::Speaker) return false; if (k == (!set_.locked ? 0 : set_.film ? 2 : 1)) return true; set_.locked = k > 0; set_.film = k == 2; resync(); return true; }
    void level(bool on) { sound_.level.enabled = on; }
    void live(int volume, int offsetMs) { std::lock_guard<std::mutex> l(cm_); set_.volume = volume; set_.offsetMs = offsetMs; if (cfg_.gen) { cfg_.volume = uint16_t(volume); cfg_.offsetMs = int16_t(offsetMs); cfg_.gen = ++gen_; } }
    void stop() {
        if (up_) for (int i = 0; i < 3; ++i) say(tvson::Bytes{tvson::kBye});
        media_.stop(byTv); streaming_ = false; sound_.stop(); if (video_.joinable()) video_.join(); if (ui_.joinable()) ui_.join();
        idle_ = run_ = false; if (net_.joinable()) net_.join();
        udp_.close(); up_ = false; std::lock_guard<std::mutex> l(cm_); cfg_ = tvson::StreamConfig(); std::lock_guard<std::mutex> k(sm_); st_.running = st_.connected = false;
    }
    EngineStatus status() { std::lock_guard<std::mutex> l(sm_); EngineStatus s = st_; s.locked = set_.locked; s.film = set_.film; s.kind = int(set_.kind); s.volume = set_.volume; s.frames = framesOut_; return s; }
    // Journal seulement (remis à zéro à chaque lecture) : plus long trou, en ms, entre deux images données par Windows, puis entre deux images sorties de l'encodeur.
    EngineStatus traced() { EngineStatus s = status(); s.gapIn = double(gapIn_.exchange(0)) / 1000; s.gapOut = double(gapOut_.exchange(0)) / 1000; return s; }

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
    tvson::StreamConfig base() { tvson::StreamConfig c; c.video = set_.kind != Settings::Speaker; c.audio = set_.sound || !c.video; c.locked = set_.locked; c.film = set_.film && set_.locked && c.video && c.audio; c.fps = uint16_t(set_.fps); c.volume = uint16_t(set_.volume); c.reserveMs = uint16_t(set_.reserveMs ? set_.reserveMs : c.film ? kFilmMs : 0); c.offsetMs = int16_t(set_.offsetMs); return c; }

    // Le mode du son et de l'image change sans toucher à l'encodeur ni au décodeur.
    void resync() { std::lock_guard<std::mutex> l(cm_); if (!cfg_.gen) return; const auto b = base(); cfg_.locked = b.locked; cfg_.film = b.film; cfg_.reserveMs = b.reserveMs; cfg_.gen = ++gen_; }

    void netLoop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); uint8_t b[2048]; tvson::Peer p; tvson::Bytes plain; int64_t retry = 0, cfgAt = 0, reconnect = 0, homeAt = 0;
        while (run_) {
            if (udp_.wait(up_ && set_.fillKbps > 0 ? 1 : 5)) for (int i = 0; i < 64; ++i) {
                const int n = udp_.receive(b, sizeof b, p); if (n <= 0) break;
                if (!simCut && p == tv_) { bool m; { std::lock_guard<std::mutex> l(lm_); m = link_.receive(b, size_t(n), nowUs(), plain, tx()); } if (m) message(plain); }
                if (!udp_.wait(0)) break;
            }
            if (up_ && streaming_ && set_.fillKbps > 0) fill();
            const int64_t t = nowUs(); bool up; { std::lock_guard<std::mutex> l(lm_);
                if (t - retry > (idle_ ? 1500000 : 250000)) { retry = t; link_.retry(tx()); if (link_.sec.up() && !heard_) link_.repeatAuth(tx()); }
                if (streaming_ && link_.sec.up() && t - link_.sec.lastRxUs() > 2500000 && t - reconnect > 2500000) { reconnect = t; heard_ = false; link_.connect(psk_, tx()); }
                up = link_.sec.up() && heard_; }
            if (up && !up_) { upAt_ = t + kWait; ready_ = told_ = warm_ = false; linkAt_ = t; rate_.begin(set_.kbps, set_.topKbps, set_.ramp, t); kbps_ = rate_.kbps(); keyWanted_ = true; tvGen_ = 0; cfgAt = 0; lastNack_ = lastSent_ = 0; }
            if (up && idle_ && t - homeAt > 500000) { homeAt = t; tvson::Home h; { std::lock_guard<std::mutex> l(hm_); h = home_; } say(tvson::encode(tvson::kHome, h)); }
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
        else if (p[0] == tvson::kReport) { tvson::Report x; if (tvson::decode(r, x)) { tvGen_ = x.gen; if (x.gen && !ready_) { ready_ = true; upAt_ = nowUs(); rate_.started(upAt_); } if (fast()) shift_ += x.shiftUs; if (fast() && x.periodNs > 15000000 && x.periodNs < 18000000) tvPeriodNs_ = x.periodNs; adapt(x); } }
        else if (p[0] == tvson::kWish) { tvson::Home h; if (idle_ && tvson::decode(r, h)) { std::lock_guard<std::mutex> l(hm_); wishHome_ = h; wish_ = true; } }
        else if (idle_) { if (p[0] == tvson::kByeTv) heard_ = false; }
        else if (p[0] == tvson::kHint) hint(r.get<uint8_t>());
        else if (p[0] == tvson::kByeTv) { if (r.n && r.get<uint8_t>() == 1) { st_away_ = true; heard_ = false; } else { std::lock_guard<std::mutex> l(sm_); st_.error = "Arrêté depuis la télé"; byTv = true; } }
    }
    // Ce que la télé voudrait afficher par-dessus la vidéo est écrit dans l'image, ici : panneaux en verre, dessinés par le PC.
    // Touches de la télécommande : 1 OK, 2 Retour, 3 son coupé (message), 4 gauche, 5 droite, 6 haut, 7 bas.
    enum Rang { kReprendre, kMode, kSon, kHdr, kVolume, kMesures, kEffets, kJarvis, kAccueil, kImages, kLumieres, kHdrIa, kFinEffets };
    std::vector<int> rangs() const { if (effets_) return {kImages, kLumieres, kHdrIa, kFinEffets}; std::vector<int> v{kReprendre, kMode, kSon, kHdr, kVolume, kMesures, kEffets}; if (jarvisLa) v.push_back(kJarvis); v.push_back(kAccueil); return v; }
    static const wchar_t* aide(int r, bool tele) {
        if (r == kHdr) return tele ? L"L'écran du PC envoyé à la télé n'est pas en HDR." : L"Cette télé n'accepte pas le HDR10 en 4K à 60 images par seconde.";
        if (r == kImages || r == kLumieres || r == kHdrIa) return L"Pas encore disponible : le moteur de cet effet n'est pas installé."; return L"";
    }
    bool eteint(int r) const { return r == kImages || r == kLumieres || r == kHdrIa || (r == kHdr && !(tvHdr_ && pcHdr_)); }
    void hint(int k) {
        if (k == 3) { tell(L"Le son de la télé est coupé. Il reviendra tout seul.", 6000); return; }
        std::unique_lock<std::mutex> l(hm_); const int64_t t = nowUs(); const bool open = t < menuUs_;
        if (k == 2 && !open && t < voix_.fin) { voix_.fin = 0; voix_.annule = true; return; }
        if (!open) {
            if (k == 2 || k == 6 || k == 7) { rang_ = 0; effets_ = false; menuUs_ = t + kMenuUs; capsuleUs_ = 0; }
            else { l.unlock(); if (k == 1) media_.act(0); else if (k == 4 || k == 5) media_.act(k == 5 ? 10 : -10); }
            return;
        }
        auto v = rangs(); rang_ = std::clamp(rang_, 0, int(v.size()) - 1);
        if (k == 2) { if (effets_) { effets_ = false; rang_ = kEffets; } else menuUs_ = 0; return; }
        menuUs_ = t + kMenuUs; if (k == 6 || k == 7) { rang_ = (rang_ + (k == 7 ? 1 : int(v.size()) - 1)) % int(v.size()); return; }
        const int way = k == 4 ? -1 : 1, r = v[size_t(rang_)]; if (eteint(r)) return;
        switch (r) {
        case kReprendre: if (k == 1) menuUs_ = 0; break;
        case kMode: { const int m = (int(set_.kind) + way + 3) % 3; menuUs_ = 0; souhait = m; } break;
        case kSon: if (set_.sound) { const int now = !set_.locked ? 0 : set_.film ? 2 : 1, to = (now + way + 3) % 3; set_.locked = to > 0; set_.film = to == 2; resync(); if (set_.film) { l.unlock(); filmNote(); } } break;
        case kHdr: set_.hdr = !set_.hdr; break;
        case kVolume: l.unlock(); live(std::clamp(set_.volume + way * 5, 0, 100), set_.offsetMs); break;
        case kMesures: details_ = !details_; break;
        case kEffets: if (k != 4) { effets_ = true; rang_ = 0; } break;
        case kFinEffets: effets_ = false; rang_ = kEffets; break;
        case kAccueil: if (k == 1) { l.unlock(); { std::lock_guard<std::mutex> g(sm_); st_.error = "Arrêté depuis la télé"; } byTv = true; } break;
        default: break;
        }
    }
    static constexpr int kFilmMs = 300;   // ajoutés au chemin du son, environ 420 ms en tout
    void filmNote() { tell(L"Mode Film : l'image et le son arrivent ensemble, environ " + std::to_wstring((set_.reserveMs ? set_.reserveMs : kFilmMs) + 150) + L" ms après le PC.", 8000); }
    void tell(const std::wstring& t, int ms) { std::lock_guard<std::mutex> l(hm_); hint_ = t; hintUs_ = nowUs() + ms * 1000ll; }
    void video(const Media::Etat& e) { if (!e.video) { tell(e.titre, 3000); return; } std::lock_guard<std::mutex> l(hm_); media_e_ = e; capsuleUs_ = nowUs() + (e.lit ? 3000000 : 6000000); }
    Interface vue() {
        std::lock_guard<std::mutex> l(hm_); const int64_t t = nowUs(); Interface i; EngineStatus s; { std::lock_guard<std::mutex> k(sm_); s = st_; } const bool measured = s.connected && s.tv.totalP50 > 0; wchar_t b[300];
        if (t < menuUs_) {
            i.menu = true; i.entete = effets_ ? L"Effets" : capsuleUs_ || media_e_.titre.empty() || media_e_.lit ? L"Écran sans fil" : L"Vidéo en pause"; const auto v = rangs(); i.choix = std::clamp(rang_, 0, int(v.size()) - 1); static const wchar_t* const modes[] = {L"Deuxième écran", L"Copie", L"Haut-parleur"};
            for (int r : v) {
                Ligne q; q.eteinte = eteint(r);
                switch (r) {
                case kReprendre: q.nom = L"Reprendre"; break; case kMode: q.nom = L"Mode"; q.valeur = modes[std::clamp(int(set_.kind), 0, 2)]; break;
                case kSon: q.nom = L"Son et image"; q.valeur = !set_.locked ? L"Rapide" : set_.film ? L"Film" : L"Verrouillés"; break;
                case kHdr: q.nom = L"HDR10"; q.valeur = q.eteinte ? L"Indisponible" : s.hdr ? L"Oui" : L"Non"; break; case kVolume: q.nom = L"Volume du PC"; q.valeur = std::to_wstring(set_.volume) + L"\u00a0%"; break;
                case kMesures: q.nom = L"Mesures"; q.valeur = details_ ? L"Affichées" : L"Masquées"; break; case kEffets: q.nom = L"Effets"; q.valeur = L"Aucun"; break; case kJarvis: q.nom = L"Jarvis"; q.valeur = L"Dis « Hey Jarvis »"; break;
                case kAccueil: q.nom = L"Accueil"; break; case kImages: q.nom = L"Images ajoutées"; q.valeur = L"Indisponible"; break; case kLumieres: q.nom = L"Lumières par IA"; q.valeur = L"Indisponible"; break; case kHdrIa: q.nom = L"HDR par IA"; q.valeur = L"Indisponible"; break;
                default: q.nom = L"Retour au menu"; break;
                }
                i.lignes.push_back(q);
            }
            const int r = v[size_t(i.choix)]; if (eteint(r)) i.aide = aide(r, tvHdr_); else if (r == kSon) i.aide = !set_.locked ? L"Le plus rapide : pour la souris et les jeux." : set_.film ? L"Pour les films : grande réserve fixe, contre les coupures." : L"Le son et l'image avancent toujours ensemble.";
            if (measured) { swprintf_s(b, L"Image %.0f ms", s.tv.totalP50 / 10.); i.pied[0] = b; swprintf_s(b, L"Son %.0f ms", s.tv.audioTotal / 10.); i.pied[1] = b; swprintf_s(b, L"%.0f Mbit/s", s.mbps); i.pied[2] = b; } else i.pied[0] = L"Mesures en cours…";
        } else if (t < voix_.fin) { i.jarvis = true; i.dit = voix_.texte; i.etat = voix_.etat; i.niveau = voix_.niveau; }
        else if (t < capsuleUs_) { i.pause = true; i.titre = media_e_.titre; i.detail = media_e_.detail; i.lit = media_e_.lit; }
        if (t < hintUs_) i.note = hint_;
        else if (details_ && measured) { swprintf_s(b, L"%d x %d, %d Hz\nImage %.0f ms, son %.0f ms, %.0f Mbit/s\n%u arrêt(s), %u coupure(s) du son\nRéseau %.1f ms, %u paquets perdus, %u récupérés", s.w, s.h, set_.fps, s.tv.totalP50 / 10., s.tv.audioTotal / 10., s.mbps, s.tv.stalls, s.tv.underruns, s.tv.rtt / 10., s.tv.missing, s.tv.recovered); i.note = b; }
        return i;
    }
    // Le texte est dessiné ici, à part, pour ne jamais retarder une image.
    void panneaux() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); try {
            Feuilles f; { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring d(p); f.police(d.substr(0, d.find_last_of(L'\\')) + L"\\Inter.ttf"); }
            std::wstring avant = L"?"; for (; streaming_; Sleep(33)) { const int h = hauteur_; if (!h) continue; auto c = f.fais(vue(), h); std::wstring k = std::to_wstring(h); for (auto& x : c) k += x.nom + x.cle; if (k == avant) continue; avant = k; std::lock_guard<std::mutex> l(pm_); couches_ = std::move(c); ++version_; }
        } catch (const std::exception& e) { fail(e.what()); }
        CoUninitialize();
    }
    // Quatre blocages, chacun à moins de 10 minutes du précédent : la 4K est trop pour elle en ce moment. Une touche de la télécommande peut en causer un ou deux.
    void jam(const tvson::Report& x) {
        if (set_.film) return;   // en Film, la définition ne baisse jamais toute seule
        const int64_t t = nowUs(); const bool b = x.blocked != 0; if (b && !jammed_) { if (!jamUs_ || t - jamUs_ > 600000000) jams_ = 0; jamUs_ = t; const bool again = ++jams_ > 3;
            if (again && set_.h > 1440 && set_.kind != Settings::Speaker) { newW_ = 2560; newH_ = 1440; remake_ = true; { std::lock_guard<std::mutex> l(hm_); hint_ = L"La télé n'arrivait plus à suivre en 4K : passage en 1440p."; hintUs_ = t + 15000000; } std::lock_guard<std::mutex> l(sm_); st_.notice = "La télé n'arrivait plus à suivre en 4K : passage en 1440p. Arrête puis démarre pour revenir en 4K."; } }
        jammed_ = b;
    }
    void adapt(const tvson::Report& x) {
        jam(x); tvHdr_ = x.caps & 1; capsKnown_ = true;
        uint64_t sent, resent; { std::lock_guard<std::mutex> l(lm_); sent = link_.sec.stats().sent; resent = link_.sec.stats().resent; }
        const double loss = sent > lastSent_ ? double(resent - lastNack_) / double(sent - lastSent_ + 1) : 0; lastSent_ = sent; lastNack_ = resent;
        std::lock_guard<std::mutex> l(sm_); const int k = rate_.update({loss, x.rtt / 10., x.fill / 10., st_.mbps / set_.fps}, nowUs()); kbps_ = k; st_.tv = x; st_.kbps = k; st_.sent = sent; st_.resent = resent;
    }
    void fail(const std::string& e) { std::lock_guard<std::mutex> l(sm_); st_.error = e; }

    bool fast() const { return set_.phase && !set_.locked; }   // envoi calé sur l'affichage de la télé
    bool wantHdr() const { return set_.hdr && tvHdr_ && !hdrOff_; }
    void videoLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); timeBeginPeriod(1);
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);   // pas de veille automatique pendant qu'on regarde
        { VirtualDisplay vd; try {
            if (set_.kind == Settings::Extend) for (int hz : {fast() ? 240 : 60, fast() ? 120 : 60, 60}) try { vd.open(set_.w, set_.h, hz); break; } catch (const std::exception&) { if (hz == 60) throw; }   // plus l'écran virtuel est rapide, plus l'image prise est récente
            // HDR demandé : attendre que la télé dise si elle l'accepte. Sinon elle ouvrirait son décodeur en image normale, puis tout de suite en HDR.
            for (int64_t up = 0; set_.hdr && streaming_ && !capsKnown_; Sleep(10)) { if (!up_) up = 0; else if (!up) up = nowUs(); else if (nowUs() - up > 1500000) break; }
            while (streaming_) { if (remake_.exchange(false) && newW_) { set_.w = newW_; set_.h = newH_; if (set_.kind == Settings::Extend) vd.resize(set_.w, set_.h); } try { vd.ensure(); { std::lock_guard<std::mutex> l(sm_); st_.screen = vd.device(); } session(vd.device()); } catch (const Encoder::NoHdr&) { hdrOff_ = true; continue; } catch (const std::exception& e) { fail(e.what()); } for (int i = 0; i < 30 && streaming_; ++i) Sleep(10); }   // verrouillage, changement de mode, UAC : on reprend
        } catch (const std::exception& e) { fail(e.what()); } }
        SetThreadExecutionState(ES_CONTINUOUS); timeEndPeriod(1); CoUninitialize();
    }
    void session(std::wstring dev) {
        if (dev.empty() && !set_.pattern) for (auto& s : screens()) if (s.primary) dev = s.device;
        const bool hdr = wantHdr(); Capture cap; if (set_.pattern) { UINT a = 0; cap.synthetic(a, set_.w, set_.h, hdr); } else cap.open(dev, hdr); Encoder enc; int drawn = 0; std::atomic<uint32_t> lastOut{UINT32_MAX}; int64_t encSum = 0, ageSum = 0, bytes = 0, n = 0, statAt = nowUs();
        int w = set_.w, h = set_.h; if (set_.kind == Settings::Mirror && cap.h < h) { h = cap.h & ~1; w = (h * 16 / 9) & ~1; }
        std::mutex om; int64_t inAt = 0, outAt = 0;
        enc.openBest(cap, w, h, set_.fps, kbps_, set_.nvidia, [&](const Encoded& e) {
            const uint32_t id = frameId_++; const int64_t t = nowUs(); int k = 0; const int64_t t0 = t;
            if (up_) tvson::splitVideo(id, e.captureUs, e.key, e.data, e.size, [&](const tvson::Bytes& b) { if (muteVideo) return; say(b); if (++k % 16 == 0) while (nowUs() - t0 < k * 1400ll * 8 / 500) YieldProcessor(); });   // étalé à 500 Mbit/s
            lastOut = id; ++framesOut_; if (outAt) longest(gapOut_, t - outAt); outAt = t; std::lock_guard<std::mutex> l(om); encSum += t - e.startUs; ageSum += e.startUs - e.captureUs; bytes += int64_t(e.size); ++n;
        });
        { std::lock_guard<std::mutex> l(cm_); cfg_ = base(); cfg_.codec = enc.hevc ? 0 : 1; cfg_.w = uint16_t(enc.w); cfg_.h = uint16_t(enc.h); if (cap.hdr) { cfg_.hdr = true; cfg_.maxNits = uint16_t(cap.light.maxNits); cfg_.minNits = uint16_t(cap.light.minNits * 10000); cfg_.maxCll = uint16_t(cap.light.maxCll); cfg_.maxFall = uint16_t(cap.light.maxFall); } cfg_.gen = ++gen_; }
        { std::lock_guard<std::mutex> l(sm_); st_.encoder = enc.name + (cap.hdr ? " (HEVC HDR10)" : enc.hevc ? " (HEVC)" : " (H.264)"); st_.hdr = cap.hdr; st_.gpu = cap.gpu; st_.w = enc.w; st_.h = enc.h; st_.error.clear(); }
        keyWanted_ = true; int64_t period = 1000000 / set_.fps, due = nowUs(), stamp = 0, markAt = 0; double exact = double(due), step = 1e6 / set_.fps; shift_ = 0; tvPeriodNs_ = 0;
        // Les départs restent sur la grille de la télé, même après un écran immobile.
        auto later = [&] { if (!fast()) { due = std::max(due + period, nowUs() - period / 2); return; } exact += double(shift_.exchange(0)); if (set_.fps == 60 && tvPeriodNs_) step = double(tvPeriodNs_) / 1000; period = int64_t(step); exact += step; const double t = double(nowUs()); while (exact < t - step / 2) exact += step; due = int64_t(exact); };
        int refine = 0, rate = kbps_; bool pending = false, any = false;
        int seen = -1; pcHdr_ = cap.able; hauteur_ = set_.pattern ? 0 : cap.h;
        while (streaming_) {
            if (seen != version_) { std::lock_guard<std::mutex> l(pm_); seen = version_; cap.panels(couches_); }
            int64_t t = nowUs(), c = 0; const UINT ms = UINT(std::max<int64_t>(0, std::min<int64_t>(period, pending ? due - t : period)) / 1000);
            if (fast() && !set_.pattern && !pending && any && due - t > 3500) { Sleep(DWORD((due - t - 2500) / 1000)); continue; }   // Windows garde la dernière image pour nous : inutile de copier les intermédiaires
            auto g = Capture::Got::Same; if (set_.pattern) { if (!up_ || (set_.ramp && nowUs() - upAt_ < 400000)) { Sleep(5); due = nowUs(); exact = double(due); continue; } while (nowUs() < due) Sleep(1); cap.paint(drawn++); c = nowUs(); g = Capture::Got::New; } else g = cap.next(ms, c); if (g == Capture::Got::Lost || enc.failed() || remake_ || hdr != wantHdr()) break;
            if (g == Capture::Got::New) { pending = any = true; stamp = c; refine = 12; if (inAt) longest(gapIn_, c - inAt); inAt = c; }
            t = nowUs(); if (!any || !up_ || (set_.ramp && t - upAt_ < 400000)) continue;   // la liaison s'échauffe avant la première image
            if (rate != kbps_) { rate = kbps_; enc.bitrate(rate); }
            const bool key = keyWanted_ && t - lastKey_ > 250000;
            if (t < due) { if (pending && due - t < 1500) { while (nowUs() < due) YieldProcessor(); int64_t c2 = 0; if (fast() && !set_.pattern && cap.next(0, c2) == Capture::Got::New) stamp = inAt = c2; } else continue; }
            if (pending || key || refine > 0) {   // une image immobile est renvoyée quelques fois pour s'affiner
                if (key) { keyWanted_ = false; lastKey_ = t; }
                if (!pending) { --refine; stamp = t; }
                if (enc.encode(stamp, key, int(period / 1000))) pending = false; else if (key) keyWanted_ = true;
                later();
            } else if (t - markAt > 15000 && lastOut != UINT32_MAX && enc.idle()) { markAt = t; say(tvson::videoMark(lastOut, t - 1000)); }
            if (t - statAt > 1000000) { std::lock_guard<std::mutex> l(om); std::lock_guard<std::mutex> k(sm_); st_.encodeMs = n ? double(encSum) / double(n) / 1000 : 0; st_.ageMs = n ? double(ageSum) / double(n) / 1000 : 0; st_.mbps = double(bytes) * 8 / double(t - statAt); encSum = ageSum = bytes = n = 0; statAt = t; }
        }
        enc.close();
    }

public:
    std::atomic<bool> byTv{false}, jarvisLa{false}; std::atomic<int> souhait{-1};   // souhait : mode demandé depuis la télé
    // Bandeau de Jarvis : il se ferme seul après 10 s sans nouvelle. Rend vrai si la personne a appuyé sur Retour.
    bool jarvis(const std::wstring& etat, const std::wstring& texte, float niveau, bool ouvert) { std::lock_guard<std::mutex> l(hm_); const bool a = voix_.annule; if (a || !ouvert) { voix_ = {}; return a; } voix_.etat = etat; voix_.texte = texte; voix_.niveau = niveau; voix_.fin = nowUs() + 10000000; return false; }
private:
    Settings set_; tvson::Udp udp_; tvson::Peer tv_; tvson::PcLink link_; tvson::Key psk_{}; std::mutex lm_, sm_, cm_; EngineStatus st_; tvson::StreamConfig cfg_; SoundCapture sound_; std::thread net_, video_;
    std::mutex hm_; bool details_ = false, jammed_ = false; std::wstring hint_; int64_t hintUs_ = 0, jamUs_ = 0, menuUs_ = 0; int jams_ = 0; int rang_ = 0; bool effets_ = false; int64_t capsuleUs_ = 0; Media::Etat media_e_; struct Voix { std::wstring etat, texte; float niveau = 0; int64_t fin = 0; bool annule = false; } voix_; static constexpr int64_t kMenuUs = 15000000;
    tvson::Home home_, wishHome_; bool wish_ = false; std::atomic<bool> idle_{false};
    std::thread ui_; std::mutex pm_; std::vector<Couche> couches_; std::atomic<int> version_{0}, hauteur_{0}; std::atomic<bool> pcHdr_{false}; Media media_;
    static void longest(std::atomic<int64_t>& a, int64_t v) { int64_t o = a; while (v > o && !a.compare_exchange_weak(o, v)) {} }
    std::atomic<uint64_t> framesOut_{0}; std::atomic<int64_t> gapIn_{0}, gapOut_{0};
    std::atomic<bool> tvHdr_{false}, capsKnown_{false}, hdrOff_{false}; std::atomic<bool> st_away_{false}, remake_{false}; std::atomic<int> newW_{0}, newH_{0};
    std::atomic<bool> run_{false}, streaming_{false}, up_{false}, keyWanted_{false}, heard_{false}; std::atomic<int> kbps_{0}, shift_{0}; std::atomic<uint32_t> tvPeriodNs_{0}; std::atomic<uint32_t> tvGen_{0}, frameId_{0}; uint32_t gen_ = 0; uint64_t lastSent_ = 0, lastNack_ = 0, fillSent_ = 0; int64_t fillAt_ = 0, creditAt_ = 0; std::atomic<int64_t> upAt_{0}; std::atomic<bool> ready_{false}; bool told_ = false, warm_ = false; int64_t linkAt_ = 0; static constexpr int64_t kWait = 3000000; double fillDue_ = 0, credit_ = 0; int64_t lastKey_ = 0; tvson::RateControl rate_;
};
