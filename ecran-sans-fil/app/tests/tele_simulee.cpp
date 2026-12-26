// Télé simulée sur ce PC, pour essayer la vraie interface. Écrit le code d'association dans build/code.txt.
#include "fausse_tele.hpp"
int main(int c, char** v) { timeBeginPeriod(1); setvbuf(stdout, nullptr, _IONBF, 0); FakeDecoder d; FakeAudio a; Receiver r(d, a); r.link.name = "Télé simulée"; if (!r.open(kPort, true)) { printf("port pris\n"); return 1; }
    const int64_t end = nowUs() + (c > 1 ? atoi(v[1]) : 60) * 1000000ll; int64_t say = 0; bool ok = false;
    while (nowUs() < end) { r.step(nowUs, 1); if (nowUs() < say) continue; say = nowUs() + 1000000; const auto s = r.status(); if (s.pairing == 2) { FILE* f = fopen("build/code.txt", "w"); fputs(s.code.c_str(), f); fclose(f); if (!ok) { ok = true; r.userAccept(); } } printf("connecte=%d association=%d images=%u jetees=%u volume=%u decalage=%d verrouille=%d son=%.1f\n", s.connected, s.pairing, s.report.shown, s.report.dropped, s.cfg.volume, s.cfg.offsetMs, s.cfg.locked, s.report.audioTotal / 10.); } }
