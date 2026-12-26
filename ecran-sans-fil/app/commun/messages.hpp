// Messages transportés par le canal chiffré, petit-boutiste. Heures en µs, horloge monotone du PC.
#pragma once
#include "lecteur.hpp"
#include "lien.hpp"
#include <algorithm>
#include <atomic>
#include <map>

namespace tvson {
enum Kind : uint8_t { kVideo = 1, kVideoMark, kAudio, kConfig, kPong, kBye, kHome /* réglages du PC, pour l'accueil de la télé */,  /* télé vers PC */ kPing = 32, kNack, kKeyRequest, kReport, kByeTv, kHint /* la télé demande au PC d'écrire dans l'image */, kWish /* choix fait sur l'accueil de la télé */, kPad = 60 /* remplissage, ignoré */ };
enum VideoFlags : uint8_t { kFlagKey = 1 };

struct StreamConfig { uint32_t gen = 0; bool video = false, audio = false, locked = true, overlay = false, film = false /* réserve fixe : reserveMs s'ajoute au chemin du son mesuré au départ */; uint8_t codec = 0; /* 0 HEVC, 1 H.264 */ uint16_t w = 0, h = 0, fps = 60, volume = 100, reserveMs = 0; int16_t offsetMs = 0;
    bool hdr = false; uint16_t maxNits = 0, minNits = 0 /* en 1/10000 */, maxCll = 0, maxFall = 0; };   // HDR10 : HEVC 10 bits, BT.2020, courbe PQ
inline Bytes encode(const StreamConfig& c) {
    Bytes b{kConfig}; put(b, c.gen); b.push_back(uint8_t(int(c.video) | int(c.audio) << 1 | int(c.locked) << 2 | int(c.overlay) << 3 | int(c.hdr) << 4 | int(c.film) << 5)); b.push_back(c.codec);
    put(b, c.w); put(b, c.h); put(b, c.fps); put(b, c.volume); put(b, c.reserveMs); put(b, uint16_t(c.offsetMs)); if (c.hdr) for (uint16_t v : {c.maxNits, c.minNits, c.maxCll, c.maxFall}) put(b, v); return b;
}
inline bool decode(Reader r, StreamConfig& c) {
    c.gen = r.get<uint32_t>(); const uint8_t f = r.get<uint8_t>(); c.video = f & 1; c.audio = f & 2; c.locked = f & 4; c.overlay = f & 8; c.film = (f & 32) && c.locked; c.codec = r.get<uint8_t>();
    c.w = r.get<uint16_t>(); c.h = r.get<uint16_t>(); c.fps = r.get<uint16_t>(); c.volume = r.get<uint16_t>(); c.reserveMs = r.get<uint16_t>(); c.offsetMs = int16_t(r.get<uint16_t>());
    c.hdr = f & 16; if (c.hdr) for (uint16_t* v : {&c.maxNits, &c.minNits, &c.maxCll, &c.maxFall}) *v = r.get<uint16_t>();
    return r.ok && c.codec <= 1 && !(c.hdr && c.codec) && (!c.video || (c.w >= 64 && c.h >= 64 && c.w <= 4096 && c.h <= 2304 && c.fps >= 1 && c.fps <= 240)) && c.volume <= 100 && (c.reserveMs == 0 /* automatique */ || (c.reserveMs >= 100 && c.reserveMs <= 1000));
}
// Accueil de la télé, hors diffusion. Le PC envoie ses réglages ; la télé renvoie les mêmes champs avec le choix fait à la télécommande.
struct Home { uint8_t mode = 0 /* 0 deuxième écran, 1 copie, 2 haut-parleur */, sync = 1 /* 0 rapide, 1 verrouillés, 2 film */, hdr = 0 /* 0 non, 1 oui, 2 indisponible */, volume = 80, extra = 0 /* du PC : 1 Jarvis installé ; de la télé : 1 démarrer */; };
inline Bytes encode(Kind k, const Home& h) { return Bytes{uint8_t(k), h.mode, h.sync, h.hdr, h.volume, h.extra}; }
inline bool decode(Reader r, Home& h) { h.mode = r.get<uint8_t>(); h.sync = r.get<uint8_t>(); h.hdr = r.get<uint8_t>(); h.volume = r.get<uint8_t>(); h.extra = r.get<uint8_t>(); return r.ok && h.mode < 3 && h.sync < 3 && h.hdr < 3 && h.volume <= 100; }
// Mesures de la télé, envoyées deux fois par seconde. Durées en dixièmes de ms.
struct Report {
    uint32_t gen = 0, shown = 0, dropped = 0, missing = 0, recovered = 0, abandoned = 0, stalls = 0, underruns = 0;
    uint16_t rtt = 0, decodeP50 = 0, decodeP99 = 0, totalP50 = 0, totalP99 = 0, audioOut = 0, audioTotal = 0; int16_t avError = 0; uint8_t state = 0;
    int16_t shiftUs = 0; uint32_t periodNs = 0;   // calage de l'envoi, voir phase.hpp
    uint16_t reach = 0, fill = 0, hold = 0, show = 0;   // médianes : capture vers premier paquet, premier vers dernier paquet, attente avant décodage, décodée vers affichée
    uint8_t caps = 0;      // ce que la télé accepte : 1 HDR10
    uint8_t blocked = 0;   // 0 tout va bien, 1 la télé relance son affichage, 2 l'affichage reste bloqué
};
inline Bytes encode(const Report& r) {
    Bytes b{kReport}; for (uint32_t v : {r.gen, r.shown, r.dropped, r.missing, r.recovered, r.abandoned, r.stalls, r.underruns}) put(b, v);
    for (uint16_t v : {r.rtt, r.decodeP50, r.decodeP99, r.totalP50, r.totalP99, r.audioOut, r.audioTotal, uint16_t(r.avError)}) put(b, v);
    b.push_back(r.state); put(b, uint16_t(r.shiftUs)); put(b, r.periodNs); b.push_back(r.blocked); for (uint16_t v : {r.reach, r.fill, r.hold, r.show}) put(b, v); b.push_back(r.caps); return b;
}
inline bool decode(Reader x, Report& r) {
    for (uint32_t* v : {&r.gen, &r.shown, &r.dropped, &r.missing, &r.recovered, &r.abandoned, &r.stalls, &r.underruns}) *v = x.get<uint32_t>();
    for (uint16_t* v : {&r.rtt, &r.decodeP50, &r.decodeP99, &r.totalP50, &r.totalP99, &r.audioOut, &r.audioTotal}) *v = x.get<uint16_t>();
    r.avError = int16_t(x.get<uint16_t>()); r.state = x.get<uint8_t>(); if (!x.ok) return false;
    if (x.n >= 6) { r.shiftUs = int16_t(x.get<uint16_t>()); r.periodNs = x.get<uint32_t>(); }   // absent des versions plus anciennes
    if (x.n >= 1) r.blocked = x.get<uint8_t>();
    if (x.n >= 8) for (uint16_t* v : {&r.reach, &r.fill, &r.hold, &r.show}) *v = x.get<uint16_t>();
    if (x.n >= 1) r.caps = x.get<uint8_t>();
    return true;
}

constexpr size_t kVideoHead = 1 + 4 + 8 + 2 + 2 + 1, kVideoChunk = kMaxPlain - kVideoHead;
template <class F> void splitVideo(uint32_t id, int64_t captureUs, bool key, const uint8_t* d, size_t n, F&& each) {
    const size_t count = (n + kVideoChunk - 1) / kVideoChunk;
    for (size_t i = 0; i < count; ++i) {
        Bytes b{kVideo}; b.reserve(kMaxPlain); put(b, id); put(b, captureUs); put(b, uint16_t(i)); put(b, uint16_t(count)); b.push_back(key ? kFlagKey : 0);
        const size_t o = i * kVideoChunk; add(b, d + o, std::min(kVideoChunk, n - o)); each(b);
    }
}
// Repère : « rien de neuf jusqu'à captureUs, la dernière image envoyée est lastId ».
inline Bytes videoMark(uint32_t lastId, int64_t captureUs) { Bytes b{kVideoMark}; put(b, lastId); put(b, captureUs); return b; }
inline Bytes audioMsg(const Block& k) { Bytes b{kAudio}; b.push_back(k.silence); put(b, k.index); put(b, k.captureUs); if (!k.silence) for (int16_t s : k.pcm) put(b, uint16_t(s)); return b; }
inline bool audioFrom(Reader r, Block& k) { k.silence = r.get<uint8_t>(); k.index = r.get<uint32_t>(); k.captureUs = r.get<int64_t>(); if (!r.ok) return false; if (k.silence) return true; if (r.n != sizeof k.pcm) return false; for (int16_t& s : k.pcm) s = int16_t(r.get<uint16_t>()); return true; }

struct Frame { uint32_t id = 0; int64_t captureUs = 0, firstUs = 0, readyUs = 0; bool key = false; Bytes data; };

// Reconstruit les images dans l'ordre. Après une perte définitive, attend une image clé.
class Assembler {
public:
    bool needKey() const { return needKey_; }
    int64_t untilUs() const { return until_; }       // tout est complet jusqu'à cette heure de capture
    uint32_t skipped() const { return skipped_; }
    void packet(Reader r, int64_t nowUs) {
        const uint32_t id = r.get<uint32_t>(); const int64_t cap = r.get<int64_t>(); const uint16_t i = r.get<uint16_t>(), n = r.get<uint16_t>(); const uint8_t fl = r.get<uint8_t>();
        if (!r.ok || !n || i >= n || r.n > kVideoChunk || !r.n || id < next_) return;
        if (id - next_ > 1000) { parts_.clear(); needKey_ = true; next_ = id; waiting_ = 0; }   // flux pris en route : les numéros ne repartent pas de zéro
        Part& p = parts_[id];
        if (p.have.empty()) { p.have.assign(n, 0); p.f.id = id; p.f.captureUs = cap; p.f.firstUs = nowUs; p.f.key = fl & kFlagKey; p.f.data.resize(size_t(n) * kVideoChunk); }
        if (p.have.size() != n || p.have[i]) return;
        p.have[i] = 1; std::memcpy(p.f.data.data() + size_t(i) * kVideoChunk, r.p, r.n); ++p.got;
        if (i == n - 1) p.last = r.n;
        if (p.got == n) { p.f.data.resize(size_t(n - 1) * kVideoChunk + p.last); p.f.readyUs = nowUs; }
    }
    void mark(uint32_t lastId, int64_t cap) { markId_ = lastId; markUs_ = cap; if (lastId + 1 == next_ && !needKey_) until_ = std::max(until_, cap); }
    // giveUpUs : attente maximale d'une image incomplète avant de demander une image clé.
    bool pop(Frame& out, int64_t nowUs, int64_t giveUpUs) {
        for (;;) {
            if (needKey_) {   // sauter jusqu'à la première image clé complète
                auto k = parts_.begin(); while (k != parts_.end() && !(k->second.f.key && k->second.full())) ++k;
                if (k == parts_.end()) return false;
                if (started_) skipped_ += k->first - next_;
                parts_.erase(parts_.begin(), k); next_ = k->first; needKey_ = false; started_ = true;
            }
            auto it = parts_.find(next_);
            if (it != parts_.end() && it->second.full()) {
                out = std::move(it->second.f); parts_.erase(it); ++next_; until_ = std::max(until_, out.captureUs); waiting_ = 0;
                if (markId_ + 1 == next_) until_ = std::max(until_, markUs_);
                return true;
            }
            const bool gap = it != parts_.end() || !parts_.empty() || (markId_ != UINT32_MAX && markId_ >= next_);
            if (!gap) { waiting_ = 0; return false; }
            if (!waiting_) waiting_ = nowUs;
            if (nowUs - waiting_ <= giveUpUs) return false;
            needKey_ = true; waiting_ = 0;
        }
    }
private:
    struct Part { Frame f; std::vector<uint8_t> have; size_t got = 0, last = 0; bool full() const { return got && got == have.size(); } };
    std::map<uint32_t, Part> parts_; uint32_t next_ = 0, markId_ = UINT32_MAX, skipped_ = 0; int64_t until_ = INT64_MIN, markUs_ = 0, waiting_ = 0; bool needKey_ = true, started_ = false;
};
}  // namespace tvson
