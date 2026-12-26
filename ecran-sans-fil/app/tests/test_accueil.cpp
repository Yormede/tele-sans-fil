// Liaison d'accueil (réglages du PC vers la télé, choix de la télé vers le PC) et port local du PC. Sans image, sans son, sur 127.0.0.1.
#include "../pc/moteur.hpp"
#include "../pc/local.hpp"
#include "fausse_tele.hpp"
#include <cstdio>
static int bad = 0; static void ok(bool b, const char* n) { printf("%s %s\n", b ? "OK   " : "ECHEC", n); bad += !b; }
template <class F> static bool attends(F f, int ms) { for (int i = 0; i < ms / 10; ++i) { if (f()) return true; Sleep(10); } return f(); }
static std::string http(int port, const std::string& r) { SOCKET s = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(u_short(port)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); if (connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) return ""; send(s, r.data(), int(r.size()), 0); std::string o; char b[2048]; for (int n; (n = recv(s, b, sizeof b, 0)) > 0;) o.append(b, size_t(n)); closesocket(s); return o; }
int main() try {
    SetConsoleOutputCP(CP_UTF8); CoInitializeEx(nullptr, COINIT_MULTITHREADED); timeBeginPeriod(1);
    { FakeDecoder d; FakeAudio a; Receiver r(d, a); r.link.name = "Télé simulée"; if (!r.open(tvson::kPort, true)) { printf("port occupé\n"); return 3; }
    std::atomic<bool> run{true}; std::thread tv([&] { while (run) r.step(nowUs, 1); });
    Engine e; e.pairStart("127.0.0.1", "PC", tvson::kPort); ok(attends([&] { return e.pairing() == PcLink::Pairing::Code && r.status().pairing == 2; }, 5000), "association demandée"); e.pairCode(r.status().code); r.userAccept();
    ok(attends([&] { return e.pairing() == PcLink::Pairing::Done; }, 5000), "association faite"); const Key k = e.pairKey();
    tvson::Home h; h.mode = 1; h.sync = 2; h.hdr = 2; h.volume = 65; h.extra = 1; e.home(h); e.idle("127.0.0.1", k); ok(e.idling(), "liaison d'accueil ouverte");
    ok(attends([&] { const auto s = r.status(); return s.connected && s.homeAt && s.home.mode == 1 && s.home.sync == 2 && s.home.hdr == 2 && s.home.volume == 65 && s.home.extra == 1; }, 5000), "la télé reçoit les réglages du PC"); ok(!r.status().configured, "aucune diffusion ouverte");
    tvson::Home w; w.mode = 2; w.sync = 0; w.hdr = 0; w.volume = 40; w.extra = 1; r.wish(w); tvson::Home g; ok(attends([&] { return e.wished(g); }, 2000) && g.mode == 2 && g.sync == 0 && g.volume == 40 && g.extra == 1, "le PC reçoit le choix de la télé");
    Sleep(6000); ok(r.status().connected && r.status().homeAt, "toujours ouverte après 6 s");
    e.wished(g); Settings s; s.kind = Settings::Speaker; e.start("127.0.0.1", k, s, tvson::kPort); ok(!e.idling() && attends([&] { return e.status().connected && r.status().configured; }, 5000), "la diffusion remplace la liaison d'accueil");
    ok(attends([&] { return !r.status().homeAt; }, 7000), "les réglages d'accueil s'effacent pendant la diffusion");
    e.stop(); e.idle("127.0.0.1", k); ok(attends([&] { const auto x = r.status(); return x.connected && x.homeAt; }, 8000), "retour à l'accueil après l'arrêt"); e.stop();
    ok(attends([&] { return !r.status().connected; }, 6000), "liaison fermée proprement"); run = false; tv.join(); a.close(); }
    wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); const std::wstring f = std::wstring(t) + L"essai-local.json"; Local l; std::string vu;
    ok(l.start(f, [&](const std::string& c, const Local::Json& j) { vu = c; if (c == "/jarvis") vu += winrt::to_string(j.GetNamedString(L"texte")); return Local::Reponse{}; }), "port local ouvert");
    std::string j; { std::ifstream i(f); std::getline(i, j); } DeleteFileW(f.c_str()); const int port = atoi(j.c_str() + j.find("port\":") + 6); const size_t q = j.find("jeton\":\"") + 8; const std::string cle = j.substr(q, j.find('"', q) - q);
    auto req = [&](const std::string& tete, const std::string& corps) { return http(port, "POST /jarvis HTTP/1.1\r\nHost: 127.0.0.1\r\n" + tete + "Content-Length: " + std::to_string(corps.size()) + "\r\n\r\n" + corps); };
    const std::string bon = "Authorization: Bearer " + cle + "\r\n", msg = u8"{\"etat\":\"ecoute\",\"texte\":\"Écoute…\",\"niveau\":0.5}";
    ok(req(bon, msg).find(" 200 ") != std::string::npos && vu == u8"/jarvisÉcoute…", "message accepté, accents compris"); vu.clear();
    ok(req("", msg).find(" 403 ") != std::string::npos && vu.empty(), "sans jeton : refusé"); ok(req("Authorization: Bearer 0\r\n", msg).find(" 403 ") != std::string::npos && vu.empty(), "mauvais jeton : refusé");
    ok(req(bon + "Origin: https://exemple.fr\r\n", msg).find(" 403 ") != std::string::npos && vu.empty(), "page web : refusée"); ok(req(bon, "{abc").find(" 400 ") != std::string::npos, "texte illisible : refusé");
    int trop = 0; for (int i = 0; i < 60; ++i) trop += req(bon, msg).find(" 429 ") != std::string::npos; ok(trop > 0, "trop de demandes : freiné"); l.stop();
    printf("%d échec(s)\n", bad); return bad != 0;
} catch (const std::exception& e) { printf("ECHEC : %s\n", e.what()); return 1; }
