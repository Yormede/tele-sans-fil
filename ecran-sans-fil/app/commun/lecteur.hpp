// Réception et lecture du son : un fil réseau écrit, un rappel audio temps réel lit.
// Aucun verrou ni allocation côté lecture. Format : 48 kHz, stéréo, 16 bits, blocs de 5 ms.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

namespace tvson {
constexpr int kRate = 48000, kBlock = 240, kChannels = 2;
constexpr int64_t kBlockUs = 5000;

struct Block { uint32_t index = 0; int64_t captureUs = 0; bool silence = false; int16_t pcm[kBlock * kChannels]{}; };

class Player {
public:
    static constexpr uint32_t kSlots = 512;   // 2,56 s
    enum class Drive { Speaker, External };   // Speaker : réserve gérée ici ; External : ordres de Synchronizer

    explicit Player(Drive d = Drive::Speaker, int targetMs = 40) : drive_(d), target_(targetMs * kRate / 1000.0) {}

    // ---- fil réseau ----
    bool put(const Block& b) {
        if (!started_) { started_ = true; next_ = b.index; read_.store(int64_t(b.index) * kBlock, std::memory_order_relaxed); }
        const int64_t rd = readFrame() / kBlock;
        if (int64_t(b.index) < rd || int64_t(b.index) < int64_t(next_)) return false;   // trop tard ou déjà reçu
        if (int64_t(b.index) >= rd + int64_t(kSlots) - 2) return false;                  // réserve pleine
        Slot& s = slots_[b.index % kSlots];
        if (s.tag.load(std::memory_order_relaxed) == uint64_t(b.index) + 1) return false;
        s.tag.store(0, std::memory_order_relaxed);
        s.captureUs.store(b.captureUs, std::memory_order_relaxed);
        if (b.silence) std::memset(s.pcm, 0, sizeof s.pcm); else std::memcpy(s.pcm, b.pcm, sizeof s.pcm);
        s.tag.store(uint64_t(b.index) + 1, std::memory_order_release);
        if (b.index > newest_ || !any_) { newest_ = b.index; any_ = true; }
        advance();
        return true;
    }
    uint32_t firstMissing() const { return next_; }      // tout ce qui précède est reçu
    uint32_t newest() const { return newest_; }
    bool hasAny() const { return any_; }
    bool has(uint32_t i) const { return slots_[i % kSlots].tag.load(std::memory_order_acquire) == uint64_t(i) + 1; }
    void giveUp(uint32_t i) {                            // bloc définitivement perdu : silence daté
        Block b; b.index = i; b.silence = true;
        const Slot& p = slots_[(i - 1) % kSlots];
        b.captureUs = p.captureUs.load(std::memory_order_relaxed) + kBlockUs;
        if (put(b)) lost_.fetch_add(1, std::memory_order_relaxed);
    }
    int64_t captureOf(uint32_t i) const { return slots_[i % kSlots].captureUs.load(std::memory_order_relaxed); }

    // ---- fil de contrôle (External) ----
    void play(bool on) { play_.store(on, std::memory_order_release); }
    // Réserve voulue en mode Speaker, modifiable à chaud (fil réseau).
    void setTarget(double ms) { target_.store(ms * kRate / 1000.0, std::memory_order_relaxed); }
    double targetMs() const { return target_.load(std::memory_order_relaxed) * 1000.0 / kRate; }
    void speed(double s) { speed_.store(s, std::memory_order_relaxed); }
    // À appeler en pause : saute au premier échantillon daté de captureUs ou plus.
    void skipTo(int64_t captureUs) { skip_.store(captureUs, std::memory_order_release); }

    // ---- lecture des compteurs ----
    int64_t readFrame() const { return read_.load(std::memory_order_acquire); }
    double reserveMs() const { return double(int64_t(end_.load(std::memory_order_acquire)) * kBlock - readFrame()) * 1000.0 / kRate; }
    uint64_t underruns() const { return under_.load(std::memory_order_relaxed); }
    uint64_t concealed() const { return concealed_.load(std::memory_order_relaxed); }
    uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }
    int64_t outFrames() const { return out_.load(std::memory_order_acquire); }
    // Heure de capture du son sorti à la position outFrame du flux de sortie.
    bool captureAt(int64_t outFrame, int64_t* us) const {
        const uint32_t head = mapHead_.load(std::memory_order_acquire);
        for (uint32_t k = 1; k <= kMap && k <= head; ++k) {
            const Map& m = map_[(head - k) % kMap];
            const uint32_t v = m.ver.load(std::memory_order_acquire);
            const int64_t o = m.out.load(std::memory_order_relaxed), c = m.us.load(std::memory_order_relaxed); const int32_t n = m.n.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if ((v & 1) || m.ver.load(std::memory_order_relaxed) != v) continue;
            if (outFrame < o) continue;
            if (c == INT64_MIN || outFrame >= o + n) return false;
            *us = c + (outFrame - o) * 1000000 / kRate;
            return true;
        }
        return false;
    }

    // ---- rappel audio temps réel ----
    void render(int16_t* out, int frames) {
        const int64_t sk = skip_.exchange(INT64_MIN, std::memory_order_acq_rel);
        if (sk != INT64_MIN) seek(sk);
        for (int done = 0; done < frames;) {
            const int n = frames - done < kChunk ? frames - done : kChunk;
            chunk(out + done * kChannels, n);
            done += n;
        }
    }

private:
    static constexpr int kChunk = 192;
    static constexpr uint32_t kMap = 64;
    struct Slot { std::atomic<uint64_t> tag{0}; std::atomic<int64_t> captureUs{0}; int16_t pcm[kBlock * kChannels]{}; };
    struct Map { std::atomic<uint32_t> ver{0}; std::atomic<int64_t> out{0}, us{INT64_MIN}; std::atomic<int32_t> n{0}; };

    void advance() { while (has(next_)) ++next_; end_.store(next_, std::memory_order_release); }

    void seek(int64_t us) {
        int64_t i = readFrame() / kBlock; const int64_t e = end_.load(std::memory_order_acquire);
        while (i + 1 < e && captureOf(uint32_t(i)) + kBlockUs <= us) ++i;
        int64_t f = (us - captureOf(uint32_t(i))) * kRate / 1000000;
        if (f < 0) f = 0;
        if (f >= kBlock) f = kBlock - 1;
        pos_ = double(i * kBlock + f); positioned_ = true; publish();
    }
    void publish() { read_.store(int64_t(pos_), std::memory_order_release); }
    float at(int64_t f, int c) const {
        if (f < 0) return 0;
        const uint32_t i = uint32_t(f / kBlock);
        return has(i) ? float(slots_[i % kSlots].pcm[(f % kBlock) * kChannels + c]) : 0.f;
    }
    void chunk(int16_t* out, int n) {
        if (!positioned_) { pos_ = double(readFrame()); positioned_ = true; }
        const int64_t end = int64_t(end_.load(std::memory_order_acquire)) * kBlock;
        const double reserve = double(end) - pos_;
        double v = 1.0; bool on; const double target = target_.load(std::memory_order_relaxed);
        if (drive_ == Drive::External) { on = play_.load(std::memory_order_acquire); v = speed_.load(std::memory_order_relaxed); }
        else {
            if (!running_ && end > 0 && reserve >= target) {
                // Au départ, ne garder que la réserve voulue : la latence reste celle demandée.
                if (reserve > target + kBlock) { pos_ = double(end) - target; }
                running_ = true; filtered_ = double(end) - pos_;
            }
            on = running_;
            if (on) {
                filtered_ += (reserve - filtered_) * n / (2.0 * kRate);
                if (filtered_ - target > 0.045 * kRate && reserve - target > 0.045 * kRate) { pos_ = double(end) - target; filtered_ = target; gain_ = 0; }   // trop en retard : recaler d'un coup
                double d = (filtered_ - target) / kRate * 0.1;
                d = d > 0.005 ? 0.005 : d < -0.005 ? -0.005 : d;
                v = (d < 0.0002 && d > -0.0002) ? 1.0 : 1 + d;
            }
        }
        const bool enough = on && double(end) - pos_ >= n * v + 3;
        if (on && !enough) { under_.fetch_add(1, std::memory_order_relaxed); if (drive_ == Drive::Speaker) running_ = false; }
        record(n, enough);
        if (enough) {
            const bool exact = v == 1.0 && pos_ == double(int64_t(pos_));
            for (int k = 0; k < n; ++k) {
                const double p = pos_ + k * v; const int64_t f = int64_t(p); const float t = float(p - double(f));
                for (int c = 0; c < kChannels; ++c) {
                    float y = at(f, c);
                    if (!exact) {   // Hermite à 4 points
                        const float a = at(f - 1, c), b = at(f + 1, c), d = at(f + 2, c);
                        const float c1 = 0.5f * (b - a), c2 = a - 2.5f * y + 2 * b - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (y - b);
                        y = ((c3 * t + c2) * t + c1) * t + y;
                    }
                    last_[c] = y;
                    gainTo(1.f);
                    y *= gain_;
                    out[k * kChannels + c] = int16_t(y > 32767.f ? 32767.f : y < -32768.f ? -32768.f : y < 0 ? y - 0.5f : y + 0.5f);
                }
            }
            pos_ += n * v; publish();
        } else {
            if (on) concealed_.fetch_add(uint64_t(n), std::memory_order_relaxed);
            for (int k = 0; k < n; ++k) for (int c = 0; c < kChannels; ++c) { gainTo(0.f); out[k * kChannels + c] = int16_t(last_[c] * gain_); }
        }
        out_.fetch_add(n, std::memory_order_release);
    }
    void gainTo(float g) { const float s = 1.f / 192; if (gain_ < g) gain_ = gain_ + s > g ? g : gain_ + s; else if (gain_ > g) gain_ = gain_ - s < g ? g : gain_ - s; }  // 2 ms, contre les claquements
    void record(int n, bool ok) {
        const uint32_t h = mapHead_.load(std::memory_order_relaxed); Map& m = map_[h % kMap];
        const uint32_t v = m.ver.load(std::memory_order_relaxed);
        m.ver.store(v + 1, std::memory_order_relaxed); std::atomic_thread_fence(std::memory_order_release);
        const int64_t f = int64_t(pos_);
        m.out.store(out_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        m.us.store(ok ? captureOf(uint32_t(f / kBlock)) + (f % kBlock) * 1000000 / kRate : INT64_MIN, std::memory_order_relaxed);
        m.n.store(n, std::memory_order_relaxed);
        m.ver.store(v + 2, std::memory_order_release);
        mapHead_.store(h + 1, std::memory_order_release);
    }

    Slot slots_[kSlots]; Map map_[kMap];
    std::atomic<uint32_t> mapHead_{0}, end_{0};
    std::atomic<int64_t> read_{0}, out_{0}, skip_{INT64_MIN};
    std::atomic<bool> play_{false}; std::atomic<double> speed_{1.0};
    std::atomic<uint64_t> under_{0}, concealed_{0}, lost_{0};
    // fil réseau
    bool started_ = false, any_ = false; uint32_t next_ = 0, newest_ = 0;
    // rappel audio
    const Drive drive_; std::atomic<double> target_;
    double pos_ = 0, filtered_ = 0; bool running_ = false, positioned_ = false; float gain_ = 0, last_[kChannels]{};
};
}  // namespace tvson
