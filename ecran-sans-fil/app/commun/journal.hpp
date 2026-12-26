// Petit journal tournant : une ligne par seconde et les événements marquants, pour expliquer un gel après coup.
// Deux fichiers de 2 Mo au plus. Des compteurs seulement : ni contenu d'écran, ni son, ni nom, ni adresse.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace tvson {
class Journal {   // un fil à part écrit : un disque lent ou un autre fil bloqué n'arrête rien
public:
    ~Journal() { stop(); }
    void start(const std::filesystem::path& base, std::function<std::string()> line) {
        stop(); base_ = base; line_ = std::move(line); run_ = true; th_ = std::thread([this] { loop(); });
    }
    void stop() { { std::lock_guard<std::mutex> l(m_); run_ = false; } cv_.notify_all(); if (th_.joinable()) th_.join(); }
    void note(const std::string& s) { std::lock_guard<std::mutex> l(m_); if (notes_.size() < 200) notes_.push_back(stamp() + " # " + s); }
private:
    static std::string stamp() {
        const auto n = std::chrono::system_clock::now(); const time_t t = std::chrono::system_clock::to_time_t(n); tm b{};
#ifdef _WIN32
        localtime_s(&b, &t);
#else
        localtime_r(&t, &b);
#endif
        char s[40]; std::snprintf(s, sizeof s, "%02d-%02d %02d:%02d:%02d.%03d", b.tm_mon + 1, b.tm_mday, b.tm_hour, b.tm_min, b.tm_sec, int(std::chrono::duration_cast<std::chrono::milliseconds>(n.time_since_epoch()).count() % 1000)); return s;
    }
    std::filesystem::path file(const char* end) const { auto p = base_; p += end; return p; }
    void loop() {
        std::error_code e; std::ofstream f(file(".txt"), std::ios::app | std::ios::binary); auto next = std::chrono::steady_clock::now(); bool run = true;
        while (run) {
            next += std::chrono::seconds(1); std::deque<std::string> n;
            { std::unique_lock<std::mutex> l(m_); cv_.wait_until(l, next, [this] { return !run_; }); run = run_; n.swap(notes_); }
            const std::string s = line_ ? line_() : ""; for (const auto& x : n) f << x << '\n'; if (!s.empty()) f << stamp() << ' ' << s << '\n'; f.flush();
            if (f.tellp() > 2000000) { f.close(); std::filesystem::remove(file("-ancien.txt"), e); std::filesystem::rename(file(".txt"), file("-ancien.txt"), e); f.open(file(".txt"), std::ios::trunc | std::ios::binary); }
        }
    }
    std::filesystem::path base_; std::function<std::string()> line_; std::mutex m_; std::condition_variable cv_; std::deque<std::string> notes_; bool run_ = false; std::thread th_;
};
}
