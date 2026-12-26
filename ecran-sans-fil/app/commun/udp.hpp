// Prise UDP minimale, Windows, Android et macOS.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32")
using socklen_t = int;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
#endif
#include <cstdint>
#include <cstring>
#include <string>

namespace tvson {
struct Peer { sockaddr_in a{}; bool operator==(const Peer& o) const { return a.sin_addr.s_addr == o.a.sin_addr.s_addr && a.sin_port == o.a.sin_port; } };
inline bool peerOf(const std::string& ip, uint16_t port, Peer& p) { p = Peer(); p.a.sin_family = AF_INET; p.a.sin_port = htons(port); return inet_pton(AF_INET, ip.c_str(), &p.a.sin_addr) == 1; }
inline std::string ipOf(const Peer& p) { char b[32]{}; inet_ntop(AF_INET, &p.a.sin_addr, b, sizeof b); return b; }
// Réseau local seulement : boucle locale, plages privées, lien local.
inline bool isLocal(const Peer& p) { const uint32_t a = ntohl(p.a.sin_addr.s_addr); return a >> 24 == 127 || a >> 24 == 10 || a >> 20 == 0xAC1 || a >> 16 == 0xC0A8 || a >> 16 == 0xA9FE; }

class Udp {
public:
    ~Udp() { close(); }
    bool open(uint16_t port, bool broadcast = false, bool loopback = false) {   // loopback : ce PC seulement, pour les essais
        close();
#ifdef _WIN32
        static const bool w = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }(); if (!w) return false;
#endif
        s_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (s_ == INVALID_SOCKET) return false;
        int b = 8 << 20, one = 1, tos = 0xB8;
        setsockopt(s_, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&b), sizeof b); setsockopt(s_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&b), sizeof b);
        setsockopt(s_, IPPROTO_IP, IP_TOS, reinterpret_cast<const char*>(&tos), sizeof tos);
        if (broadcast) setsockopt(s_, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&one), sizeof one);
#ifdef _WIN32
        BOOL off = FALSE; DWORD n = 0; WSAIoctl(s_, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);   // ignorer « port injoignable »
#else
        setsockopt(s_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
        if (bind(s_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { close(); return false; }
        return true;
    }
    void close() {
        if (s_ == INVALID_SOCKET) return;
#ifdef _WIN32
        closesocket(s_);
#else
        ::close(s_);
#endif
        s_ = INVALID_SOCKET;
    }
    bool ok() const { return s_ != INVALID_SOCKET; }
    void send(const Peer& p, const uint8_t* d, size_t n) const { sendto(s_, reinterpret_cast<const char*>(d), int(n), 0, reinterpret_cast<const sockaddr*>(&p.a), sizeof p.a); }
    // wake : descripteur facultatif qui interrompt aussi l'attente (télé seulement).
    bool wait(int ms, int wake = -1) const {
#ifdef _WIN32
        (void)wake; WSAPOLLFD f{s_, POLLIN, 0}; return WSAPoll(&f, 1, ms) > 0;
#else
        pollfd f[2] = {{s_, POLLIN, 0}, {wake, POLLIN, 0}}; return poll(f, wake < 0 ? 1 : 2, ms) > 0 && (f[0].revents & POLLIN);
#endif
    }
    int receive(uint8_t* b, size_t n, Peer& p) const { socklen_t l = sizeof p.a; return int(recvfrom(s_, reinterpret_cast<char*>(b), int(n), 0, reinterpret_cast<sockaddr*>(&p.a), &l)); }
private:
    SOCKET s_ = INVALID_SOCKET;
};
}  // namespace tvson
