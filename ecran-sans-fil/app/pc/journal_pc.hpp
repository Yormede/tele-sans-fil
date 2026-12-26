// Ligne du journal côté PC : ce qui part, et ce que la télé en dit.
#pragma once
#include "../commun/journal.hpp"
#include "moteur.hpp"

class PcTrace {
public:
    std::string line(const EngineStatus& s) {
        if (!s.running) return "";
        FILETIME a, b, k, u; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u); auto v = [](FILETIME f) { return (uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 10000; }; const uint64_t cpu = v(k) + v(u);
        const auto& r = s.tv; char t[600];
        std::snprintf(t, sizeof t, "lie=%d images=%lld paquets=%lld renvoyes=%lld debit=%.0f/%d encodage=%.1f cpu=%llu trou=%.0f/%.0f | tele : affichees=%u jetees=%u image=%.0f/%.0f son=%.0f ecart=%.1f arrets=%u manques=%u perdus=%u abandon=%u aller-retour=%.1f etat=%d bloque=%d | etapes ms : attente=%.1f encodage=%.1f trajet=%.1f reception=%.1f file=%.1f decodage=%.1f affichage=%.1f",
            s.connected, (long long)(s.frames - f_), (long long)(s.sent - s_), (long long)(s.resent - r_), s.mbps, s.kbps / 1000, s.encodeMs, (unsigned long long)((cpu - c_) / 10), s.gapIn, s.gapOut, r.shown, r.dropped, r.totalP50 / 10., r.totalP99 / 10., r.audioTotal / 10., r.avError / 10., r.stalls, r.underruns, r.missing, r.abandoned, r.rtt / 10., int(r.state), int(r.blocked), s.ageMs, s.encodeMs, r.reach ? r.reach / 10. - s.ageMs - s.encodeMs : 0., r.fill / 10., r.hold / 10., r.decodeP50 / 10., r.show / 10.);
        f_ = s.frames; s_ = s.sent; r_ = s.resent; c_ = cpu; return t;
    }
private:
    uint64_t f_ = 0, s_ = 0, r_ = 0, c_ = 0;
};
