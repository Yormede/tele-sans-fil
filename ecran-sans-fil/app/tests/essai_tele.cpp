// Essai sur la vraie télé, sans interface. La clé reste dans build/cle-essai (hors dépôt).
//   essai_tele associer IP [fichier du code]          affiche « CODE ? » et lit le code sur l'entrée standard
//   essai_tele IP nom verrouille|rapide|hp LxH kbps secondes [coupure]
// BUREAU=copie ou ecran2 : vrai écran du PC au lieu de la mire. RAMPE=0 : départ sans montée progressive.
// CALAGE=0 : envoi non calé sur l'affichage de la télé.
// Sinon, image animée générée : le bureau n'est ni filmé ni modifié. Écrit une ligne par seconde dans build/essai-tele.csv.
#include "../pc/journal_pc.hpp"
#include <cstdio>
int main(int c, char** v) try {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION); timeBeginPeriod(1); setvbuf(stdout, nullptr, _IONBF, 0); Engine e; tvson::Key k{};
    if (c >= 3 && !strcmp(v[1], "associer")) {
        if (!e.pairStart(v[2], "PC (essai)")) return 1;
        for (int i = 0; i < 100 && e.pairing() != tvson::PcLink::Pairing::Code; ++i) Sleep(100);
        if (e.pairing() != tvson::PcLink::Pairing::Code) { printf("pas de reponse\n"); return 1; }
        printf("CODE ?\n"); char t[32]{}; if (c > 3) { for (int i = 0; i < 400 && !t[0]; ++i) { Sleep(100); if (FILE* f = fopen(v[3], "r")) { if (!fgets(t, sizeof t, f)) t[0] = 0; fclose(f); } } remove(v[3]); } else if (!fgets(t, sizeof t, stdin)) return 1; t[strcspn(t, "\r\n")] = 0; if (!e.pairCode(t)) { printf("code refuse\n"); return 1; }
        for (int i = 0; i < 300 && e.pairing() != tvson::PcLink::Pairing::Done; ++i) Sleep(100);
        if (e.pairing() != tvson::PcLink::Pairing::Done) { printf("pas acceptee sur la tele\n"); return 1; }
        k = e.pairKey(); FILE* f = fopen("build/cle-essai", "wb"); fwrite(k.data(), 1, 32, f); fclose(f); printf("associee\n"); return 0;
    }
    if (c < 7) return 2;
    FILE* f = fopen("build/cle-essai", "rb"); if (!f || fread(k.data(), 1, 32, f) != 32) return 3; fclose(f);
    Settings s; s.hdr = getenv("HDR") != nullptr; if (getenv("PLAFOND")) s.topKbps = atoi(getenv("PLAFOND")); s.pattern = !getenv("BUREAU"); if (getenv("RAMPE")) s.ramp = atoi(getenv("RAMPE")) != 0; if (getenv("CALAGE")) s.phase = atoi(getenv("CALAGE")) != 0; if (getenv("MONTEE")) s.rampMs = atoi(getenv("MONTEE")); if (getenv("PLANCHER")) s.fillKbps = atoi(getenv("PLANCHER")); if (getenv("TAILLE")) s.fillSize = atoi(getenv("TAILLE")); s.kind = !strcmp(v[3], "hp") ? Settings::Speaker : getenv("BUREAU") && !strcmp(getenv("BUREAU"), "ecran2") ? Settings::Extend : Settings::Mirror; s.locked = !strcmp(v[3], "verrouille"); s.volume = getenv("VOLUME") ? atoi(getenv("VOLUME")) : 5;   // 5 : inaudible
    sscanf_s(v[4], "%dx%d", &s.w, &s.h); s.kbps = atoi(v[5]); const int secs = atoi(v[6]), cut = c > 7 ? atoi(v[7]) : 0;
    const int64_t t0 = nowUs(); e.start(v[1], k, s); int64_t up = 0, first = 0, many = 0; while (nowUs() - t0 < 25000000 && !many) { const auto x = e.status(); const int64_t t = nowUs(); if (!up && x.connected) up = t; if (!first && x.connected && x.tv.shown) first = t; if (x.connected && x.tv.shown >= 60) many = t; Sleep(10); } printf("liaison %lld ms, premiere image %lld ms, 60 images %lld ms (0 : jamais), mesure a 0,5 s pres\n", up ? (up - t0) / 1000 : 0ll, first ? (first - t0) / 1000 : 0ll, many ? (many - t0) / 1000 : 0ll);
    PcTrace trace; tvson::Journal jr; jr.start("build/journal-pc", [&] { return trace.line(e.traced()); }); FILE* o = fopen("build/essai-tele.csv", "a"); fseek(o, 0, SEEK_END); if (!ftell(o)) fprintf(o, "essai,s,connecte,affichees,jetees,total_p50,total_p99,decodage_p50,decodage_p99,encodage,rtt,son,ecart,arrets,manques_son,perdus,recuperes,abandonnes,mbps,cible\n");
    int back = -1; for (int i = 1; i <= secs; ++i) {
        if (cut && i == secs / 2) { printf("  coupure simulee cote PC, %d s\n", cut); e.simCut = true; Sleep(DWORD(cut) * 1000); e.simCut = false; const int64_t t = nowUs(); while (nowUs() - t < 15000000) { const auto x = e.status(); if (x.connected && x.tv.shown > 30 && x.tv.shown < 400) { back = int((nowUs() - t) / 1000); break; } Sleep(50); } printf("  reprise de l'image : %d ms\n", back); }
        Sleep(1000); const auto x = e.status(); const auto& r = x.tv; if (e.byTv) { printf("arrete depuis la tele\n"); break; }
        fprintf(o, "%s,%d,%d,%u,%u,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%u,%u,%u,%u,%u,%.1f,%d\n", v[2], i, x.connected, r.shown, r.dropped, r.totalP50 / 10., r.totalP99 / 10., r.decodeP50 / 10., r.decodeP99 / 10., x.encodeMs, r.rtt / 10., r.audioTotal / 10., r.avError / 10., r.stalls, r.underruns, r.missing, r.recovered, r.abandoned, x.mbps, x.kbps); fflush(o);
        if (i % (secs > 300 ? 60 : 10) == 0 || i == secs) printf("  %s %3ds co=%d vues=%u jetees=%u image=%.0f/%.0f decod=%.1f/%.1f encod=%.1f rtt=%.1f son=%.0f ecart=%.1f arrets=%u manques=%u perdus=%u abandon=%u renvoyes=%llu/%llu %.0f Mbit/s %s\n", v[2], i, x.connected, r.shown, r.dropped, r.totalP50 / 10., r.totalP99 / 10., r.decodeP50 / 10., r.decodeP99 / 10., x.encodeMs, r.rtt / 10., r.audioTotal / 10., r.avError / 10., r.stalls, r.underruns, r.missing, r.abandoned, (unsigned long long)x.resent, (unsigned long long)x.sent, x.mbps, x.error.c_str());
    }
    { const auto x = e.status(); printf("encodeur %s, hdr=%d, tele accepte hdr=%d, erreur « %s »\n%s\n", x.encoder.c_str(), x.hdr, int(x.tv.caps), x.error.c_str(), trace.line(x).c_str()); }
    jr.stop(); e.stop(); fclose(o); return 0;
} catch (const std::exception& e) { printf("ECHEC : %s\n", e.what()); return 1; }
