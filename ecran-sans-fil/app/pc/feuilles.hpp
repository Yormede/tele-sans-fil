// Ce qui est écrit sur les panneaux en verre : touche OK, menu, Jarvis, message court. Dessiné par Direct2D, hors du fil vidéo.
#pragma once
#include "verre.hpp"
#include <d2d1_1.h>
#include <dwrite_3.h>
#include <wincodec.h>
#pragma comment(lib, "d2d1")
#pragma comment(lib, "dwrite")
#pragma comment(lib, "windowscodecs")

struct Ligne { std::wstring nom, valeur; bool eteinte = false; };
struct Interface {   // tout ce que l'écran doit montrer, en unités 1080p
    std::wstring note;                                                          // message court en haut à gauche, plusieurs lignes possibles
    bool pause = false, lit = false; std::wstring titre, detail;                // capsule de la touche OK
    bool menu = false; std::wstring entete, aide; std::vector<Ligne> lignes; int choix = 0; std::wstring pied[3];
    bool jarvis = false; std::wstring dit, etat; float niveau = 0;
};

class Feuilles {
public:
    Feuilles() { hr(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2_.GetAddressOf()), "Direct2D"); hr(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(dw_.GetAddressOf())), "DirectWrite"); hr(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_)), "images"); }
    // Inter, livrée avec l'appli ; sans elle, la police de Windows.
    void police(const std::wstring& fichier) { ComPtr<IDWriteFontSetBuilder1> b; ComPtr<IDWriteFontFile> f; ComPtr<IDWriteFontSet> s; ComPtr<IDWriteFontCollection1> c; if (GetFileAttributesW(fichier.c_str()) == INVALID_FILE_ATTRIBUTES || FAILED(dw_->CreateFontSetBuilder(&b)) || FAILED(dw_->CreateFontFileReference(fichier.c_str(), nullptr, &f)) || FAILED(b->AddFontFile(f.Get())) || FAILED(b->CreateFontSet(&s)) || FAILED(dw_->CreateFontCollectionFromFontSet(s.Get(), &c)) || !c->GetFontFamilyCount()) return; fonts_ = c; nom_ = L"Inter"; }

    std::vector<Couche> fais(const Interface& i, int hauteur) {
        std::vector<Couche> v; u_ = float(hauteur) / 1080;
        if (i.menu) v.push_back(garde(L"menu", cleMenu(i), [&](Couche& c) { menu(c, i); }));
        else if (i.jarvis) v.push_back(garde(L"jarvis", i.dit + L"|" + i.etat + L"|" + std::to_wstring(int(i.niveau * 20)), [&](Couche& c) { jarvis(c, i); }));
        else if (i.pause) v.push_back(garde(L"pause", i.titre + L"|" + i.detail + (i.lit ? L"|1" : L"|0"), [&](Couche& c) { pause(c, i); }));
        if (!i.note.empty()) v.push_back(garde(L"note", i.note, [&](Couche& c) { note(c, i.note); }));
        return v;
    }

private:
    static constexpr UINT32 kBlanc = 0xffffff, kNuit = 0x06210f;
    static std::wstring cleMenu(const Interface& i) { std::wstring k = i.entete + L"|" + i.aide + L"|" + std::to_wstring(i.choix); for (auto& l : i.lignes) k += L"|" + l.nom + L"=" + l.valeur + (l.eteinte ? L"-" : L""); for (auto& p : i.pied) k += L"|" + p; return k; }
    template <class F> Couche garde(const wchar_t* nom, const std::wstring& cle, F f) {
        const std::wstring k = cle + L"@" + std::to_wstring(u_); for (auto& c : fait_) if (c.nom == nom) { if (c.cle == k) return c; c = Couche(); c.nom = nom; c.cle = k; f(c); return c; }
        Couche c; c.nom = nom; c.cle = k; f(c); fait_.push_back(c); return c;
    }
    ComPtr<IDWriteTextLayout> mots(const std::wstring& t, float taille, int graisse, float large = 4000, DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING, bool plusieurs = false) {
        ComPtr<IDWriteTextFormat> f; hr(dw_->CreateTextFormat(nom_.c_str(), fonts_.Get(), DWRITE_FONT_WEIGHT(graisse), DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, taille, L"fr", &f), "texte"); f->SetTextAlignment(al); f->SetWordWrapping(plusieurs ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!plusieurs) { ComPtr<IDWriteInlineObject> p; dw_->CreateEllipsisTrimmingSign(f.Get(), &p); const DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0}; f->SetTrimming(&tr, p.Get()); }
        ComPtr<IDWriteTextLayout> l; hr(dw_->CreateTextLayout(t.c_str(), UINT32(t.size()), f.Get(), large, 2000, &l), "texte"); return l;
    }
    static D2D1_SIZE_F taille(IDWriteTextLayout* l) { DWRITE_TEXT_METRICS m{}; l->GetMetrics(&m); return {std::ceil(m.widthIncludingTrailingWhitespace), std::ceil(m.height)}; }
    template <class F> void feuille(Couche& c, F f) {
        c.pw = std::max(1, int(std::lround(c.w * u_))); c.ph = std::max(1, int(std::lround(c.h * u_))); ComPtr<IWICBitmap> b; hr(wic_->CreateBitmap(UINT(c.pw), UINT(c.ph), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &b), "image");
        const auto p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96); rt_.Reset(); hr(d2_->CreateWicBitmapRenderTarget(b.Get(), p, &rt_), "dessin");
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); rt_->BeginDraw(); rt_->Clear(D2D1::ColorF(0, 0)); rt_->SetTransform(D2D1::Matrix3x2F::Scale(u_, u_)); f(); hr(rt_->EndDraw(), "dessin"); rt_.Reset();
        c.px = std::make_shared<std::vector<uint32_t>>(size_t(c.pw) * size_t(c.ph)); hr(b->CopyPixels(nullptr, UINT(c.pw) * 4, UINT(c.px->size() * 4), reinterpret_cast<BYTE*>(c.px->data())), "image");
    }
    ComPtr<ID2D1Brush> encre(UINT32 c, float a = 1) { ComPtr<ID2D1SolidColorBrush> b; rt_->CreateSolidColorBrush(D2D1::ColorF(c, a), &b); return b; }
    void ecris(IDWriteTextLayout* l, float x, float y, UINT32 c, float a = 1) { rt_->DrawTextLayout({x, y}, l, encre(c, a).Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP); }
    void bouton(float x, float y, float w, float h, bool vert) {
        const D2D1_ROUNDED_RECT r{{x, y, x + w, y + h}, h / 2, h / 2}; if (!vert) { rt_->FillRoundedRectangle(r, encre(kBlanc, .2f).Get()); return; }
        const D2D1_GRADIENT_STOP s[2] = {{0, D2D1::ColorF(0xc4ffba, .94f)}, {1, D2D1::ColorF(0x68de76, .78f)}}; ComPtr<ID2D1GradientStopCollection> k; ComPtr<ID2D1LinearGradientBrush> b; rt_->CreateGradientStopCollection(s, 2, &k); const float n = (w * .2588f + h * .9659f) / 2, mx = x + w / 2, my = y + h / 2;
        rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({mx - n * .2588f, my - n * .9659f}, {mx + n * .2588f, my + n * .9659f}), k.Get(), &b); rt_->FillRoundedRectangle(r, b.Get());
    }
    void note(Couche& c, const std::wstring& t) {
        auto l = mots(t, 28, 600, 1300, DWRITE_TEXT_ALIGNMENT_LEADING, true); const auto s = taille(l.Get()); c.x = c.y = 55; c.w = s.width + 69; c.h = s.height + 34; c.r = std::min(34.f, c.h / 2); feuille(c, [&] { ecris(l.Get(), 34, 17, kBlanc); });
    }
    void pause(Couche& c, const Interface& i) {
        auto a = mots(i.titre, 36, 700, 1000), b = mots(i.detail, 26, 500, 1000), m = mots(L"Menu", 30, 600), g = mots(L"Retour", 26, 500); const auto sa = taille(a.Get()), sb = taille(b.Get()), sm = taille(m.Get()), sg = taille(g.Get()); const float t = std::max(sa.width, sb.width), bw = sm.width + sg.width + 13 + 110;
        c.w = 21 + 94 + 34 + t + 34 + bw + 21; c.h = 136; c.r = 68; c.x = std::floor((1920 - c.w) / 2); c.y = 1080 - 55 - c.h;
        feuille(c, [&] {
            bouton(21, 21, 94, 94, true); auto k = encre(kNuit); if (i.lit) { rt_->FillRoundedRectangle({{55, 49, 64, 87}, 3, 3}, k.Get()); rt_->FillRoundedRectangle({{72, 49, 81, 87}, 3, 3}, k.Get()); }
            else { ComPtr<ID2D1PathGeometry> p; ComPtr<ID2D1GeometrySink> q; d2_->CreatePathGeometry(&p); p->Open(&q); q->BeginFigure({58, 48}, D2D1_FIGURE_BEGIN_FILLED); q->AddLine({58, 88}); q->AddLine({88, 68}); q->EndFigure(D2D1_FIGURE_END_CLOSED); q->Close(); rt_->FillGeometry(p.Get(), k.Get()); rt_->DrawGeometry(p.Get(), k.Get(), 3); }
            const float x = 149, y = 68 - (sa.height + sb.height) / 2; ecris(a.Get(), x, y, kBlanc); ecris(b.Get(), x, y + sa.height, kBlanc); const float bx = x + t + 34; bouton(bx, 21, bw, 94, false); ecris(m.Get(), bx + 55, 68 - sm.height / 2, kBlanc); ecris(g.Get(), bx + 55 + sm.width + 13, 69 - sg.height / 2, kBlanc, .75f);
        });
    }
    void menu(Couche& c, const Interface& i) {
        c.w = 680; c.h = 970; c.x = 1920 - 55 - c.w; c.y = 55; c.r = 68;
        feuille(c, [&] {
            auto t = mots(i.entete, 44, 700, 544); ecris(t.Get(), 68, 44, kBlanc); float y = 118; const float pas = std::min(80.f, 720.f / float(std::max<size_t>(1, i.lignes.size())));
            for (int n = 0; n < int(i.lignes.size()); ++n, y += pas) {
                const auto& l = i.lignes[size_t(n)]; const bool on = n == i.choix; if (on) bouton(34, y, 612, pas, !l.eteinte); const UINT32 k = on && !l.eteinte ? kNuit : kBlanc; const float a = l.eteinte ? .55f : 1; auto v = mots(l.valeur, 30, 500, 380); const auto sv = taille(v.Get()); auto q = mots(l.nom, 30, 600, 612 - 68 - 21 - sv.width); const auto sq = taille(q.Get());
                ecris(q.Get(), 68, y + (pas - sq.height) / 2, k, a); ecris(v.Get(), 612 - sv.width, y + (pas - sv.height) / 2, k, a);
            }
            // Pied : les mesures réelles, ou l'explication de la ligne choisie.
            auto b = mots(i.aide, 26, 500, 550, DWRITE_TEXT_ALIGNMENT_LEADING, true); const auto sb = taille(b.Get()); const float ph = i.aide.empty() ? 78 : std::max(78.f, sb.height + 26), py = 936 - ph; rt_->FillRoundedRectangle({{34, py, 646, 936}, 34, 34}, encre(0, .28f).Get());
            if (!i.aide.empty()) { ecris(b.Get(), 65, py + (ph - sb.height) / 2, kBlanc); return; }
            float large = 0; ComPtr<IDWriteTextLayout> p[3]; for (int n = 0; n < 3; ++n) { p[n] = mots(i.pied[n], 26, 600); large += taille(p[n].Get()).width; } float x = 68; for (int n = 0; n < 3; ++n) { const auto s = taille(p[n].Get()); ecris(p[n].Get(), x, py + (78 - s.height) / 2, kBlanc); x += s.width + (544 - large) / 2; }
        });
    }
    void jarvis(Couche& c, const Interface& i) {
        c.x = 89; c.w = 1742; auto an = mots(L"Retour : annuler", 30, 600); const auto sn = taille(an.Get()); const float bw = sn.width + 110, tx = 55 + 197 + 55, tw = c.w - tx - 55 - bw - 55; auto a = mots(i.dit, 42, 700, tw, DWRITE_TEXT_ALIGNMENT_LEADING, true), b = mots(i.etat, 28, 500, tw); const auto sa = taille(a.Get()), sb = taille(b.Get()); const float texte = (i.dit.empty() ? 0 : sa.height) + sb.height;
        c.h = std::max(156.f, texte + 68); c.r = std::min(78.f, c.h / 2); c.y = 1080 - 55 - c.h; const float m = c.h / 2;
        feuille(c, [&] {
            static const float f[10] = {.35f, .6f, .85f, .45f, 1, .65f, .4f, .75f, .5f, .3f}; for (int n = 0; n < 10; ++n) { const float h = 8 + 78 * f[n] * std::clamp(i.niveau, 0.f, 1.f), x = 55 + 21 * float(n); rt_->FillRoundedRectangle({{x, m - h / 2, x + 8, m + h / 2}, 4, 4}, encre(0x8bee85).Get()); }
            float y = m - texte / 2; if (!i.dit.empty()) { ecris(a.Get(), tx, y, kBlanc); y += sa.height; } ecris(b.Get(), tx, y, kBlanc); const float bx = c.w - 55 - bw; bouton(bx, m - 40, bw, 80, false); ecris(an.Get(), bx + 55, m - sn.height / 2, kBlanc);
        });
    }
    float u_ = 1; std::wstring nom_ = L"Segoe UI Variable Display"; ComPtr<ID2D1Factory> d2_; ComPtr<IDWriteFactory5> dw_; ComPtr<IWICImagingFactory> wic_; ComPtr<IDWriteFontCollection1> fonts_; ComPtr<ID2D1RenderTarget> rt_; std::vector<Couche> fait_;
};
