// Essaie l'encodeur de chaque carte graphique sur une image animée. essai_encodeurs LxH dossier
#include "../pc/video.hpp"
#include <algorithm>
#include <cstdio>
int main(int c, char** v) { if (c < 3) return 2; CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION); timeBeginPeriod(1); int w = 0, h = 0; sscanf_s(v[1], "%dx%d", &w, &h);
    for (int r = 0; r < 2; ++r) { Capture cap; cap.synthetic(0, w - r * 2, h); cap.paint(1); Encoder e; e.openBest(cap, w - r * 2, h, 60, 60000, true, [](const Encoded&) {}); printf("choix : %s (%s)\n", e.name.c_str(), e.choice.c_str()); }
    if (c > 3) return 0;
    for (UINT a = 0; a < 3; ++a) for (auto path : {Encoder::Path::Media, Encoder::Path::Amd, Encoder::Path::Nvidia}) try { Capture cap; cap.synthetic(a, w, h); const std::string p = std::string(v[2]) + "/enc" + std::to_string(a) + (path == Encoder::Path::Nvidia ? "n" : path == Encoder::Path::Amd ? "a" : "m") + ".h26x"; FILE* f = fopen(p.c_str(), "wb"); std::mutex m; std::vector<double> t; size_t n = 0; int keys = 0, sent = 0;
        Encoder e; e.open(cap, w, h, 60, 60000, [&](const Encoded& x) { std::lock_guard<std::mutex> l(m); t.push_back(double(nowUs() - x.startUs) / 1000); fwrite(x.data, 1, x.size, f); n += x.size; keys += x.key; }, path); std::vector<int64_t> cv, cp;
        const int64_t t0 = nowUs(); for (int i = 0; i < 180; ++i) { cap.paint(i); sent += e.encode(nowUs(), i == 0 || i == 90, 30); cv.push_back(e.convertUs); cp.push_back(e.copyUs); while (nowUs() < t0 + (i + 1) * 16667ll) Sleep(1); } Sleep(150); printf("%s", e.notes.c_str()); const std::string nm = e.name; const bool hv = e.hevc, hw = e.hardware; e.close(); fclose(f); std::sort(t.begin(), t.end());
        std::sort(cv.begin(), cv.end()); std::sort(cp.begin(), cp.end()); if (cp[90]) printf("  conversion et lecture %.2f ms, copie memoire %.2f ms\n", cv[90] / 1000., cp[90] / 1000.);
        printf("%s : %s %s %s, %d envoyees, %zu sorties, %d cles, mediane %.2f ms, p99 %.2f ms, %.0f Mbit/s\n", cap.gpu.c_str(), nm.c_str(), hv ? "HEVC" : "H.264", hw ? "materiel" : "logiciel", sent, t.size(), keys, t.empty() ? 0 : t[t.size() / 2], t.empty() ? 0 : t[t.size() * 99 / 100], double(n) * 8 / 3e6);
    } catch (const std::exception& x) { if (a < 3) printf("carte %u : %s\n", a, x.what()); } }
