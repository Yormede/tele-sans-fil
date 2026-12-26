// Cœur du récepteur, commun à la télé et aux tests sur PC. Un seul fil appelle tout, sauf render()
// qui est le rappel audio. Le décodeur et la sortie son sont derrière des interfaces remplaçables.
#pragma once
#include "horloge.hpp"
#include "messages.hpp"
#include "phase.hpp"
#include "synchro.hpp"
#include "udp.hpp"
#include <memory>
#include <mutex>

namespace tvson {
class VideoDecoder {   // remplaçable : MediaCodec aujourd'hui, un autre moteur demain
public:
    virtual ~VideoDecoder() = default;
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
class AudioOut {
public:
    virtual ~AudioOut() = default;
    virtual bool open(std::function<void(int16_t*, int)> render) = 0;
    virtual bool timestamp(int64_t& frame, int64_t& localUs) = 0;        // l'échantillon frame est entendu à localUs
    virtual bool failed() const = 0;
    virtual void close() = 0;
};

inline uint16_t tenth(int64_t us) { return uint16_t(us < 0 ? 0 : us > 6500000 ? 65000 : us / 100); }
struct Window {   // derniers temps mesurés
    std::vector<int64_t> v; size_t n = 0; void add(int64_t x) { if (v.size() < 240) v.push_back(x); else v[n++ % 240] = x; }
    int64_t at(double q) const { if (v.empty()) return 0; auto c = v; const size_t k = size_t(double(c.size() - 1) * q); std::nth_element(c.begin(), c.begin() + long(k), c.end()); return c[k]; } void clear() { v.clear(); n = 0; }
};

class Receiver {
public:
    struct Status { bool connected = false; int pairing = 0; std::string code, pc; StreamConfig cfg; Report report; bool configured = false; };
    TvLink link;
    std::function<void(const Key&)> onNewKey;

    Receiver(VideoDecoder& v, AudioOut& a) : dec_(v), out_(a) {}
    ~Receiver() { teardown(); }
    bool open(uint16_t port = kPort, bool loopback = false) { return udp_.open(port, false, loopback); }
    void userAccept() { cmd_ = 1; }
    void userRefuse() { cmd_ = 2; }
    void userStop() { cmd_ = 3; }
    Status status() { std::lock_guard<std::mutex> l(sm_); return st_; }
    void render(int16_t* o, int n) { player_->render(o, n); const int g = gain_.load(std::memory_order_relaxed); if (g != 256) for (int i = 0; i < n * kChannels; ++i) o[i] = int16_t(o[i] * g / 256); }

    // Un tour : reçoit ce qui est arrivé (attente maximale waitMs), puis fait avancer le reste.
    void step(int64_t (*clock)(), int waitMs) {
        auto reply = [this](const uint8_t* d, size_t n) { udp_.send(from_, d, n); };
        if (udp_.wait(waitMs, dec_.wakeFd())) for (int i = 0; i < 64; ++i) {
            const int n = udp_.receive(buf_, sizeof buf_, from_); if (n <= 0 || !isLocal(from_)) break;
            const int64_t t = clock();
            if (lastArr_ && t - lastArr_ > 12000) { ++gaps_; gapMax_ = std::max(gapMax_, t - lastArr_); } lastArr_ = t; ++packets_;
            if (link.receive(buf_, size_t(n), t, plain_, reply)) { peer_ = from_; message(plain_, t); }
            if (link.justConnected()) { peer_ = from_; teardown(); clock_ = ClockEstimator(); nextPing_ = 0; pings_ = 0; }
            if (!udp_.wait(0)) break;
        }
        const int64_t t = clock();
        const int c = cmd_.exchange(0); if (c == 1) link.accept(reply); else if (c == 2) link.refuse(); else if (c == 3 && link.sec.up()) { say(Bytes{kByeTv}); link.sec.stop(); teardown(); }
        Key k; if (link.takeNewKey(k) && onNewKey) onNewKey(k);
        if (link.sec.up() && t - link.sec.lastRxUs() > 4000000) { link.sec.stop(); teardown(); }
        if (link.sec.up()) tick(t, clock);
        if (t - lastStatus_ > 100000) { lastStatus_ = t; std::lock_guard<std::mutex> l(sm_); st_.connected = link.sec.up(); st_.pairing = int(link.pairing()); st_.code = link.code(); st_.pc = link.pcName(); st_.cfg = cfg_; st_.report = rep_; st_.configured = live_; }
    }

private:
    enum Verb { None, Show, Skip };
    struct Info { int64_t cap = 0, ready = 0, fed = 0, done = 0, at = 0; Verb verb = None; };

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
        case kBye: link.sec.stop(); teardown(); break;
        default: break;
        }
    }
    void configure(const StreamConfig& c) {
        const StreamConfig o = cfg_; cfg_ = c; gain_ = int(c.volume) * int(c.volume) * 256 / 10000;   // courbe proche de l'oreille
        if (live_ && o.video == c.video && o.audio == c.audio && o.locked == c.locked && o.codec == c.codec && o.w == c.w && o.h == c.h && o.fps == c.fps && o.reserveMs == c.reserveMs && o.offsetMs == c.offsetMs) return;
        const uint32_t g = c.gen; teardown(); cfg_.gen = g; live_ = true;
        locked_ = c.locked && c.video && c.audio;
        Config k; k.targetUs = c.reserveMs ? c.reserveMs * 1000ll : 180000; k.lowWaterUs = std::min<int64_t>(92000, k.targetUs - 5000); k.drainUs = 85000; auto_ = !c.reserveMs; margin_ = 8000; dipMin_ = INT64_MAX; reach_ = 40000; dipSum_ = dipN_ = 0; outLag_.clear(); tuneAt_ = 0; stallsSeen_ = 0; k.offsetUs = c.offsetMs * 1000ll; k.periodUs = 1000000 / 60;
        sync_ = std::make_unique<Synchronizer>(Mode::Locked, k);
        player_ = std::make_unique<Player>(locked_ ? Player::Drive::External : Player::Drive::Speaker, 40);
        if (c.audio) audioOk_ = out_.open([this](int16_t* p, int n) { render(p, n); });
        if (c.video) videoOk_ = dec_.configure(c.codec, c.w, c.h, c.fps);
        lastReport_ = 0;   // dire tout de suite au PC que tout est ouvert
    }
    void teardown() {
        if (audioOk_) out_.close();
        if (videoOk_) dec_.close();
        audioOk_ = videoOk_ = live_ = false; as_ = Assembler(); wait_.clear(); info_.clear(); firstCap_ = INT64_MIN; gapSince_ = 0; decT_.clear(); total_.clear(); aTotal_.clear(); err_ = 0; shown_ = dropped_ = 0; sync_.reset(); avgErr_ = 0; phase_ = PhaseLock(); shownCap_.clear();
    }
    void tick(int64_t t, int64_t (*clock)()) {
        if (t >= nextPing_) { nextPing_ = t + (pings_++ < 20 ? 30000 : 200000); Bytes b{kPing}; put(b, t); say(b); }
        const auto w = link.sec.wanted(t, std::max<int64_t>(rtt_.at(0.5), 2000), locked_ ? 500000 : 200000);
        if (!w.empty()) { Bytes n{kNack}; for (uint32_t c : w) put(n, c); say(n); }
        if (live_) { if (cfg_.audio) audio(t); if (cfg_.video) video(t, clock); if (locked_) locked(t); }
        // Image arrivée trop longtemps après le son : la réserve de son est pleine et n'avance plus. On repart ensemble du présent.
        if (live_ && locked_ && sync_->state() != State::Playing && player_->hasAny() && int64_t(player_->newest()) - player_->readFrame() / kBlock > 400) { StreamConfig c = cfg_; live_ = false; configure(c); ++restarts_; }
        // Après une interruption, le retard accumulé ne partirait qu'en plusieurs minutes : on repart ensemble du présent, en gardant la marge apprise.
        if (live_ && late_) { late_ = false; lastCatch_ = t; const int64_t r = reach_, m = margin_; StreamConfig c = cfg_; live_ = false; configure(c); reach_ = r; margin_ = m; ++restarts_; }
        if (live_ && cfg_.audio && (!audioOk_ || out_.failed()) && t - lastFix_ > 1000000) { lastFix_ = t; StreamConfig c = cfg_; live_ = false; configure(c); }
        if (t - lastReport_ > 500000) { lastReport_ = t; report(); }
    }
    void audio(int64_t t) {
        Player& p = *player_;
        if (p.hasAny() && p.newest() > p.firstMissing()) {
            if (!gapSince_ || gapAt_ != p.firstMissing()) { gapSince_ = t; gapAt_ = p.firstMissing(); }
            if (locked_ ? t - gapSince_ > 450000 : (p.reserveMs() < 12 || t - gapSince_ > 200000)) while (!p.has(p.firstMissing()) && p.newest() > p.firstMissing()) p.giveUp(p.firstMissing());
        } else gapSince_ = 0;
        int64_t f, at, cap;
        if (t - lastStamp_ > 20000 && audioOk_ && out_.timestamp(f, at)) {
            lastStamp_ = t; outLag_.add((p.outFrames() - f) * 1000000 / kRate - (t - at));   // son déjà remis à la sortie, pas encore entendu
            if (p.captureAt(f, &cap)) { if (locked_ && sync_) { avgErr_ = sync_->positionUs(at) - cap; sync_->audioClock(cap, at); } if (clock_.ready()) aTotal_.add(clock_.toRemote(at) - cap); heardCap_ = cap; heardAt_ = at; }
        }
    }
    void video(int64_t t, int64_t (*clock)()) {
        if (!videoOk_ || dec_.failed()) { if (t - lastFix_ > 500000) { lastFix_ = t; StreamConfig c = cfg_; live_ = false; configure(c); say(Bytes{kKeyRequest}); } return; }
        Frame f;
        while (as_.pop(f, t, locked_ ? 450000 : 100000)) {
            Info& i = info_[f.id]; i.cap = f.captureUs; i.ready = f.readyUs;
            if (locked_) { if (!sync_->frameReady({f.id, f.captureUs, f.readyUs})) i.verb = Skip; }
            wait_.push_back(std::move(f));
        }
        if (as_.needKey() && t - lastKey_ > 150000) { lastKey_ = t; say(Bytes{kKeyRequest}); }
        // En mode verrouillé, une image n'est décodée qu'après sa décision ; l'ordre du flux est toujours respecté.
        while (!wait_.empty()) { Info& i = info_[wait_.front().id]; if (locked_ && i.verb == None) break; if (!dec_.feed(wait_.front().id, wait_.front().data, wait_.front().key)) break; i.fed = clock(); wait_.pop_front(); }
        if (!locked_ && wait_.size() > 30) { wait_.clear(); as_ = Assembler(); info_.clear(); }   // décodeur dépassé : repartir d'une image clé
        uint32_t id; std::vector<uint32_t> ready;
        while (dec_.output(id)) {
            const int64_t now = clock(); auto it = info_.find(id); if (it == info_.end()) { dec_.drop(id); continue; }
            Info& i = it->second; i.done = now; decT_.add(now - i.fed);
            if (i.verb == Skip) { dec_.drop(id); ++dropped_; info_.erase(it); }
            else if (locked_) sync_->frameDecoded(id, now);
            else ready.push_back(id);
        }
        for (size_t k = 0; k < ready.size(); ++k) {   // mode rapide : la plus récente tout de suite
            Info i = info_[ready[k]]; if (k + 1 < ready.size()) { dec_.drop(ready[k]); ++dropped_; info_.erase(ready[k]); continue; }
            present(ready[k], i, clock());
        }
        if (realTime_ && t - lastReal_ > 1000000) realTime_ = false;   // certains décodeurs cessent d'annoncer l'affichage
        int64_t at; while (dec_.rendered(id, at)) { if (planned_) continue; realTime_ = true; lastReal_ = clock(); auto c = shownCap_.find(id); if (c != shownCap_.end()) { measured(c->second.cap, at); if (!locked_) phase_.add(c->second.handed, at); shownCap_.erase(shownCap_.begin(), std::next(c)); } }
    }
    void locked(int64_t t) {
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
    // Réserve automatique : chemin audio réel + pire creux d'arrivée des 10 dernières secondes + marge.
    // La marge grandit après un arrêt commun et se réduit lentement ensuite.
    void tune(int64_t t) {
        Synchronizer& s = *sync_; const int64_t r = s.reserveUs(t); if (r >= 0) { dipMin_ = std::min(dipMin_, r); dipSum_ += r; ++dipN_; }
        const int st = s.counters().stalls; if (st != stallsSeen_) { stallsSeen_ = st; margin_ = std::min<int64_t>(margin_ + 15000, 120000); lastStall_ = t; reach_ = std::max(reach_, 20000 + margin_); }
        if (!tuneAt_) tuneAt_ = t;
        if (t - tuneAt_ < 5000000) return;
        tuneAt_ = t;
        if (dipN_ > 100 && outLag_.v.size() > 20) {
            const int64_t dip = dipSum_ / dipN_ - dipMin_; reach_ = std::max(dip, reach_ - 4000); const int64_t lag = outLag_.at(0.95);
            if (t - lastStall_ > 60000000 && margin_ > 8000) margin_ -= 500;
            s.setReserve(lag + reach_ + margin_, lag + 3000);
            late_ = dipMin_ > lag + reach_ + margin_ + 300000 && t - lastCatch_ > 20000000;   // plus de 300 ms de retard inutile, même au creux
        }
        dipMin_ = INT64_MAX; dipSum_ = dipN_ = 0;
    }
    void present(uint32_t id, const Info& i, int64_t at) {
        const int64_t cap = i.cap; info_.erase(id); dec_.show(id, at); ++shown_;
        const int64_t e = locked_ ? 0 : dec_.expectedAt(at); if (e) { planned_ = true; realTime_ = false; }   // le calendrier du système est plus régulier que les retours du décodeur, qui s'arrêtent parfois après quelques images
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
        rep_ = r; say(encode(r));
    }

    VideoDecoder& dec_; AudioOut& out_; Udp udp_; Peer from_, peer_; uint8_t buf_[2048]; Bytes plain_; std::atomic<int> cmd_{0}, gain_{256};
    std::mutex sm_; Status st_; StreamConfig cfg_; bool live_ = false, locked_ = false, audioOk_ = false, videoOk_ = false, realTime_ = false, planned_ = false;
    Assembler as_; std::deque<Frame> wait_; std::map<uint32_t, Info> info_; struct Handed { int64_t cap = 0, handed = 0; }; std::map<uint32_t, Handed> shownCap_; PhaseLock phase_; int64_t expected_ = 0; std::unique_ptr<Synchronizer> sync_; std::unique_ptr<Player> player_ = std::make_unique<Player>(); ClockEstimator clock_;
public:
    std::string tuning() {   // journal : réglage du son et de la réserve (fil du récepteur seulement)
        if (!live_ || !cfg_.audio) return "";
        char t[330]; std::snprintf(t, sizeof t, "reseau : %d paquets, %d silences de plus de 12 ms, le plus long %.0f ms, perdus %llu, recuperes %llu ; chemin du son : median %.1f, p95 %.1f ms ; reserve %.1f ms (creux %.1f, marge %.1f) ; arrets %d", packets_, gaps_, gapMax_ / 1000., (unsigned long long)link.sec.stats().missing, (unsigned long long)link.sec.stats().recovered, outLag_.at(0.5) / 1000., outLag_.at(0.95) / 1000., sync_ ? sync_->reserveUs(heardAt_) / 1000. : 0., reach_ / 1000., margin_ / 1000., sync_ ? sync_->counters().stalls : 0); packets_ = gaps_ = 0; gapMax_ = 0; return t;
    }
    int64_t lastArr_ = 0, gapMax_ = 0; int gaps_ = 0, packets_ = 0;
    int restarts_ = 0;   // reprises forcées, pour les essais
private:
    bool auto_ = false, late_ = false; int64_t lastCatch_ = 0, margin_ = 8000, dipMin_ = 0, dipSum_ = 0, dipN_ = 0, tuneAt_ = 0, lastStall_ = 0, reach_ = 40000; int stallsSeen_ = 0;
    Window rtt_, decT_, total_, aTotal_, outLag_; Report rep_; uint32_t shown_ = 0, dropped_ = 0, gapAt_ = 0; int pings_ = 0;
    int64_t lastReal_ = 0, firstCap_ = INT64_MIN, gapSince_ = 0, lastStamp_ = 0, lastKey_ = 0, lastFix_ = 0, lastReport_ = 0, lastStatus_ = 0, nextPing_ = 0, err_ = 0, avgErr_ = 0, heardCap_ = 0, heardAt_ = 0;
};
}  // namespace tvson
