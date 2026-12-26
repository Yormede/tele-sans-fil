// Écart entre l'horloge de l'émetteur et l'horloge locale, par allers-retours (style NTP).
// Tout est en microsecondes. Aucune allocation, aucun verrou : utiliser depuis un seul fil.
#pragma once
#include <cstdint>

namespace tvson {

class ClockEstimator {
public:
    // t0 : envoi local, t1 : réception chez l'émetteur, t2 : réponse de l'émetteur, t3 : retour local.
    // Renvoie false si l'échange est incohérent.
    bool exchange(int64_t t0, int64_t t1, int64_t t2, int64_t t3) {
        const int64_t rtt = (t3 - t0) - (t2 - t1);
        if (rtt < 0 || t3 < t0 || t2 < t1) return false;
        Sample& s = samples_[next_++ % kSize];
        s.local = t0 + (t3 - t0) / 2;
        s.offset = ((t1 - t0) + (t2 - t3)) / 2;
        s.rtt = rtt;
        if (count_ < kSize) ++count_;
        fit();
        return true;
    }
    bool ready() const { return count_ >= 4; }
    int64_t bestRttUs() const { return best_; }
    // Borne d'erreur due à une asymétrie du réseau, inconnue par principe.
    int64_t maxErrorUs() const { return best_ / 2; }
    int64_t offsetAt(int64_t localUs) const { return base_ + int64_t(slope_ * double(localUs - ref_)); }
    int64_t toRemote(int64_t localUs) const { return localUs + offsetAt(localUs); }
    int64_t toLocal(int64_t remoteUs) const { return remoteUs - offsetAt(remoteUs - base_); }

private:
    static constexpr int kSize = 128;
    struct Sample { int64_t local = 0, offset = 0, rtt = 0; };

    void fit() {
        best_ = INT64_MAX;
        for (int i = 0; i < count_; ++i) if (samples_[i].rtt < best_) best_ = samples_[i].rtt;
        // Les échanges lents sont ceux que le Wi-Fi a retardés, souvent dans un seul sens : on les écarte.
        const int64_t limit = best_ + best_ / 4 + 200;
        ref_ = samples_[(next_ - 1) % kSize].local;
        const int64_t zero = samples_[(next_ - 1) % kSize].offset;
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, lo = 0;
        for (int i = 0; i < count_; ++i) {
            if (samples_[i].rtt > limit) continue;
            const double x = double(samples_[i].local - ref_), y = double(samples_[i].offset - zero);
            n += 1; sx += x; sy += y; sxx += x * x; sxy += x * y;
            if (x < lo) lo = x;
        }
        if (n < 1) return;
        const double d = n * sxx - sx * sx;
        slope_ = (n >= 8 && lo < -5e6 && d > 0) ? (n * sxy - sx * sy) / d : 0.0;
        if (slope_ > 5e-4) slope_ = 5e-4;      // 500 ppm : au-delà, ce n'est plus une dérive de quartz
        if (slope_ < -5e-4) slope_ = -5e-4;
        base_ = zero + int64_t((sy - slope_ * sx) / n);
    }

    Sample samples_[kSize];
    unsigned next_ = 0;
    int count_ = 0;
    int64_t best_ = INT64_MAX, base_ = 0, ref_ = 0;
    double slope_ = 0;
};

}  // namespace tvson
