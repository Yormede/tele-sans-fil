#pragma once
// Commandes venues de ce PC seulement (assistant vocal, effets, télécommande sur téléphone passant par le PC) : HTTP sur 127.0.0.1, avec un jeton.
//   Port et jeton : %LOCALAPPDATA%\EcranSansFil\local.json, nouveaux à chaque démarrage. En-tête exigé : Authorization: Bearer <jeton>.
#include "com.hpp"
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <atomic>
#include <functional>
#include <fstream>
#include <thread>
#pragma comment(lib, "bcrypt")
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "windowsapp")

class Local {
public:
    using Json = winrt::Windows::Data::Json::JsonObject;
    struct Reponse { int code = 200; std::string corps = "{\"ok\":true}"; };
    using Fait = std::function<Reponse(const std::string& chemin, const Json& demande)>;   // demande vide pour GET
    ~Local() { stop(); }
    bool start(const std::wstring& fichier, Fait f) {
        WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); s_ = socket(AF_INET, SOCK_STREAM, 0); BOOL seul = TRUE; setsockopt(s_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&seul), sizeof seul);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons(47821); if (bind(s_, reinterpret_cast<sockaddr*>(&a), sizeof a)) { a.sin_port = 0; if (bind(s_, reinterpret_cast<sockaddr*>(&a), sizeof a)) { closesocket(s_); s_ = INVALID_SOCKET; return false; } }
        int n = sizeof a; getsockname(s_, reinterpret_cast<sockaddr*>(&a), &n); if (listen(s_, 8)) return false; BYTE r[24]; if (BCryptGenRandom(nullptr, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return false; jeton_.clear(); for (BYTE x : r) { char b[3]; std::snprintf(b, 3, "%02x", x); jeton_ += b; }
        { std::ofstream o(fichier, std::ios::trunc); o << "{\"port\":" << ntohs(a.sin_port) << ",\"jeton\":\"" << jeton_ << "\"}\n"; if (!o) return false; } fait_ = std::move(f); run_ = true; t_ = std::thread([this] { boucle(); }); return true;
    }
    void stop() { run_ = false; if (t_.joinable()) t_.join(); if (s_ != INVALID_SOCKET) closesocket(s_); s_ = INVALID_SOCKET; }

private:
    void boucle() {
        winrt::init_apartment(); while (run_) { fd_set q; FD_ZERO(&q); FD_SET(s_, &q); timeval t{0, 200000}; if (select(0, &q, nullptr, nullptr, &t) <= 0) continue; const SOCKET c = accept(s_, nullptr, nullptr); if (c == INVALID_SOCKET) continue; DWORD ms = 500; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&ms), sizeof ms); setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&ms), sizeof ms); un(c); shutdown(c, SD_SEND); closesocket(c); } winrt::uninit_apartment();
    }
    static std::string entete(const std::string& h, std::string nom) { std::string b = h; for (auto& x : b) x = char(tolower(static_cast<unsigned char>(x))); nom = "\r\n" + nom + ":"; size_t p = b.find(nom); if (p == std::string::npos) return ""; p += nom.size(); while (p < h.size() && h[p] == ' ') ++p; return h.substr(p, h.find("\r\n", p) - p); }
    void un(SOCKET c) {
        std::string r; char b[4096]; size_t fin = std::string::npos; const int64_t t0 = nowUs(); auto lis = [&] { const int n = recv(c, b, sizeof b, 0); if (n <= 0 || r.size() > 16384 || nowUs() - t0 > 1000000) return false; r.append(b, size_t(n)); return true; };
        while ((fin = r.find("\r\n\r\n")) == std::string::npos) if (!lis()) return; const std::string h = r.substr(0, fin + 2); const size_t l = size_t(std::atoi(entete(h, "content-length").c_str())); if (l > 8192) return; while (r.size() < fin + 4 + l) if (!lis()) return;
        const std::string hote = entete(h, "host"), cle = entete(h, "authorization"), attendu = "Bearer " + jeton_; unsigned d = unsigned(cle.size() ^ attendu.size()); for (size_t i = 0; i < cle.size() && i < attendu.size(); ++i) d |= unsigned(cle[i] ^ attendu[i]);
        Reponse o; const size_t e1 = h.find(' '), e2 = h.find(' ', e1 + 1); const std::string verbe = h.substr(0, e1), chemin = e1 == std::string::npos || e2 == std::string::npos ? "" : h.substr(e1 + 1, e2 - e1 - 1);
        // Une page web ne peut pas s'en servir : jeton exigé, pas d'origine acceptée, nom d'hôte local seulement.
        if (d || !entete(h, "origin").empty() || (hote.rfind("127.0.0.1", 0) && hote.rfind("localhost", 0))) o = {403, "{\"erreur\":\"jeton ou origine refusé\"}"};
        else if (nowUs() - depuis_ > 1000000 ? (depuis_ = nowUs(), vus_ = 1, false) : ++vus_ > 40) o = {429, "{\"erreur\":\"trop de demandes\"}"};
        else try { Json j; if (verbe == "POST") j = Json::Parse(winrt::to_hstring(r.substr(fin + 4, l))); else if (verbe != "GET") throw 0; o = fait_(chemin, j); } catch (...) { o = {400, "{\"erreur\":\"demande illisible\"}"}; }
        const std::string s = "HTTP/1.1 " + std::to_string(o.code) + " x\r\nContent-Type: application/json; charset=utf-8\r\nConnection: close\r\nContent-Length: " + std::to_string(o.corps.size()) + "\r\n\r\n" + o.corps; send(c, s.data(), int(s.size()), 0);
    }
    SOCKET s_ = INVALID_SOCKET; std::string jeton_; Fait fait_; std::thread t_; std::atomic<bool> run_{false}; int64_t depuis_ = 0; int vus_ = 0;
};
