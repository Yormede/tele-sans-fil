// Chaîne HDR10 hors ligne : mire en scRGB, conversion, encodage HEVC Main10 sur chaque carte, au rythme de 60 images par seconde.
//   essai_hdr <dossier> [kbps] ; à vérifier ensuite avec verifier_hdr.py
#include "../pc/video.hpp"
#include <DirectXPackedVector.h>
#include <cmath>
#include <cstdio>
using DirectX::PackedVector::XMConvertFloatToHalf;
struct C3 { double r, g, b; };
static C3 to709(int prim, C3 c) {   // 0 : BT.709, 1 : P3, 2 : BT.2020 ; lumière linéaire
    static const double P3[9] = {1.2249401763, -0.2249401763, 0, -0.0420569547, 1.0420569547, 0, -0.0196375546, -0.0786360456, 1.0982736001}, B20[9] = {1.6604910021, -0.5876411388, -0.0728498633, -0.1245504745, 1.1328998971, -0.0083494226, -0.0181507634, -0.1005788980, 1.1187296614};
    if (!prim) return c; const double* m = prim == 1 ? P3 : B20; return {m[0] * c.r + m[1] * c.g + m[2] * c.b, m[3] * c.r + m[4] * c.g + m[5] * c.b, m[6] * c.r + m[7] * c.g + m[8] * c.b};
}
int wmain(int n, wchar_t** a) try {
    if (n < 2) return 2; CoInitializeEx(nullptr, COINIT_MULTITHREADED); MFStartup(MF_VERSION); timeBeginPeriod(1); const int W = 3840, H = 2160, S = 200, kbps = n > 2 ? _wtoi(a[2]) : 60000; const std::wstring dir = a[1];
    std::vector<uint16_t> px(size_t(W) * H * 4); auto put = [&](int x, int y, C3 c) { uint16_t* p = &px[(size_t(y) * W + x) * 4]; p[0] = XMConvertFloatToHalf(float(c.r / 80)); p[1] = XMConvertFloatToHalf(float(c.g / 80)); p[2] = XMConvertFloatToHalf(float(c.b / 80)); p[3] = XMConvertFloatToHalf(1); };
    FILE* t = _wfopen((dir + L"\\mire.csv").c_str(), L"w"); fprintf(t, "type,x,y,r,g,b\n"); auto patch = [&](int col, int row, const char* k, C3 c) { for (int y = row * S; y < (row + 1) * S; ++y) for (int x = col * S; x < (col + 1) * S; ++x) put(x, y, c); fprintf(t, "%s,%d,%d,%.6f,%.6f,%.6f\n", k, col * S + S / 2, row * S + S / 2, c.r, c.g, c.b); };
    unsigned s = 7; for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { s = s * 1664525u + 1013904223u; const double v = y < 6 * S ? 0 : 60 + double(s >> 24) * .4; put(x, y, {v, v * .8, v * .5}); }
    const double gris[] = {0, .01, .1, .5, 1, 5, 10, 50, 100, 203, 400, 600, 1000, 2000, 4000, 10000}; int i = 0; for (double v : gris) patch(i++, 0, "gris", {v, v, v});
    const C3 teintes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}}; for (int p = 0; p < 3; ++p) for (int k = 0; k < 6; ++k) for (int f = 0; f < 2; ++f) { const double v = f ? 1000 : 100; const C3 c = teintes[k]; patch(p * 6 + k, 1 + f, p == 0 ? "709" : p == 1 ? "p3" : "2020", to709(p, {c.r * v, c.g * v, c.b * v})); }
    for (int y = 3 * S; y < 5 * S; ++y) for (int x = 0; x < W; ++x) { const double v = 1000.0 * x / W; put(x, y, {v, v, v}); } fprintf(t, "rampe,0,%d,1000,0,0\n", 4 * S); fclose(t);
    for (UINT ad = 0; ad < 4; ++ad) for (int h10 = 0; h10 < 2; ++h10) for (Encoder::Path p : {Encoder::Path::Amd, Encoder::Path::Nvidia}) try {
        Capture c; try { c.synthetic(ad, W, H, h10); } catch (...) { continue; } if (p == Encoder::Path::Amd && !Amf::supports(c.luid)) continue; if (c.gpu.find("Basic") != std::string::npos) continue;
        ComPtr<ID3D11Texture2D> src; if (h10) { D3D11_TEXTURE2D_DESC d; c.image()->GetDesc(&d); D3D11_SUBRESOURCE_DATA sd{px.data(), W * 8, 0}; hr(c.dev->CreateTexture2D(&d, &sd, &src), "mire"); }
        const std::string nm = std::string(p == Encoder::Path::Amd ? "amf" : "nvenc") + "_carte" + std::to_string(ad) + ".h265"; FILE* o = h10 ? _wfopen((dir + L"\\" + std::wstring(nm.begin(), nm.end())).c_str(), L"wb") : nullptr;
        std::mutex m; std::vector<double> ms; size_t tot = 0; Encoder e; e.open(c, W, H, 60, kbps, [&](const Encoded& x) { std::lock_guard<std::mutex> l(m); if (o) fwrite(x.data, 1, x.size, o); tot += x.size; ms.push_back((nowUs() - x.startUs) / 1000.); }, p);
        if (e.path != p) { printf("%s : repli, %s\n", nm.c_str(), e.notes.c_str()); continue; }
        int64_t due = nowUs(); for (int k = 0; k < 120; ++k) { while (nowUs() < due) Sleep(1); if (h10) { c.ctx->CopyResource(c.image(), src.Get()); const UINT y0 = 1200 + UINT(k * 8 % 600); D3D11_BOX b{0, y0, 0, UINT(W), y0 + 360, 1}; c.ctx->CopySubresourceRegion(c.image(), 0, 0, 1500, 0, src.Get(), 0, &b); } else c.paint(k); if (!e.encode(nowUs(), k == 0, 100)) printf("sautee\n"); due += 16667; }
        Sleep(200); const std::string en = e.name; e.close(); if (o) fclose(o); ms.erase(ms.begin(), ms.begin() + std::min<size_t>(20, ms.size())); std::sort(ms.begin(), ms.end()); if (ms.empty()) { printf("%s : rien\n", nm.c_str()); continue; }
        printf("%s %-60.60s median %.1f ms, p95 %.1f, %.0f Mbit/s\n", h10 ? "HDR10 " : "normal", en.c_str(), ms[ms.size() / 2], ms[ms.size() * 95 / 100], tot * 8. / 2 / 1e6); fflush(stdout);
    } catch (const std::exception& x) { printf("carte %u voie %d hdr %d : %s\n", ad, int(p), h10, x.what()); fflush(stdout); }
} catch (const std::exception& x) { printf("echec : %s\n", x.what()); return 1; }
