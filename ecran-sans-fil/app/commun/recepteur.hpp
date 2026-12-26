// Cœur du récepteur, commun à la télé et aux tests sur PC. Un seul fil appelle tout, sauf render()
// qui est le rappel audio. Le décodeur et la sortie son sont derrière des interfaces remplaçables.
#pragma once
#include "horloge.hpp"
#include "messages.hpp"
#include "phase.hpp"
#include "sortie.hpp"
#include "synchro.hpp"
#include "udp.hpp"
#include <memory>
#include <mutex>

namespace tvson {
class VideoDecoder {   // remplaçable : MediaCodec aujourd'hui, un autre moteur demain
public:
    virtual ~VideoDecoder() = default;
    virtual void hdr10(const uint8_t*) {}   // données HDR10 de la prochaine ouverture, 25 octets (CTA-861.3), ou nullptr en image normale
    virtual bool configure(int codec, int w, int h, int fps) = 0;
    virtual bool feed(uint32_t id, const Bytes& data, bool key) = 0;     // false : occupé, réessayer
    virtual bool output(uint32_t& id) = 0;                               // image décodée, gardée par le décodeur
    virtual void show(uint32_t id, int64_t atUs) = 0;                    // horloge locale
    virtual void drop(uint32_t id) = 0;
    virtual bool rendered(uint32_t&, int64_t&) { return false; }         // heure réelle d'affichage, si connue
    virtual int64_t expectedAt(int64_t) { return 0; }                    // heure prévue par le système pour une image remise à cet instant, 0 si inconnue
    virtual int wakeFd() const { return -1; }                            // devient lisible dès qu'une image est décodée
    virtual bool failed() const = 0;
    virtual void close() = 0;
};
inline uint16_t tenth(int64_t us) { return uint16_t(us < 0 ? 0 : us > 6500000 ? 65000 : us / 100); }
struct Window {   // derniers temps mesurés
    std::vector<int64_t> v; size_t n = 0, cap = 240; void add(int64_t x) { if (v.size() < cap) v.push_back(x); else v[n++ % cap] = x; }
    int64_t at(double q) const { if (v.empty()) return 0; auto c = v; const size_t k = size_t(double(c.size() - 1) * q); std::nth_element(c.begin(), c.begin() + long(k), c.end()); return c[k]; } void clear() { v.clear(); n = 0; }
};

class Receiver {
public:
    std::atomic<int> caps{0};   // voir Report::caps, rempli par l'appli
    struct Status { bool connected = false; int pairing = 0; std::string code, pc; int blocked = 0; bool waiting = false, lost = false; int64_t silentUs = 0, soundLostUs = 0; bool noSound = false, flowing = false; StreamConfig cfg; Report report; bool configured = false; Home home; int64_t homeAt = 0; };
    TvLink link;
    std::function<void(const Key&)> onNewKey;

    Receiver(VideoDecoder& v, AudioOut& a) : dec_(v), out_(a) {}
    ~Receiver() { teardown(); }
    bool open(uint16_t port = kPort, bool loopback = false) { return udp_.open(port, false, loopback); }
    void userAccept() { cmd_ = 1; }
    void userRefuse() { cmd_ = 2; }
    void userStop() { cmd_ = 3; }
    void userNoSound() { cmd_ = 5; }   // son perdu en mode verrouillé : continuer sans lui
    void userLeave() { cmd_ = 4; }   // appli quittée ou télé en veille : le PC attendra le retour
    enum Ask { Nothing, NewSurface, NewView };
    enum Hint { Ok = 1, Back, SoundGone, Left, Right, Up, Down };
    // Rien n'est dessiné par-dessus une vidéo qui défile : sur certaines télés, cela arrête tout l'affichage. Le PC l'écrit dans l'image.
    void hint(Hint h) { cmd_ = 10 + int(h); }
    void wish(const Home& h) { std::lock_guard<std::mutex> l(sm_); wish_ = h; wishes_ = 3; }   // choix fait sur l'accueil
    // Une demande vieille n'est plus bonne : si l'écran de la télé était arrêté, l'utilisateur a pu quitter l'appli entre-temps.
    Ask takeAsk(int64_t t) { const int a = ask_.exchange(0); return t - askAt_ < 1500000 ? Ask(a) : Nothing; }   // ce que l'écran doit faire pour débloquer l'image
    // La surface disparaît ou revient (fil du récepteur) : la liaison avec le PC reste ouverte.
    void detach() { teardown(); held_ = true; }
    void attach() { held_ = false; if (link.sec.up() && cfg_.gen) { configure(StreamConfig(cfg_)); say(Bytes{kKeyRequest}); } }
    // Compteurs pour le journal, lisibles depuis un autre fil.
    struct Trace { std::atomic<uint32_t> packets{0}, frames{0}, fed{0}, decoded{0}, handed{0}, rendered{0}, dropped{0}, resets{0}; std::atomic<int> silenceMs{0}, stage{0}, gate{0}, inside{0}; std::atomic<int64_t> beat{0}; } trace;
    int soundStops_ = 0;
    int soundRepairs() const { return out_.repairs; }
    void testSound(int ms) { out_.testStall = ms; }   // essais : service son bloqué ms, puis perdu
    Status status() { std::lock_guard<std::mutex> l(sm_); return st_; }
    void render(int16_t* o, int n) { player_->render(o, n); const float g = gain_.load(std::memory_order_relaxed); if (g == 1 && gainNow_ == 1) return; for (int i = 0; i < n; ++i) { gainNow_ += std::max(-0.0005f, std::min(0.0005f, g - gainNow_)); for (int k = 0; k < kChannels; ++k) o[i * kChannels + k] = int16_t(float(o[i * kChannels + k]) * gainNow_); } }   // en pente douce : pas de claquement

    // Un tour : reçoit ce qui est arrivé (attente maximale waitMs), puis fait avancer le reste.
    void step(int64_t (*clock)(), int waitMs) {
        auto reply = [this](const uint8_t* d, size_t n) { udp_.send(from_, d, n); };
        if (udp_.wait(waitMs, dec_.wakeFd())) for (int i = 0; i < 64; ++i) {
            const int n = udp_.receive(buf_, sizeof buf_, from_); if (n <= 0 || !isLocal(from_)) break;
            const int64_t t = clock();
            if (lastArr_ && t - lastArr_ > 12000) { ++gaps_; gapsAll_ += t - lastArr_ > 40000; gapMax_ = std::max(gapMax_, t - lastArr_); } if (lastArr_ && t - lastArr_ > trace.silenceMs * 1000ll) trace.silenceMs = int((t - lastArr_) / 1000); lastArr_ = t; ++packets_; ++trace.packets;
            if (link.receive(buf_, size_t(n), t, plain_, reply)) { peer_ = from_; message(plain_, t); }
            if (link.justConnected()) { peer_ = from_; teardown(); clock_ = ClockEstimator(); nextPing_ = 0; pings_ = 0; cfg_ = StreamConfig(); stage_ = blocked_ = 0; if (quit_) { quit_ = false; for (int k = 0; k < 3; ++k) say(Bytes{kByeTv, 0}); link.sec.stop(); break; } }   // arrêté sur la télé pendant une coupure : le dire au PC dès son retour
            if (!udp_.wait(0)) break;
        }
        const int64_t t = clock(); trace.beat = t; trace.stage = stage_; trace.gate = gate_; trace.inside = int(info_.size()); trace.dropped = dropped_;
        { std::lock_guard<std::mutex> l(sm_); if (wishes_ && link.sec.up()) { --wishes_; say(encode(kWish, wish_)); } else wishes_ = 0; }
        const int c = cmd_.exchange(0); if (c > 10 && link.sec.up()) say(Bytes{kHint, uint8_t(c - 10)}); if (c == 5) { if (soundLost_) { noSound_ = true; out_.follow(true); } } else if (c == 3 && !link.sec.up() && had_) quit_ = true; if (c == 3 || c == 4) had_ = false; if (c == 1) link.accept(reply); else if (c == 2) link.refuse(); else if ((c == 3 || c == 4) && link.sec.up()) { say(Bytes{kByeTv, uint8_t(c == 4)}); link.sec.stop(); teardown(); }
        Key k; if (link.takeNewKey(k) && onNewKey) onNewKey(k);
        if (link.sec.up() && t - link.sec.lastRxUs() > 4000000) { link.sec.stop(); teardown(); }
        if (link.sec.up()) tick(t, clock);
        if (t - lastStatus_ > 100000) { lastStatus_ = t; std::lock_guard<std::mutex> l(sm_); st_.connected = link.sec.up(); if (!st_.connected || t - st_.homeAt > 5000000) st_.homeAt = 0; st_.pairing = int(link.pairing()); st_.code = link.code(); st_.pc = link.pcName(); st_.cfg = cfg_; st_.report = rep_; st_.configured = live_; st_.blocked = blocked_; st_.waiting = gate_ && !gateAgain_; st_.soundLostUs = soundLost_ ? t - soundLost_ : 0; st_.noSound = noSound_; st_.flowing = live_ && shownAt_ && t - shownAt_ < 600000; if (live_) had_ = true; st_.lost = had_ && !live_; st_.silentUs = link.sec.up() ? t - link.sec.lastRxUs() : 0; }
    }

private:
    enum Verb { None, Show, Skip };
    struct Info { int64_t cap = 0, first = 0, ready = 0, fed = 0, done = 0, at = 0; Verb verb = None; };

    void say(const Bytes& b) { link.sec.send(b, [this](const uint8_t* d, size_t n) { udp_.send(peer_, d, n); }); }
    void message(const Bytes& p, int64_t t) {
        if (p.empty()) return;
        Reader r{p.data() + 1, p.size() - 1};
        switch (p[0]) {
        case kVideo: if (live_ && cfg_.video) as_.packet(r, t); break;
        case kVideoMark: if (live_ && cfg_.video) { const uint32_t id = r.get<uint32_t>(); const int64_t c = r.get<int64_t>(); if (r.ok) as_.mark(id, c); } break;
        case kAudio: { Block b; if (live_ && cfg_.audio && audioFrom(r, b)) { if (firstCap_ == INT64_MIN) firstCap_ = b.captureUs; player_->put(b); } break; }
        case kPong: { const int64_t t0 = r.get<int64_t>(), t1 = r.get<int64_t>(), t2 = r.get<int64_t>(); if (r.ok) { clock_.exchange(t0, t1, t2, t); rtt_.add(t - t0 - (t2 - t1)); } break; }
        case kConfig: { StreamConfig c; if (decode(r, c)) configure(c); break; }
        case kHome: { Home h; if (decode(r, h)) { std::lock_guard<std::mutex> l(sm_); st_.home = h; st_.homeAt = t; } break; }
        case kBye: had_ = false; link.sec.stop(); teardown(); break;   // arrêt voulu ; sans lui, c'est une coupure
        default: break;
        }
    }
    void configure(const StreamConfig& c) {
        ++trace.resets;
        if (held_) { cfg_ = c; return; }
        const StreamConfig o = cfg_; cfg_ = c; gain_ = float(std::pow(std::min<int>(c.volume, 100) / 100.0, 1.3));   // encore audible en bas : 20 % donne -18 dB
        if (live_ && o.video == c.video && o.audio == c.audio && o.locked == c.locked && o.codec == c.codec && o.w == c.w && o.h == c.h && o.fps == c.fps && o.reserveMs == c.reserveMs && o.film == c.film && o.offsetMs == c.offsetMs && o.hdr == c.hdr) return;
        const bool light = live_ && c.video && c.audio && o.video && o.audio && videoOk_ && audioOk_ && !dec_.failed() && o.codec == c.codec && o.w == c.w && o.h == c.h && o.fps == c.fps && o.hdr == c.hdr;   // seul le réglage du son et de l'image change
        const uint32_t g = c.gen; if (!light) teardown(); cfg_.gen = g; live_ = true;
        locked_ = c.locked && c.video && c.audio;
        Config k; k.targetUs = c.reserveMs ? c.reserveMs * 1000ll + (c.film ? 130000 : 0) : 180000; k.lowWaterUs = std::min<int64_t>(92000, k.targetUs - 5000); k.drainUs = 85000; k.fresh = true; k.speedGain = 0.15e-6; auto_ = !c.reserveMs; margin_ = 8000; reach_ = 40000; floor_ = kFloor; outLag_.clear(); clearDips(); k.offsetUs = c.offsetMs * 1000ll; k.periodUs = 1000000 / 60;
        syncCfg_ = k; if (light) { resync(); return; }
        sync_ = std::make_unique<Synchronizer>(Mode::Locked, k); gate(false); lastOut_ = 0; under_ = 0; fastAt_ = 0;
        player_ = std::make_unique<Player>(locked_ ? Player::Drive::External : Player::Drive::Speaker, 40);
        soundLost_ = 0; noSound_ = false; out_.follow(!locked_);
        if (c.audio) audioOk_ = out_.open([this](int16_t* p, int n) { render(p, n); });
        if (c.video) { uint8_t m[25]{}; const uint16_t k[12] = {34000, 16000, 13250, 34500, 7500, 3000, 15635, 16450, c.maxNits, c.minNits, c.maxCll, c.maxFall}; for (int i = 0; i < 12; ++i) { m[1 + 2 * i] = uint8_t(k[i]); m[2 + 2 * i] = uint8_t(k[i] >> 8); } dec_.hdr10(c.hdr ? m : nullptr); }
        if (c.video) videoOk_ = dec_.configure(c.codec, c.w, c.h, c.fps);
        lastReport_ = 0;   // dire tout de suite au PC que tout est ouvert
    }
    // Rapide, Verrouillés et Film : même décodeur, même flux. Seuls la réserve et le son repartent, avec l'image, du présent.
    void resync() {
        out_.close(); player_ = std::make_unique<Player>(locked_ ? Player::Drive::External : Player::Drive::Speaker, 40); firstCap_ = INT64_MIN; gapSince_ = 0; soundLost_ = 0; noSound_ = false; under_ = 0; fastAt_ = 0; heardAt_ = 0;
        out_.follow(!locked_); audioOk_ = out_.open([this](int16_t* p, int n) { render(p, n); });
        total_.clear(); aTotal_.clear(); hold_.clear(); show_.clear(); err_ = 0; avgErr_ = 0; phase_ = PhaseLock(); shownCap_.clear();
        sync_ = std::make_unique<Synchronizer>(Mode::Locked, syncCfg_);
        if (locked_) { gate(true); quick_ = true; } else { gate_ = false; for (auto it = info_.begin(); it != info_.end();) if (it->second.done) { dec_.drop(it->first); ++dropped_; it = info_.erase(it); } else { it->second.verb = None; ++it; } }
        lastReport_ = 0;
    }
    void teardown() {
        if (audioOk_) out_.close();
        if (videoOk_) dec_.close();
        audioOk_ = videoOk_ = live_ = false; as_ = Assembler(); wait_.clear(); info_.clear(); gate_ = false; firstCap_ = INT64_MIN; gapSince_ = 0; decT_.clear(); total_.clear(); reachT_.clear(); fill_.clear(); hold_.clear(); show_.clear(); aTotal_.clear(); err_ = 0; shown_ = dropped_ = 0; sync_.reset(); avgErr_ = 0; phase_ = PhaseLock(); shownCap_.clear();
    }
    void tick(int64_t t, int64_t (*clock)()) {
        if (t >= nextPing_) { nextPing_ = t + (pings_++ < 20 ? 30000 : 200000); Bytes b{kPing}; put(b, t); say(b); }
        const auto w = link.sec.wanted(t, std::max<int64_t>(rtt_.at(0.5), 2000), locked_ ? 500000 : 200000);
        if (!w.empty()) { Bytes n{kNack}; for (uint32_t c : w) put(n, c); say(n); }
        if (live_ && locked_) soundWatch(t);
        if (live_) { if (cfg_.audio) audio(t); if (cfg_.video) video(t, clock); if (locked_) locked(t); }
        // Image arrivée trop longtemps après le son : la réserve de son est pleine et n'avance plus. On repart ensemble du présent.
        if (live_ && locked_ && !soundLost_ && sync_->state() != State::Playing && player_->hasAny() && int64_t(player_->newest()) - player_->readFrame() / kBlock > 400) { gate(true); ++restarts_; }
        // Après une interruption, le retard accumulé ne partirait qu'en plusieurs minutes : on repart ensemble du présent, en gardant la marge apprise.
        if (live_ && late_) { late_ = false; lastCatch_ = t; gate(true); ++restarts_; }
        if (live_ && cfg_.audio && (!audioOk_ || out_.failed()) && t - lastFix_ > 1000000) { lastFix_ = t; StreamConfig c = cfg_; live_ = false; configure(c); }
        if (t - lastReport_ > 500000) { lastReport_ = t; report(); }
    }
    // Mode verrouillé : plus de son, plus d'image. Les deux repartent ensemble, sauf si l'utilisateur choisit de continuer sans son.
    void soundWatch(int64_t t) {
        if (noSound_) { if (out_.sounding()) { noSound_ = false; soundLost_ = 0; out_.follow(false); renew(t); } else if (soundLost_) { soundLost_ = 0; renew(t); } return; }
        const int64_t s = out_.stalledUs();
        if (s && !soundLost_) { soundLost_ = t - s; ++soundStops_; gate(true); }
        else if (!s && soundLost_) { soundLost_ = 0; renew(t); }
    }
    // La réserve de son s'est remplie de vieux son pendant l'arrêt : on en prend une neuve et on repart ensemble du présent.
    void renew(int64_t t) {
        out_.close(); player_ = std::make_unique<Player>(Player::Drive::External, 40); firstCap_ = INT64_MIN; gapSince_ = 0; outLag_.clear();
        out_.open([this](int16_t* p, int n) { render(p, n); }); gate(true); calmAt_ = t;
    }
    void audio(int64_t t) {
        Player& p = *player_;
        if (p.hasAny() && p.newest() > p.firstMissing()) {
            if (!gapSince_ || gapAt_ != p.firstMissing()) { gapSince_ = t; gapAt_ = p.firstMissing(); }
            if (locked_ ? t - gapSince_ > 450000 : (p.reserveMs() < 12 || t - gapSince_ > 200000)) while (!p.has(p.firstMissing()) && p.newest() > p.firstMissing()) p.giveUp(p.firstMissing());
        } else gapSince_ = 0;
        if (!locked_) tuneFast(t);
        int64_t f, at, cap;
        if (t - lastStamp_ > 20000 && audioOk_ && out_.timestamp(f, at)) {
            lastStamp_ = t; outLag_.add((p.outFrames() - f) * 1000000 / kRate - (t - at));   // son déjà remis à la sortie, pas encore entendu
            if (p.captureAt(f, &cap)) { if (locked_ && sync_) { avgErr_ = sync_->positionUs(at) - cap; sync_->audioClock(cap, at); } if (clock_.ready()) aTotal_.add(clock_.toRemote(at) - cap); heardCap_ = cap; heardAt_ = at; }
        }
    }
    void video(int64_t t, int64_t (*clock)()) {
        if (!videoOk_ || dec_.failed()) { if (t - lastFix_ > 500000) { lastFix_ = t; if (cfg_.hdr && fails_ >= 1) hdrRefused_ = true;   // le PC repassera en image normale
            if (++fails_ > 3 && t - lastUnblock_ > 1000000) { fails_ = 0; stage_ = std::max(stage_, 1); unblock(t); } else { StreamConfig c = cfg_; live_ = false; configure(c); say(Bytes{kKeyRequest}); } } return; } if (outs_ > 5) fails_ = 0;
        Frame f;
        while (as_.pop(f, t, locked_ ? 450000 : 100000)) {
            ++trace.frames; Info& i = info_[f.id]; i.cap = f.captureUs; i.first = f.firstUs; i.ready = f.readyUs;
            if (gate_) { i.verb = Show; i.at = INT64_MAX; if (!gateVideo_) gateVideo_ = t; }   // décodée pour échauffer la chaîne, pas encore montrée
            else if (locked_) { if (!sync_->frameReady({f.id, f.captureUs, f.readyUs})) i.verb = Skip; }
            wait_.push_back(std::move(f));
        }
        if (as_.needKey() && t - lastKey_ > 150000) { lastKey_ = t; say(Bytes{kKeyRequest}); }
        // En mode verrouillé, une image n'est décodée qu'après sa décision ; l'ordre du flux est toujours respecté.
        bool full = false;
        while (!wait_.empty()) { Info& i = info_[wait_.front().id]; if (locked_ && i.verb == None) break; if (!dec_.feed(wait_.front().id, wait_.front().data, wait_.front().key)) { full = true; break; } i.fed = clock(); ++trace.fed; wait_.pop_front(); }
        if (!locked_ && wait_.size() > 30) { wait_.clear(); as_ = Assembler(); for (auto it = info_.begin(); it != info_.end();) it->second.fed ? ++it : it = info_.erase(it); }   // décodeur dépassé : repartir d'une image clé
        uint32_t id; std::vector<uint32_t> ready;
        while (dec_.output(id)) {
            const int64_t now = clock(); lastOut_ = now; ++trace.decoded; auto it = info_.find(id); if (it == info_.end()) { dec_.drop(id); continue; }
            Info& i = it->second; i.done = now; decT_.add(now - i.fed); hold_.add(i.fed - i.ready); fill_.add(i.ready - i.first); if (clock_.ready()) reachT_.add(clock_.toRemote(i.first) - i.cap);
            if (i.verb == Skip) { dec_.drop(id); ++dropped_; info_.erase(it); }
            else if (gate_) { for (auto k = info_.begin(); k != it;) if (k->second.done) { dec_.drop(k->first); k = info_.erase(k); } else ++k; }   // ne garder que la plus récente
            else if (locked_) sync_->frameDecoded(id, now);
            else ready.push_back(id);
        }
        for (size_t k = 0; k < ready.size(); ++k) {   // mode rapide : la plus récente tout de suite
            Info i = info_[ready[k]]; if (k + 1 < ready.size()) { dec_.drop(ready[k]); ++dropped_; info_.erase(ready[k]); continue; }
            present(ready[k], i, clock());
        }
        watch(t, full);
        if (realTime_ && t - lastReal_ > 1000000) realTime_ = false;   // certains décodeurs cessent d'annoncer l'affichage
        int64_t at; while (dec_.rendered(id, at)) { ++trace.rendered; if (planned_) continue; realTime_ = true; lastReal_ = clock(); auto c = shownCap_.find(id); if (c != shownCap_.end()) { measured(c->second.cap, at); if (!locked_) phase_.add(c->second.handed, at); shownCap_.erase(shownCap_.begin(), std::next(c)); } }
    }
    // Des images entrent dans le décodeur mais rien n'en sort : l'affichage de la télé est bloqué.
    // Une image seule peut attendre la suivante, il en faut donc plusieurs.
    void watch(int64_t t, bool full) {
        int in = 0; int64_t oldest = t; for (auto& i : info_) if (i.second.fed && !i.second.done) { ++in; oldest = std::min(oldest, i.second.fed); }
        if (full) { if (!fullAt_) fullAt_ = t; } else fullAt_ = 0;
        // En passant en HDR, la télé change de mode d'image et peut figer la surface après quelques images. Vu une fois : rouvrir le décodeur n'y fait rien, une surface neuve oui.
        const bool hdr = cfg_.hdr && outs_ < 120; const int64_t wait = hdr ? 600000 : 1000000;
        if (!((in >= 3 && t - oldest > wait) || (fullAt_ && t - fullAt_ > wait)) || t - lastOut_ < wait || t - lastUnblock_ < 1000000) return;
        if (hdr) stage_ = std::max(stage_, 1);
        unblock(t);
    }
    // Du plus léger au plus fort : décodeur, surface, réouverture de l'appli, puis message à l'écran.
    void unblock(int64_t t) {
        if (stage_ >= 4 && t - lastUnblock_ < 5000000) return;
        lastUnblock_ = t; fullAt_ = 0; outs_ = 0; ++unblocks_; stage_ = std::min(stage_ + 1, 4); blocked_ = stage_ >= 4 ? 2 : 1;
        if (stage_ == 2 || stage_ == 3) { askAt_ = t; ask_ = stage_ == 2 ? NewSurface : NewView; }
        else { StreamConfig c = cfg_; live_ = false; configure(c); say(Bytes{kKeyRequest}); }
        lastReport_ = 0;
    }
    // Avant de partir (ou de repartir) ensemble, laisser la liaison et le décodeur se stabiliser.
    void gate(bool again) {
        gate_ = locked_; gateVideo_ = 0; calmAt_ = 0; gateAgain_ = again; quick_ = false; gateSkip_ = 0; if (!locked_ || !again) return;
        player_->play(false); player_->speed(1.0); const int64_t lat = sync_->startLatencyUs(); syncCfg_.startLatencyUs = std::max<int64_t>(20000, std::min<int64_t>(lat, 400000)); sync_ = std::make_unique<Synchronizer>(Mode::Locked, syncCfg_); stallsSeen_ = 0; clearDips();
        uint32_t last = 0; bool any = false; for (auto& i : info_) if (i.second.done) { last = i.first; any = true; }
        for (auto it = info_.begin(); it != info_.end();) { Info& i = it->second; if (i.done && any && it->first != last) { dec_.drop(it->first); it = info_.erase(it); continue; } i.verb = Show; i.at = INT64_MAX; ++it; }
    }
    // Vrai quand le départ est possible. Le son attend en silence, calé sur le présent.
    bool gateOpen(int64_t t) {
        Player& p = *player_; const uint64_t miss = link.sec.stats().missing;
        if (miss != gateMiss_ || gapSeen_ != gapsAll_) { gateMiss_ = miss; gapSeen_ = gapsAll_; calmAt_ = t; }
        if (p.hasAny() && t - gateSkip_ > 20000 && p.firstMissing() > 40) { gateSkip_ = t; const uint32_t i = p.firstMissing() - 40; if (p.has(i)) { p.skipTo(p.captureOf(i)); firstCap_ = p.captureOf(i); } }
        if (soundLost_) return false;
        if (!gateVideo_ || firstCap_ == INT64_MIN || info_.empty()) return false;
        const int64_t since = t - gateVideo_;
        // Au début, le Wi-Fi de certaines télés se fige près de 100 ms par seconde : il faut voir passer plus d'une seconde calme.
        if (since < (quick_ ? 700000 : 5000000) && (since < (gateAgain_ ? 100000 : 1200000) || t - calmAt_ < (gateAgain_ ? 100000 : 1200000) || outLag_.v.size() < 10)) return false;
        gate_ = false; gateEnd_ = t; if ((auto_ || cfg_.film) && outLag_.v.size() >= 10) { const int64_t lag = outLag_.at(0.95); sync_->setReserve(lag + (cfg_.film ? cfg_.reserveMs * 1000ll : ahead()), lag + 3000); }   // Film : choisi ici, plus jamais changé ensuite
        for (auto& i : info_) if (!sync_->frameReady({i.first, i.second.cap, i.second.ready})) i.second.verb = Skip;
        return true;
    }
    void locked(int64_t t) {
        if (gate_ && !gateOpen(t)) return;
        Synchronizer& s = *sync_; Player& p = *player_;
        if (as_.untilUs() != INT64_MIN) s.videoUntil(as_.untilUs());
        if (firstCap_ != INT64_MIN && p.firstMissing() > 0 && p.has(p.firstMissing() - 1)) s.audioUntil(firstCap_, p.captureOf(p.firstMissing() - 1) + kBlockUs);
        s.setDecodeLead(decT_.v.size() < 10 ? 25000 : decT_.at(0.99) + 4000);
        if (auto_) tune(t);
        Step q; s.poll(t, q);
        if (q.pauseAudio) p.play(false);
        if (q.skip) p.skipTo(q.skipToUs);
        if (q.setSpeed) p.speed(q.speed);
        if (q.startAudio) p.play(true);
        for (int k = 0; k < q.count; ++k) {
            const Decision& d = q.frames[k]; auto it = info_.find(uint32_t(d.id));
            if (it == info_.end()) { if (d.verdict == Verdict::ShowAt) s.frameDecoded(d.id, t); continue; }   // déjà remise à l'écran avant l'annulation
            Info& i = it->second;
            if (d.verdict == Verdict::Drop) { if (i.done) { dec_.drop(it->first); ++dropped_; info_.erase(it); } else i.verb = Skip; }
            else if (d.verdict == Verdict::Cancel) { i.at = INT64_MAX; i.verb = i.fed ? Show : None; }
            else { const bool again = i.at == INT64_MAX; i.verb = Show; i.at = d.atUs; if (again && i.done) s.frameDecoded(d.id, t); }
        }
        for (auto it = info_.begin(); it != info_.end();) { Info i = it->second; const uint32_t id = it->first; ++it; if (i.verb == Show && i.done && i.at != INT64_MAX && i.at - t < 20000) present(id, i, std::max(i.at, t)); }
    }
    // Réserve automatique : chemin audio réel + pire creux d'arrivée des 8 dernières secondes + marge.
    // La marge grandit après un arrêt commun et se réduit lentement ensuite, mais jamais sous le plancher : ce qui a manqué au
    // dernier arrêt est gardé 10 minutes, puis rendu 1 ms par minute. Sans lui, la marge redescendait jusqu'à l'arrêt suivant.
    int64_t ahead() const { return std::max(reach_ + margin_, floor_); }
    void tune(int64_t t) {
        Synchronizer& s = *sync_; const int64_t r = s.reserveUs(t); if (r >= 0) { dipMin_ = std::min(dipMin_, r); dipSum_ += r; ++dipN_; }
        const int st = s.counters().stalls; if (st != stallsSeen_) { stallsSeen_ = st; floor_ = std::min<int64_t>(ahead() + 12000, 120000); easeAt_ = t; margin_ = std::min<int64_t>(margin_ + 15000, 120000); lastStall_ = t; reach_ = std::max(reach_, 20000 + margin_); clearDips(); }
        if (!tuneAt_) tuneAt_ = t;
        if (t - tuneAt_ < 1000000) return;
        tuneAt_ = t;
        if (dipN_ > 100 && outLag_.v.size() > 20) {
            dips_.push_back(dipSum_ / dipN_ - dipMin_); if (dips_.size() > 8) dips_.pop_front();
            const int64_t dip = *std::max_element(dips_.begin(), dips_.end()), lag = outLag_.at(0.95);
            reach_ = dip > reach_ ? dip : dips_.size() < 3 ? reach_ : std::max(dip, reach_ - 8000);
            if (t - lastStall_ > 30000000 && margin_ > 8000) margin_ -= 500;
            if (floor_ > kFloor && t - lastStall_ > 600000000 && t - easeAt_ > 60000000) { easeAt_ = t; floor_ -= 1000; }
            s.setReserve(lag + ahead(), lag + 3000);
            late_ = dipMin_ > lag + ahead() + 150000 && t - lastCatch_ > 20000000;   // retard inutile, même au creux
        }
        dipMin_ = INT64_MAX; dipSum_ = dipN_ = 0;
    }
    void clearDips() { dips_.clear(); dipMin_ = INT64_MAX; dipSum_ = dipN_ = 0; tuneAt_ = 0; }
    // Mode rapide : garder juste assez de son d'avance pour les creux observés, un peu plus après chaque manque.
    void tuneFast(int64_t t) {
        Player& p = *player_; const uint64_t u = p.underruns(); if (p.outFrames() > 0 && u == under_) dipMin_ = std::min(dipMin_, int64_t(p.reserveMs() * 1000));
        if (!fastAt_) fastAt_ = t;
        if (u != under_ && t - fastAt_ < 6000000) { under_ = u; clearDips(); }   // la mise en route ne dit rien de la suite
        if (u != under_) { under_ = u; if (t - lastStall_ > 500000) { lastStall_ = t; p.setTarget(std::min(80.0, p.targetMs() + 8)); } clearDips(); }
        if (!tuneAt_) tuneAt_ = t;
        if (t - tuneAt_ < 1000000) return;
        tuneAt_ = t; if (dipMin_ != INT64_MAX) dips_.push_back(dipMin_); if (dips_.size() > 10) dips_.pop_front(); dipMin_ = INT64_MAX;
        if (dips_.size() < 5 || t - lastStall_ < 20000000) return;
        const int64_t spare = *std::min_element(dips_.begin(), dips_.end()) - 10000;   // 10 ms toujours gardées
        if (spare > 1000 && p.targetMs() > 15) p.setTarget(std::max(15.0, p.targetMs() - std::min(1.0, double(spare) / 2000)));
    }
    void present(uint32_t id, const Info& i, int64_t at) {
        const int64_t cap = i.cap, done = i.done; info_.erase(id); dec_.show(id, at); shownAt_ = at; ++shown_; ++trace.handed;
        if (++outs_ > 60 && stage_) stage_ = blocked_ = 0;   // images remises à l'écran, pas seulement décodées : la mise en route en jette beaucoup
        if (locked_ && i.ready < gateEnd_ - 300000) return;   // écran immobile : image gardée pendant la mise en route, son âge n'est pas un retard
        const int64_t e = locked_ ? 0 : dec_.expectedAt(at); if (e) { planned_ = true; realTime_ = false; show_.add(e - done); }   // le calendrier du système est plus régulier que les retours du décodeur, qui s'arrêtent parfois après quelques images
        if (!realTime_) { measured(cap, e ? e : at); if (e > expected_) { expected_ = e; phase_.add(at, e); } } else { shownCap_[id] = {cap, at}; if (shownCap_.size() > 60) shownCap_.erase(shownCap_.begin()); }
        if (!realTime_ && shownCap_.size() < 60) shownCap_[id] = {cap, at};
    }
    void measured(int64_t cap, int64_t at) {
        if (clock_.ready()) total_.add(clock_.toRemote(at) - cap);
        if (locked_ && heardAt_ && at - heardAt_ < 300000 && at > heardAt_ - 300000) err_ = cap - (heardCap_ + (at - heardAt_));   // positif : image en avance
    }
    void report() {
        const LinkStats& l = link.sec.stats(); Report r; r.gen = live_ ? cfg_.gen : 0; r.shown = shown_; r.dropped = dropped_ + as_.skipped(); r.missing = uint32_t(l.missing); r.recovered = uint32_t(l.recovered); r.abandoned = uint32_t(l.abandoned);
        if (sync_) r.stalls = uint32_t(sync_->counters().stalls + sync_->counters().decodeStalls);
        if (player_) r.underruns = uint32_t(player_->underruns());
        r.rtt = tenth(rtt_.at(0.5)); r.decodeP50 = tenth(decT_.at(0.5)); r.decodeP99 = tenth(decT_.at(0.99)); r.totalP50 = tenth(total_.at(0.5)); r.totalP99 = tenth(total_.at(0.99)); r.audioTotal = tenth(aTotal_.at(0.5)); r.avError = int16_t(std::max<int64_t>(-32000, std::min<int64_t>(32000, err_ / 100)));
        r.state = uint8_t(locked_ && sync_ ? int(sync_->state()) : 2); if (live_ && !locked_) { r.shiftUs = int16_t(phase_.shift()); r.periodNs = uint32_t(phase_.periodUs() * 1000); }
        r.reach = tenth(reachT_.at(0.5)); r.fill = tenth(fill_.at(0.5)); r.hold = tenth(hold_.at(0.5)); r.show = tenth(show_.at(0.5)); r.caps = uint8_t(hdrRefused_ ? 0 : caps.load()); r.blocked = uint8_t(blocked_); if (gate_) r.state = 1; rep_ = r; say(encode(r));
    }

    VideoDecoder& dec_; ThreadedOut out_; Udp udp_; Peer from_, peer_; uint8_t buf_[2048]; Bytes plain_; std::atomic<int> cmd_{0}; std::atomic<float> gain_{1}; float gainNow_ = 0;
    std::mutex sm_; Status st_; StreamConfig cfg_; bool live_ = false, locked_ = false, audioOk_ = false, videoOk_ = false, realTime_ = false, planned_ = false;
    Assembler as_; std::deque<Frame> wait_; std::map<uint32_t, Info> info_; struct Handed { int64_t cap = 0, handed = 0; }; std::map<uint32_t, Handed> shownCap_; PhaseLock phase_; int64_t expected_ = 0; std::unique_ptr<Synchronizer> sync_; std::unique_ptr<Player> player_ = std::make_unique<Player>(); ClockEstimator clock_;
public:
    std::string tuning() {   // journal : réglage du son et de la réserve (fil du récepteur seulement)
        if (!live_ || !cfg_.audio) return "";
        char t[430]; std::snprintf(t, sizeof t, "reseau : %d paquets, %d silences de plus de 12 ms, le plus long %.0f ms, perdus %llu, recuperes %llu ; chemin du son : median %.1f, p95 %.1f ms ; reserve %.1f ms (creux %.1f, marge %.1f) ; arrets %d ; plancher %.0f, dernier arret son %.0f image %.0f seuil %.0f", packets_, gaps_, gapMax_ / 1000., (unsigned long long)link.sec.stats().missing, (unsigned long long)link.sec.stats().recovered, outLag_.at(0.5) / 1000., outLag_.at(0.95) / 1000., sync_ ? sync_->reserveUs(heardAt_) / 1000. : 0., reach_ / 1000., margin_ / 1000., sync_ ? sync_->counters().stalls : 0, floor_ / 1000., sync_ ? sync_->counters().lastAudio / 1000. : 0., sync_ ? sync_->counters().lastVideo / 1000. : 0., sync_ ? sync_->counters().lastLow / 1000. : 0.); packets_ = gaps_ = 0; gapMax_ = 0; return t;
    }
    int64_t lastArr_ = 0, gapMax_ = 0; int gaps_ = 0, packets_ = 0;
    int unblocks_ = 0;   // relances de l'affichage
    int restarts_ = 0;   // reprises forcées, pour les essais
private:
    Home wish_; int wishes_ = 0;
    bool quit_ = false, had_ = false;   // une diffusion est en cours et personne ne l'a arrêtée
    int64_t soundLost_ = 0; bool noSound_ = false;   // son de la télé perdu depuis
    Config syncCfg_; std::deque<int64_t> dips_; bool gate_ = false, gateAgain_ = false, quick_ = false /* simple changement de mode : la liaison est déjà bonne, ne pas attendre un calme parfait */, held_ = false; int64_t gateVideo_ = 0, gateEnd_ = 0, calmAt_ = 0, gateSkip_ = 0; uint64_t gateMiss_ = 0, under_ = 0; int gapsAll_ = 0, gapSeen_ = 0;
    std::atomic<int> ask_{0}; std::atomic<int64_t> askAt_{0}, shownAt_{0}; int stage_ = 0, blocked_ = 0, fails_ = 0, outs_ = 0; int64_t lastOut_ = 0, fullAt_ = 0, lastUnblock_ = 0, fastAt_ = 0;
    bool auto_ = false, late_ = false; static constexpr int64_t kFloor = 60000;   /* essai de 21 min sur la vraie télé : 16 arrêts sur 21 sous 184 ms de retard total, aucun au-dessus de 208 ms */ int64_t floor_ = kFloor, easeAt_ = 0, lastCatch_ = 0, margin_ = 8000, dipMin_ = 0, dipSum_ = 0, dipN_ = 0, tuneAt_ = 0, lastStall_ = 0, reach_ = 40000; int stallsSeen_ = 0;
    bool hdrRefused_ = false; Window rtt_, decT_, total_, aTotal_, outLag_, reachT_, hold_, show_, fill_{{}, 0, 60}; Report rep_; uint32_t shown_ = 0, dropped_ = 0, gapAt_ = 0; int pings_ = 0;
    int64_t lastReal_ = 0, firstCap_ = INT64_MIN, gapSince_ = 0, lastStamp_ = 0, lastKey_ = 0, lastFix_ = 0, lastReport_ = 0, lastStatus_ = 0, nextPing_ = 0, err_ = 0, avgErr_ = 0, heardCap_ = 0, heardAt_ = 0;
};
}  // namespace tvson
