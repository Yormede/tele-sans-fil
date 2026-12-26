// « Même niveau que YouTube » : amène doucement le son vers -14 LUFS (niveau visé par YouTube), sans retard ajouté.
// Mesure pondérée K (ITU-R BS.1770), silences ignorés, gain lent, puis limiteur qui voit tout le bloc de 5 ms avant de l'envoyer.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
namespace tvson {
class Leveler {
public:
    std::atomic<bool> enabled{false};
    void process(int16_t* p, int n) {   // stéréo entrelacée, 48 kHz
        double e = 0; float peak = 0;
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) { const float x = p[2 * i + c] / 32768.f; peak = std::max(peak, std::abs(x)); const double y = hp_[c].run(shelf_[c].run(x)); e += y * y; }
        const double dt = n / 48000.0, power = e / n;
        // Fenêtre de 400 ms pour décider si quelque chose joue, puis moyenne d'environ 10 s (plus courte au début).
        short_ += (power - short_) * std::min(1.0, dt / 0.4); const double now = lufs(short_);
        if (now > -50 && (heard_ < 3 || now > lufs(mean_) - 20)) { heard_ += dt; mean_ += (power - mean_) * std::min(1.0, dt / std::min(10.0, std::max(dt, heard_))); quiet_ = 0; }
        else if ((quiet_ += dt) > 5 && now > -50) { heard_ = 0; mean_ = short_; }   // autre source, nettement plus faible
        const bool on = enabled.load(std::memory_order_relaxed);
        const double want = !on ? 0 : heard_ < 1 ? db_ : std::max(-6.0, std::min(12.0, kTarget - lufs(mean_)));
        db_ += std::max(-3 * dt, std::min(1.5 * dt, want - db_));
        if (!on && std::abs(db_) < 0.01 && env_ > 0.999f) { db_ = 0; last_ = 1; env_ = 1; return; }   // éteint : son intact, bit à bit
        // Dans les pauses, le relèvement se retire : sinon le souffle de fond monterait avec les voix.
        fast_ += (power - fast_) * std::min(1.0, dt / 0.03); const double open = std::max(0.0, std::min(1.0, (lufs(std::max(fast_, power)) + 60) / 8));
        open_ += (open - open_) * std::min(1.0, dt / (open > open_ ? 0.01 : 0.3));
        const float g = float(std::pow(10, (db_ > 0 ? db_ * open_ : db_) / 20)), top = peak * g, need = top > kCeiling ? kCeiling / top : 1.f;
        env_ = std::min(need, env_ + (1 - env_) * float(std::min(1.0, dt / 0.15)));
        const float to = g * env_, from = last_; last_ = to;
        for (int i = 0; i < n; ++i) { const float k = to < from ? from + (to - from) * std::min(1.f, float(i + 1) / 48) : from + (to - from) * float(i + 1) / n;
            for (int c = 0; c < 2; ++c) p[2 * i + c] = int16_t(std::lround(std::max(-kCeiling, std::min(kCeiling, p[2 * i + c] / 32768.f * k)) * 32767)); }
    }
    double gainDb() const { return db_; }
    static constexpr double kTarget = -14;
private:
    static constexpr float kCeiling = 0.891f;   // -1 dBFS
    static double lufs(double p) { return p > 1e-12 ? -0.691 + 10 * std::log10(p) : -120; }
    struct Biquad { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0; double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    Biquad shelf_[2] = {{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585}, {1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585}};
    Biquad hp_[2] = {{1, -2, 1, -1.99004745483398, 0.99007225036621}, {1, -2, 1, -1.99004745483398, 0.99007225036621}};
    double short_ = 0, mean_ = 0, heard_ = 0, quiet_ = 0, db_ = 0, fast_ = 0, open_ = 0; float env_ = 1, last_ = 1;
};
}
