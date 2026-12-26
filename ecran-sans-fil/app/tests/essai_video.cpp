// Capture et encode un écran réel pendant quelques secondes, écrit le flux, mesure les temps.
//   essai_video principal|virtuel LxH secondes fichier [kbps]
#include "../pc/ecran_virtuel.hpp"
#include "../pc/video.hpp"
#include <algorithm>
#include <cstdio>
int main(int c, char** v) try {
    if (c < 5) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION); timeBeginPeriod(1);
    int w = 0, h = 0; sscanf_s(v[2], "%dx%d", &w, &h); const int secs = atoi(v[3]), kbps = c > 5 ? atoi(v[5]) : 60000;
    { VirtualDisplay vd; std::wstring dev;
      if (!strcmp(v[1], "virtuel")) { const int64_t t = nowUs(); vd.open(w, h, 60); dev = vd.device(); printf("ecran virtuel pret en %.1f s\n", double(nowUs() - t) / 1e6); }
      for (auto& s : screens()) { printf("ecran %ls %dx%d principal=%d sur %s\n", s.device.c_str(), s.w, s.h, s.primary, s.gpu.c_str()); if (dev.empty() && s.primary) dev = s.device; }
      Capture cap; for (int i = 0;; ++i) try { cap.open(dev); break; } catch (...) { if (i > 20) throw; Sleep(200); }
      FILE* f = nullptr; fopen_s(&f, v[4], "wb"); std::mutex m; std::vector<double> enc; size_t bytes = 0; int keys = 0, out = 0;
      Encoder e; e.open(cap, w, h, 60, kbps, [&](const Encoded& x) { std::lock_guard<std::mutex> l(m); enc.push_back(double(nowUs() - x.startUs) / 1000); fwrite(x.data, 1, x.size, f); bytes += x.size; keys += x.key; ++out; });
      printf("encodeur : %s, %s, %dx%d, carte %s\n", e.name.c_str(), e.hevc ? "HEVC" : "H.264", e.w, e.h, cap.gpu.c_str());
      int fresh = 0, sent = 0, skipped = 0, lost = 0; const int64_t t0 = nowUs(); int64_t due = t0; std::vector<double> age;
      while (nowUs() - t0 < secs * 1000000ll) {
          int64_t cu = 0; const auto g = cap.next(16, cu); if (g == Capture::Got::Lost) { ++lost; break; }
          if (g == Capture::Got::New) { ++fresh; age.push_back(double(nowUs() - cu) / 1000); }
          if (nowUs() < due) Sleep(DWORD((due - nowUs()) / 1000)); due = std::max(due + 16667, nowUs() - 8000);
          if (e.encode(nowUs(), sent == 0 || sent == 120, 30)) ++sent; else ++skipped;
      }
      Sleep(200); e.close(); fclose(f); std::sort(enc.begin(), enc.end()); std::sort(age.begin(), age.end());
      printf("%d changements d'ecran, %d envoyees, %d sorties, %d sautees, %d cles, capture perdue %d\n", fresh, sent, out, skipped, keys, lost);
      if (!enc.empty()) printf("encodage : mediane %.2f ms, p99 %.2f ms, max %.2f ms ; %.1f Mbit/s\n", enc[enc.size() / 2], enc[enc.size() * 99 / 100], enc.back(), double(bytes) * 8 / secs / 1e6);
      if (!age.empty()) printf("affichage Windows -> capture : mediane %.2f ms, p99 %.2f ms\n", age[age.size() / 2], age[age.size() * 99 / 100]);
    }
    Sleep(500); printf("apres fermeture : %zu ecran(s)\n", screens().size()); return 0;
} catch (const std::exception& e) { printf("ECHEC : %s\n", e.what()); return 1; }
