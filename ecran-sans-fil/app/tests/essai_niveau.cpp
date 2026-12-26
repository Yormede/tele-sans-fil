// Lit du PCM 16 bits stéréo 48 kHz (argument 1), écrit le résultat (argument 2), avec le niveau égalisé.
#include "../commun/niveau.hpp"
#include <cstdio>
#include <cstring>
int main(int c, char** v) { if (c < 3) return 2; FILE *f = fopen(v[1], "rb"), *o = fopen(v[2], "wb"); if (!f || !o) return 2; tvson::Leveler l; l.enabled = c < 4 || strcmp(v[3], "0"); int16_t b[480]; size_t n; double s = 0; int k = 0, big = 0; double prev = 0;
    while ((n = fread(b, 4, 240, f)) > 0) { l.process(b, int(n)); fwrite(b, 4, n, o); s += n / 48000.0; for (size_t i = 0; i < 2 * n; ++i) big = std::max(big, std::abs(int(b[i]))); if (int(s) / 15 > k) { k = int(s) / 15; printf("%ds %.1f dB ; ", int(s), l.gainDb()); } }
    printf("\nvariation %.1f, crete %.2f dBFS\n", l.gainDb() - prev, 20 * std::log10(big / 32768.0)); }
