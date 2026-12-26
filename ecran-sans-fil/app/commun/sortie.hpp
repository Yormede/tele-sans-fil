// La sortie son sur son propre fil. Si le service son du système se bloque ou redémarre, ni la liaison ni l'image
// n'attendent. follow : le son est alors consommé en silence, au même rythme, pour que l'image continue (mode rapide).
// Sans follow (mode verrouillé), stalledUs dit depuis quand rien ne joue, et l'image s'arrête avec le son.
#pragma once
#include "horloge.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>
namespace tvson {
class AudioOut {
public:
    virtual ~AudioOut() = default;
    virtual bool open(std::function<void(int16_t*, int)> render) = 0;
    virtual bool timestamp(int64_t& frame, int64_t& localUs) = 0;        // l'échantillon frame est entendu à localUs
    virtual bool failed() const = 0;
    virtual void close() = 0;
};
class ThreadedOut : public AudioOut {
public:
    explicit ThreadedOut(AudioOut& o) : o_(o) {}
    ~ThreadedOut() override { { std::lock_guard<std::mutex> l(m_); quit_ = true; render_ = nullptr; } cv_.notify_all(); if (work_.joinable()) work_.join(); if (pump_.joinable()) pump_.join(); }
    // Ces quatre fonctions n'attendent jamais le système.
    bool open(std::function<void(int16_t*, int)> r) override {
        std::lock_guard<std::mutex> l(m_); render_ = std::move(r); rendered_ = 0; fresh_ = false; last_ = openAt_ = now(); resync();
        if (!work_.joinable()) { work_ = std::thread([this] { work(); }); pump_ = std::thread([this] { pump(); }); } cv_.notify_all(); return true;
    }
    bool timestamp(int64_t& f, int64_t& us) override { std::lock_guard<std::mutex> l(m_); if (!fresh_) return false; fresh_ = false; f = f_; us = at_; return true; }
    bool failed() const override { return false; }   // réparé ici
    void close() override { std::lock_guard<std::mutex> l(m_); render_ = nullptr; fresh_ = false; idle_ = now(); }
    void follow(bool f) { std::lock_guard<std::mutex> l(m_); if (f && !follow_ && now() - last_ > 80000) last_ = now() - 80000; follow_ = f; }
    int64_t stalledUs() { std::lock_guard<std::mutex> l(m_); if (!render_) return 0; const int64_t d = now() - last_; return d > (ran_ ? 80000 : 2000000) ? d : 0; }
    bool sounding() { std::lock_guard<std::mutex> l(m_); return lastReal_ && now() - lastReal_ < 60000; }   // la vraie sortie joue
    std::atomic<int> repairs{0};
    std::atomic<int> testStall{0};                                // essais : bloque le fil du son tant de ms, puis déclare la sortie perdue
private:
    static int64_t now() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void resync() { base_ = total_ - rendered_; from_ = total_; }
    void real(int16_t* p, int n, uint32_t s) {
        std::lock_guard<std::mutex> l(m_);
        if (s != stream_ || dead_ || !render_) { std::fill(p, p + 2 * n, int16_t(0)); if (s == stream_) { total_ += n; if (render_) resync(); } return; }
        if (virtual_) { virtual_ = false; resync(); }
        render_(p, n); total_ += n; rendered_ += n; last_ = lastReal_ = now(); ran_ = true;
    }
    void work() {
        bool up = false; int64_t retry = 0;
        for (;;) {
            bool want; { std::unique_lock<std::mutex> l(m_); cv_.wait_for(l, std::chrono::milliseconds(up || render_ ? 10 : 200)); if (quit_) break; want = bool(render_) || (up && now() - idle_ < 1500000); }   // courte pause : la sortie reste ouverte
            if (const int ms = up ? testStall.exchange(0) : 0) { { std::lock_guard<std::mutex> l(m_); dead_ = true; } std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
            bool lost; { std::lock_guard<std::mutex> l(m_); lost = dead_; }
            if (up && (!want || lost || o_.failed())) { { std::lock_guard<std::mutex> l(m_); ++stream_; } if (want) ++repairs; o_.close(); up = false; retry = 0; }
            if (!up && want && now() - retry > 500000) {
                uint32_t s; { std::lock_guard<std::mutex> l(m_); s = ++stream_; dead_ = false; total_ = 0; resync(); }
                up = o_.open([this, s](int16_t* p, int n) { real(p, n, s); }); retry = now();
            }
            int64_t f, us; if (up && now() - poll_ > 15000) { poll_ = now(); if (o_.timestamp(f, us)) { std::lock_guard<std::mutex> l(m_); if (render_ && !virtual_ && f >= from_) { f_ = f - base_; at_ = us; fresh_ = true; lag_ = (total_ - f) * 1000000 / 48000 - (now() - us); } } }
        }
        if (up) o_.close();
    }
    // Sortie muette depuis plus de 80 ms : on avance quand même, à l'heure, pour que l'image continue.
    void pump() {
        std::vector<int16_t> b(480);
        for (;;) {
            std::unique_lock<std::mutex> l(m_); if (cv_.wait_for(l, std::chrono::milliseconds(5), [this] { return quit_; })) return;
            const int64_t t = now(); if (!render_ || !follow_) continue; if (!ran_ && t - openAt_ < 2000000) { last_ = t; continue; } if (!virtual_ && t - last_ < 80000) continue;
            virtual_ = true;
            for (int i = 0; i < 40 && t - last_ >= 5000; ++i) { render_(b.data(), 240); rendered_ += 240; last_ += 5000; }
            f_ = rendered_; at_ = last_ + lag_; fresh_ = true;
        }
    }
    AudioOut& o_; std::thread work_, pump_; std::mutex m_; std::condition_variable cv_; std::function<void(int16_t*, int)> render_;
    bool quit_ = false, fresh_ = false, follow_ = true, virtual_ = false, ran_ = false, dead_ = false; uint32_t stream_ = 0;
    int64_t total_ = 0, rendered_ = 0, base_ = 0, from_ = 0, f_ = 0, at_ = 0, last_ = 0, lastReal_ = 0, lag_ = 115000, idle_ = 0, poll_ = 0, openAt_ = 0;
};
}
