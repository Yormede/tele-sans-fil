// Appli PC : une fenêtre simple. Tout le travail est fait par Engine, sur ses propres fils.
#include "fenetres.hpp"
#include "journal_pc.hpp"
#include "local.hpp"
#include "muet.hpp"
#include "secours.hpp"
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <fstream>
#include <sstream>
#pragma comment(lib, "comctl32")
#pragma comment(lib, "crypt32")
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "shell32")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

enum Id { kIp = 100, kFindB, kPairB, kCode, kCodeB, kExtend, kMirror, kSpeak, kLocked, kFast, kQuality, kVolume, kOffset, kMute, kGo, kStats, kInfo, kTvLabel, kLevel, kSend, kBack, kFilm };
static HWND last = nullptr;   // dernière fenêtre utilisée hors de la nôtre
static HWND win, c[128]; static HFONT font, bold, big; static Engine engine; static LocalMute mute; static bool on = false, pairing = false; static UINT dpi = 96; static std::map<std::string, tvson::Key> keys; static std::string pairIp;
struct Quality { const wchar_t* name; int w, h, kbps; };
static const Quality q[] = {{L"4K, 60 Mbit/s", 3840, 2160, 60000}, {L"4K légère, 35 Mbit/s", 3840, 2160, 35000}, {L"1440p, 40 Mbit/s", 2560, 1440, 40000}, {L"1080p, 25 Mbit/s", 1920, 1080, 25000}};

static std::wstring folder() { wchar_t* p = nullptr; std::wstring s; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) s = p; CoTaskMemFree(p); s += L"\\EcranSansFil"; CreateDirectoryW(s.c_str(), nullptr); return s; }
static std::string text(int i) { wchar_t b[256]; GetWindowTextW(c[i], b, 256); return utf8(b); }
static void set(int i, const std::wstring& s) { wchar_t b[1024]; GetWindowTextW(c[i], b, 1024); if (s != b) SetWindowTextW(c[i], s.c_str()); }
static bool checked(int i) { return SendMessageW(c[i], BM_GETCHECK, 0, 0) == BST_CHECKED; }
// Son et image : 0 rapide, 1 verrouillés, 2 film.
static int sync() { return checked(kFilm) ? 2 : checked(kLocked) ? 1 : 0; }
static void setSync(int v) { for (int i : {int(kFast), int(kLocked), int(kFilm)}) SendMessageW(c[i], BM_SETCHECK, (i == kFast ? 0 : i == kLocked ? 1 : 2) == v ? BST_CHECKED : BST_UNCHECKED, 0); }
static int slider(int i) { return int(SendMessageW(c[i], TBM_GETPOS, 0, 0)); }

// Clés d'association chiffrées par Windows pour cet utilisateur (DPAPI).
static void loadKeys() {
    // Association préparée à côté du programme : reprise au premier lancement, puis effacée.
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); std::wstring first(exe); first = first.substr(0, first.find_last_of(L'\\')) + L"\\association-initiale"; const std::wstring mine = folder() + L"\\associations";
    if (CopyFileW(first.c_str(), mine.c_str(), TRUE) || GetLastError() == ERROR_FILE_EXISTS) DeleteFileW(first.c_str());
    std::ifstream f(mine, std::ios::binary); std::string s((std::istreambuf_iterator<char>(f)), {}); if (s.empty()) return;
    DATA_BLOB in{DWORD(s.size()), reinterpret_cast<BYTE*>(s.data())}, out{}; if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    for (DWORD o = 0; o + 48 <= out.cbData; o += 48) { std::string ip(reinterpret_cast<char*>(out.pbData + o), strnlen(reinterpret_cast<char*>(out.pbData + o), 16)); memcpy(keys[ip].data(), out.pbData + o + 16, 32); }
    SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData);
}
static void saveKeys() {
    std::string s; for (auto& k : keys) { char b[48]{}; memcpy(b, k.first.data(), std::min<size_t>(15, k.first.size())); memcpy(b + 16, k.second.data(), 32); s.append(b, 48); }
    DATA_BLOB in{DWORD(s.size()), reinterpret_cast<BYTE*>(s.data())}, out{}; if (!CryptProtectData(&in, L"EcranSansFil", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    const std::wstring p = folder() + L"\\associations"; { std::ofstream f(p + L".tmp", std::ios::binary); f.write(reinterpret_cast<char*>(out.pbData), out.cbData); } MoveFileExW((p + L".tmp").c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING); LocalFree(out.pbData);
}
static void saveSettings() { std::ofstream f(folder() + L"\\reglages.txt"); f << text(kIp) << '\n' << (checked(kExtend) ? 0 : checked(kMirror) ? 1 : 2) << ' ' << sync() << ' ' << SendMessageW(c[kQuality], CB_GETCURSEL, 0, 0) << ' ' << slider(kVolume) << ' ' << slider(kOffset) << ' ' << checked(kMute) << ' ' << checked(kLevel); }
static void loadSettings() {
    std::ifstream f(folder() + L"\\reglages.txt"); std::string ip; int k = 0, l = 1, qi = 0, v = 80, o = 0, m = 0, e = 1; std::getline(f, ip); if (ip.empty() && !keys.empty()) ip = keys.begin()->first; f >> k >> l >> qi >> v >> o >> m; if (!(f >> e)) e = 1;
    SetWindowTextW(c[kIp], wide(ip).c_str()); CheckRadioButton(win, kExtend, kSpeak, kExtend + std::clamp(k, 0, 2)); setSync(std::clamp(l, 0, 2)); SendMessageW(c[kQuality], CB_SETCURSEL, WPARAM(std::clamp(qi, 0, 3)), 0); SendMessageW(c[kVolume], TBM_SETPOS, TRUE, std::clamp(v, 0, 100)); SendMessageW(c[kOffset], TBM_SETPOS, TRUE, std::clamp(o, -100, 100)); SendMessageW(c[kMute], BM_SETCHECK, WPARAM(m ? BST_CHECKED : BST_UNCHECKED), 0); SendMessageW(c[kLevel], BM_SETCHECK, WPARAM(e ? BST_CHECKED : BST_UNCHECKED), 0);
}
static void layout() {
    // La Copie ne dépasse jamais l'écran du PC : sa définition réelle est écrite, pour ne pas la confondre avec la 4K.
    { DEVMODEW m{}; m.dmSize = sizeof m; const Quality& x = q[std::clamp<LRESULT>(SendMessageW(c[kQuality], CB_GETCURSEL, 0, 0), 0, 3)]; if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &m)) { const int h = std::min<int>(x.h, int(m.dmPelsHeight)); set(kMirror, L"Copie (" + std::to_wstring(h) + L"p)"); } }
    EnableWindow(c[kSend], on && checked(kExtend)); EnableWindow(c[kBack], on && checked(kExtend));
    const bool paired = keys.count(text(kIp)) != 0; for (int i : {int(kCode), int(kCodeB)}) ShowWindow(c[i], pairing ? SW_SHOW : SW_HIDE);
    for (int i : {int(kIp), int(kFindB), int(kPairB), int(kExtend), int(kMirror), int(kSpeak), int(kLocked), int(kFast), int(kFilm), int(kQuality), int(kMute)}) EnableWindow(c[i], !on && !(pairing && i != kPairB));
    EnableWindow(c[kGo], on || (paired && !pairing)); set(kGo, on ? L"Arrêter" : L"Démarrer"); set(kPairB, pairing ? L"Annuler" : paired ? L"Associer à nouveau" : L"Associer");
    const bool sp = checked(kSpeak); if (sp) { EnableWindow(c[kQuality], FALSE); EnableWindow(c[kLocked], FALSE); EnableWindow(c[kFast], FALSE); EnableWindow(c[kFilm], FALSE); } EnableWindow(c[kOffset], !sp && sync() > 0);
}
// Demandes venues de ce PC. Appelé par le fil de Local : ne touche qu'au moteur, jamais à la fenêtre.
static std::atomic<bool> live{false};
static Local::Reponse local(const std::string& chemin, const Local::Json& d) {
    using winrt::Windows::Data::Json::JsonValueType; auto mot = [&](const wchar_t* k) { return std::wstring(d.GetNamedString(k, L"")); };
    if (chemin == "/jarvis") {
        engine.jarvisLa = true; const std::wstring e = mot(L"etat"); const wchar_t* dit = e == L"ecoute" ? L"Jarvis écoute" : e == L"reflexion" ? L"Jarvis réfléchit" : e == L"reponse" ? L"Jarvis répond" : e == L"ferme" ? L"" : nullptr; if (!dit) return {400, "{\"erreur\":\"etat : ecoute, reflexion, reponse ou ferme\"}"};
        const bool annule = engine.jarvis(dit, mot(L"texte").substr(0, 300), float(std::clamp(d.GetNamedNumber(L"niveau", 0), 0.0, 1.0)), *dit != 0); return {200, annule ? "{\"ok\":true,\"annule\":true}" : "{\"ok\":true,\"annule\":false}"};
    }
    const auto s = engine.status();
    if (chemin == "/etat") { static const char* const m[] = {"deuxieme-ecran", "copie", "haut-parleur"}; char b[500]; std::snprintf(b, sizeof b, "{\"diffusion\":%s,\"mode\":\"%s\",\"son\":\"%s\",\"volume\":%d,\"hdr\":%s,\"largeur\":%d,\"hauteur\":%d,\"retardImageMs\":%.0f,\"retardSonMs\":%.0f,\"effets\":{\"images\":\"indisponible\",\"lumieres\":\"indisponible\",\"hdrIa\":\"indisponible\"}}", live && s.connected ? "true" : "false", m[std::clamp(s.kind, 0, 2)], !s.locked ? "rapide" : s.film ? "film" : "verrouilles", s.volume, s.hdr ? "true" : "false", s.w, s.h, s.tv.totalP50 / 10., s.tv.audioTotal / 10.); return {200, b}; }
    if (chemin == "/commande") {
        if (d.HasKey(L"effets")) return {409, "{\"erreur\":\"effets pas encore disponibles\"}"}; if (!live) return {409, "{\"erreur\":\"aucune diffusion en cours\"}"};
        if (d.HasKey(L"volume")) engine.volume(std::clamp(int(d.GetNamedNumber(L"volume")), 0, 100));
        if (d.HasKey(L"son")) { const auto v = mot(L"son"); const int k = v == L"rapide" ? 0 : v == L"verrouilles" ? 1 : v == L"film" ? 2 : -1; if (k < 0 || !engine.sync(k)) return {400, "{\"erreur\":\"son : rapide, verrouilles ou film\"}"}; }
        if (d.HasKey(L"mode")) { const auto v = mot(L"mode"); const int k = v == L"deuxieme-ecran" ? 0 : v == L"copie" ? 1 : v == L"haut-parleur" ? 2 : -1; if (k < 0) return {400, "{\"erreur\":\"mode : deuxieme-ecran, copie ou haut-parleur\"}"}; engine.souhait = k; }
        return {};
    }
    return {404, "{\"erreur\":\"chemin inconnu\"}"};
}
static bool hdrWanted = false;
// Un écran que la télé peut recevoir est-il en HDR ? Copie : l'écran principal. Deuxième écran : celui de Parsec ne l'est jamais.
static bool screenHdr(bool mirror) {
    static ULONGLONG at = 0; static bool had = false; if (!mirror) return false; if (at && GetTickCount64() - at < 3000) return had; at = GetTickCount64(); had = false;
    UINT32 np = 0, nm = 0; if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm)) return false; std::vector<DISPLAYCONFIG_PATH_INFO> p(np); std::vector<DISPLAYCONFIG_MODE_INFO> m(nm); if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, p.data(), &nm, m.data(), nullptr)) return false;
    for (UINT32 i = 0; i < np; ++i) { const UINT32 k = p[i].sourceInfo.modeInfoIdx; if (k >= nm || m[k].sourceMode.position.x || m[k].sourceMode.position.y) continue; DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO c{}; c.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof c, p[i].targetInfo.adapterId, p[i].targetInfo.id}; if (!DisplayConfigGetDeviceInfo(&c.header)) had = c.advancedColorEnabled; }
    return had;
}
static Rescue rescue; static tvson::Journal journal; static Local port;   // détruit avant le moteur
static void halt(const wchar_t* why) { if (on) { const auto s = engine.status(); if (!s.screen.empty()) fenetres::bringBack(s.screen); } live = false; rescue.off(); engine.stop(); mute.off(); on = pairing = false; set(kInfo, why); set(kStats, L""); layout(); }
static void go() {
    if (on) { halt(L"Arrêté."); return; }
    const std::string ip = text(kIp); if (!keys.count(ip)) return;
    Settings s; s.kind = checked(kExtend) ? Settings::Extend : checked(kMirror) ? Settings::Mirror : Settings::Speaker; s.locked = sync() > 0; s.film = sync() == 2; const Quality& x = q[std::clamp<LRESULT>(SendMessageW(c[kQuality], CB_GETCURSEL, 0, 0), 0, 3)]; s.w = x.w; s.h = x.h; s.kbps = x.kbps; s.volume = slider(kVolume); s.offsetMs = slider(kOffset); s.level = checked(kLevel); s.hdr = hdrWanted;
    { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::ifstream f(std::filesystem::path(p).replace_filename(L"essais.txt")); std::string k; int v; while (f >> k >> v) if (k == "hdr") s.hdr = v != 0; else if (k == "plafond") s.topKbps = std::clamp(v, 0, 150000); }   // réglages à l'essai, à côté du programme, absents par défaut
    if (s.kind == Settings::Extend && !VirtualDisplay::installed()) { set(kInfo, L"Le deuxième écran a besoin du pilote Parsec Virtual Display, qui n'est pas installé. Le mode Copie marche sans lui."); return; }
    try { engine.byTv = false; engine.start(ip, keys[ip], s); on = live = true; rescue.on(); if (checked(kMute)) mute.on(); saveSettings(); } catch (const std::exception& e) { set(kInfo, wide(e.what())); } layout();
}
static void tick() {
    if (HWND f = GetForegroundWindow(); fenetres::movable(f)) last = f;
    if (pairing) {
        const auto p = engine.pairing();
        if (p == tvson::PcLink::Pairing::Waiting) set(kInfo, L"En attente de la télé. Ouvre l'appli Écran sans fil sur la télé.");
        else if (p == tvson::PcLink::Pairing::Code && IsWindowEnabled(c[kCodeB])) set(kInfo, L"Tape ici le code affiché sur la télé, puis appuie sur OK sur la télécommande.");
        else if (p == tvson::PcLink::Pairing::Failed) halt(L"Mauvais code : association annulée. Recommence.");
        else if (p == tvson::PcLink::Pairing::Done) { keys[pairIp] = engine.pairKey(); saveKeys(); halt(L"Télé associée. Tu peux démarrer."); saveSettings(); }
        return;
    }
    if (!on) {   // la télé associée montre nos réglages et peut lancer la diffusion
        const std::string ip = text(kIp); static std::string with; if (!keys.count(ip)) { if (engine.idling()) engine.stop(); return; } if (!engine.idling() || with != ip) { with = ip; engine.idle(ip, keys[ip]); }
        tvson::Home h; if (engine.wished(h)) { CheckRadioButton(win, kExtend, kSpeak, kExtend + h.mode); setSync(h.sync); SendMessageW(c[kVolume], TBM_SETPOS, TRUE, h.volume); if (h.hdr < 2) hdrWanted = h.hdr == 1; saveSettings(); layout(); if (h.extra & 1) { go(); return; } }
        h = tvson::Home(); h.mode = uint8_t(checked(kExtend) ? 0 : checked(kMirror) ? 1 : 2); h.sync = uint8_t(sync()); h.hdr = uint8_t(!screenHdr(checked(kMirror)) ? 2 : hdrWanted); h.volume = uint8_t(slider(kVolume)); h.extra = engine.jarvisLa ? 1 : 0; engine.home(h); return;
    }
    if (engine.byTv) { halt(L"Arrêté depuis la télé."); return; }
    if (const int m = engine.souhait.exchange(-1); m >= 0) { halt(L"Changement de mode…"); CheckRadioButton(win, kExtend, kSpeak, kExtend + m); go(); return; }   // choisi dans le menu de la télé
    const EngineStatus s = engine.status();
    if (const int now = s.film ? 2 : s.locked ? 1 : 0; sync() != now && !checked(kSpeak)) { setSync(now); saveSettings(); }   // changé depuis la télécommande
    if (slider(kVolume) != s.volume) { SendMessageW(c[kVolume], TBM_SETPOS, TRUE, s.volume); saveSettings(); }
    // Télé absente : le son du PC revient après 3 s, et on réessaie sans fin. Seul l'utilisateur arrête la diffusion.
    static int gone = 0; static bool heardHere = false; gone = s.connected ? 0 : gone + 1; if (checked(kMute)) { if (gone == 10) { mute.off(); heardHere = true; } else if (s.connected && heardHere) { heardHere = false; mute.on(); } }
    std::wstring i = wide(s.text); if (gone > 400 && !s.away) i = L"La télé ne répond plus. Je continue d'essayer ; clique sur Arrêter pour abandonner."; if (!s.error.empty()) i += L"  " + wide(s.error); if (!s.notice.empty()) i = wide(s.notice); if (s.connected && s.tv.blocked) i = s.tv.blocked == 1 ? L"La télé relance son affichage…" : L"L'image reste bloquée sur la télé. Appuie sur Accueil sur la télécommande, puis rouvre l'appli."; set(kInfo, i);
    if (!s.screen.empty()) {
        wchar_t t[200]{}; if (fenetres::movable(last)) GetWindowTextW(last, t, 200); std::wstring n = t; for (auto& ch : n) if (ch == L'&') ch = L'+'; if (n.size() > 24) n = n.substr(0, 23) + L"…";
        set(kSend, n.empty() ? L"Envoyer cette fenêtre sur la télé" : L"Envoyer sur la télé : " + n);
    }
    const auto& r = s.tv; wchar_t b[900]; const bool sp = checked(kSpeak);
    if (!s.connected) { set(kStats, L""); return; }
    if (sp) swprintf_s(b, L"Son : %.0f ms de latence, %u coupure(s)\r\nRéseau : %.1f ms aller-retour, %u paquets perdus, %u récupérés", r.audioTotal / 10., r.underruns, r.rtt / 10., r.missing, r.recovered);
    else if (!r.totalP50) swprintf_s(b, L"Image immobile, envoyée en %d x %d\r\nSon : %.0f ms\r\nRéseau : %.1f ms aller-retour, %u paquets perdus, %u récupérés\r\n%s, %s", s.w, s.h, r.audioTotal / 10., r.rtt / 10., r.missing, r.recovered, wide(s.encoder).c_str(), wide(s.gpu).c_str());
    else swprintf_s(b, L"Image : %d x %d, %.0f ms de latence, %.0f ms au pire (p99)\r\nSon : %.0f ms, écart avec l'image : %.0f ms\r\nEncodage : %.1f ms, décodage : %.1f ms\r\nDébit : %.0f Mbit/s sur %.0f visés\r\nRéseau : %.1f ms aller-retour, %u paquets perdus, %u récupérés\r\n%u images affichées, %u jetées, %u arrêts communs\r\n%s, %s", s.w, s.h, r.totalP50 / 10., r.totalP99 / 10., r.audioTotal / 10., r.avError / 10., s.encodeMs, r.decodeP50 / 10., s.mbps, s.kbps / 1000., r.rtt / 10., r.missing, r.recovered, r.shown, r.dropped, r.stalls, wide(s.encoder).c_str(), wide(s.gpu).c_str());
    set(kStats, b);
}
static void make(int id, const wchar_t* cls, const wchar_t* t, DWORD st, int x, int y, int w, int h, HFONT f = nullptr) {
    auto k = [](int v) { return MulDiv(v, int(dpi), 96); }; c[id] = CreateWindowExW(wcscmp(cls, L"EDIT") ? 0 : WS_EX_CLIENTEDGE, cls, t, WS_CHILD | WS_VISIBLE | st, k(x), k(y), k(w), k(h), win, HMENU(INT_PTR(id)), nullptr, nullptr); SendMessageW(c[id], WM_SETFONT, WPARAM(f ? f : font), TRUE);
}
static void create() {
    auto f = [](int s, int w) { return CreateFontW(-MulDiv(s, int(dpi), 72), 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); }; font = f(10, 400); bold = f(10, 600); big = f(12, 600);
    const DWORD tab = WS_TABSTOP, rad = BS_AUTORADIOBUTTON | WS_TABSTOP; int l = 90;
    make(kTvLabel, L"STATIC", L"Adresse de la télé", 0, 20, 18, 300, 20, bold); make(kIp, L"EDIT", L"", tab | ES_AUTOHSCROLL, 20, 42, 170, 26); make(kFindB, L"BUTTON", L"Chercher", tab, 200, 41, 90, 28); make(kPairB, L"BUTTON", L"Associer", tab, 298, 41, 142, 28);
    make(kCode, L"EDIT", L"", tab | ES_NUMBER | ES_CENTER, 200, 78, 90, 26); make(kCodeB, L"BUTTON", L"Valider le code", tab, 298, 77, 142, 28);
    make(l++, L"STATIC", L"Utiliser la télé comme", 0, 20, 116, 300, 20, bold); make(kExtend, L"BUTTON", L"Deuxième écran", rad | WS_GROUP, 20, 138, 135, 24); make(kMirror, L"BUTTON", L"Copie de l'écran", rad, 165, 138, 135, 24); make(kSpeak, L"BUTTON", L"Haut-parleur", rad, 310, 138, 130, 24);
    make(l++, L"STATIC", L"Son et image", 0, 20, 174, 300, 20, bold); make(kLocked, L"BUTTON", L"Verrouillés ensemble", rad | WS_GROUP, 20, 196, 165, 24); make(kFilm, L"BUTTON", L"Film, sans coupure", rad, 190, 196, 145, 24); make(kFast, L"BUTTON", L"Rapide", rad, 345, 196, 95, 24);
    make(l++, L"STATIC", L"Qualité", 0, 20, 235, 90, 20, bold); make(kQuality, L"COMBOBOX", L"", tab | CBS_DROPDOWNLIST | WS_VSCROLL, 170, 232, 270, 200); for (auto& x : q) SendMessageW(c[kQuality], CB_ADDSTRING, 0, LPARAM(x.name));
    make(l++, L"STATIC", L"Volume sur la télé", 0, 20, 270, 145, 20, bold); make(kVolume, TRACKBAR_CLASSW, L"", tab | TBS_NOTICKS, 165, 266, 280, 28); SendMessageW(c[kVolume], TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    make(l++, L"STATIC", L"Décalage image", 0, 20, 302, 145, 20, bold); make(kOffset, TRACKBAR_CLASSW, L"", tab | TBS_NOTICKS, 165, 298, 280, 28); SendMessageW(c[kOffset], TBM_SETRANGEMIN, FALSE, -100); SendMessageW(c[kOffset], TBM_SETRANGEMAX, TRUE, 100);
    make(kMute, L"BUTTON", L"Couper le son du PC pendant la diffusion", tab | BS_AUTOCHECKBOX, 20, 332, 420, 24); make(kLevel, L"BUTTON", L"Même niveau que YouTube (remonte les sons trop faibles)", tab | BS_AUTOCHECKBOX, 20, 358, 420, 24);
    make(kSend, L"BUTTON", L"Envoyer cette fenêtre sur la télé", tab, 20, 388, 288, 28); make(kBack, L"BUTTON", L"Tout ramener", tab, 316, 388, 124, 28);
    make(kGo, L"BUTTON", L"Démarrer", tab | BS_DEFPUSHBUTTON, 20, 428, 420, 42, big); make(kInfo, L"STATIC", L"", 0, 20, 482, 420, 40); make(kStats, L"STATIC", L"", 0, 20, 526, 420, 156);
    loadKeys(); loadSettings(); layout(); set(kInfo, keys.count(text(kIp)) ? L"Prêt." : L"Ouvre l'appli sur la télé, clique sur Chercher, puis sur Associer.");
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: win = h; create(); journal.start(std::filesystem::path(folder()) / "journal", [t = std::make_shared<PcTrace>()] { return t->line(engine.traced()); }); port.start(folder() + L"\\local.json", local); SetTimer(h, 1, 300, nullptr); return 0;
    case WM_TIMER: tick(); return 0;
    case WM_HSCROLL: if (on) engine.live(slider(kVolume), slider(kOffset)); saveSettings(); return 0;
    case WM_CTLCOLORSTATIC: SetBkMode(HDC(w), TRANSPARENT); return LRESULT(GetSysColorBrush(COLOR_WINDOW));
    case WM_COMMAND: switch (LOWORD(w)) { case kLevel: engine.level(checked(kLevel)); saveSettings(); break;
        case kSend: { const auto s = engine.status(); if (!s.screen.empty()) set(kInfo, fenetres::movable(last) && fenetres::move(last, fenetres::monitorOf(s.screen), true) ? L"Fenêtre envoyée sur la télé." : L"Cette fenêtre n'a pas bougé : elle est déjà sur la télé, ou Windows refuse de la déplacer."); break; }
        case kBack: { const auto s = engine.status(); if (!s.screen.empty()) { const int n = fenetres::bringBack(s.screen); set(kInfo, n ? L"Fenêtres ramenées sur l'écran du PC." : L"Aucune fenêtre à ramener."); } break; }
        case kQuality: if (HIWORD(w) == CBN_SELCHANGE) layout(); break;
        case kGo: case IDOK: if (pairing) { SendMessageW(h, WM_COMMAND, kCodeB, 0); break; } if (IsWindowEnabled(c[kGo])) go(); break;
        case kFindB: { set(kInfo, L"Recherche sur le réseau…"); UpdateWindow(h); const auto v = Engine::find(1500, {text(kIp)}); if (v.empty()) set(kInfo, L"Aucune télé trouvée. Ouvre l'appli sur la télé et tape l'adresse qu'elle affiche."); else { SetWindowTextW(c[kIp], wide(v[0].ip).c_str()); set(kInfo, L"Trouvée : " + wide(v[0].name) + (v.size() > 1 ? L" (et d'autres)" : L"")); } layout(); break; }
        case kPairB: if (pairing) { halt(L"Association annulée."); break; } { wchar_t n[64]; DWORD k = 64; GetComputerNameW(n, &k); pairIp = text(kIp); pairing = engine.pairStart(pairIp, utf8(n)); SetWindowTextW(c[kCode], L""); EnableWindow(c[kCodeB], TRUE); layout(); if (!pairing) set(kInfo, L"Cette adresse n'est pas celle d'un appareil de ton réseau local."); else SetFocus(c[kCode]); } break;
        case kCodeB: if (engine.pairCode(text(kCode))) { EnableWindow(c[kCodeB], FALSE); set(kInfo, L"Code correct. Appuie sur OK sur la télécommande pour finir."); } break;
        case kExtend: case kMirror: case kSpeak: case kLocked: case kFast: case kFilm: layout(); break;
        case kIp: if (HIWORD(w) == EN_CHANGE && c[kGo]) layout(); break; } return 0;
    case WM_CLOSE: saveSettings(); halt(L""); DestroyWindow(h); return 0;
    case WM_ENDSESSION: if (w) halt(L""); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int nShow) {
    int n = 0; wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n);
    if (n == 5 && !wcscmp(a[1], L"--garde")) return LocalMute::guardMain(DWORD(_wtoi(a[2])), HANDLE(uintptr_t(_wtoi64(a[3]))), a[4]);
    if (n == 4 && !wcscmp(a[1], L"--secours")) return Rescue::guardMain(DWORD(_wtoi(a[2])), HANDLE(uintptr_t(_wtoi64(a[3]))));
    HANDLE one = CreateMutexW(nullptr, TRUE, L"Local\\EcranSansFil"); if (one && GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(L"EcranSansFil", nullptr)) { ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); MFStartup(MF_VERSION); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); dpi = GetDpiForSystem();
    WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.lpszClassName = L"EcranSansFil"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW); wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION); RegisterClassW(&wc);
    RECT r{0, 0, MulDiv(460, int(dpi), 96), MulDiv(696, int(dpi), 96)}; const DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; AdjustWindowRectExForDpi(&r, st, FALSE, 0, dpi);
    HWND h = CreateWindowExW(0, L"EcranSansFil", L"Écran sans fil", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hi, nullptr); ShowWindow(h, nShow);
    if (n == 2 && !wcscmp(a[1], L"--reprendre")) go();   // après un plantage
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) if (!IsDialogMessageW(h, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    engine.stop(); MFShutdown(); return 0;
}
