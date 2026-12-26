#pragma once
// Commande de la vidéo du PC (Firefox, Edge, VLC…) par les commandes multimédias de Windows, depuis la télécommande.
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#pragma comment(lib, "windowsapp")

class Media {
public:
    using Say = std::function<void(const std::wstring&)>;
    ~Media() { stop(); }
    void start(Say s) { stop(); say_ = std::move(s); run_ = true; t_ = std::thread([this] { loop(); }); }
    // pause : arrêté depuis la télé, la vidéo ne doit pas continuer seule avec le son sur le PC.
    void stop(bool pause = false) { { std::lock_guard<std::mutex> l(m_); run_ = false; q_.clear(); if (pause) q_.push_back(kPause); } cv_.notify_all(); if (t_.joinable()) t_.join(); }
    // 0 : lecture ou pause ; sinon avancer ou reculer de ce nombre de secondes.
    void act(int seconds) { { std::lock_guard<std::mutex> l(m_); if (!seconds || q_.empty() || !q_.back()) q_.push_back(seconds); else q_.back() += seconds; } cv_.notify_all(); }

private:
    static constexpr int kPause = 1 << 30;
    static std::wstring clock(double s) { const int t = int(s < 0 ? 0 : s); wchar_t b[32]; if (t >= 3600) swprintf_s(b, L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); else swprintf_s(b, L"%d:%02d", t / 60, t % 60); return b; }
    void loop() {
        using namespace winrt::Windows::Media::Control; using namespace std::chrono; winrt::init_apartment(); 
        { GlobalSystemMediaTransportControlsSessionManager mgr{nullptr}; double aim = 0; steady_clock::time_point aimAt{};
        for (;;) {
            int a; { std::unique_lock<std::mutex> l(m_); cv_.wait(l, [&] { return !run_ || !q_.empty(); }); if (q_.empty()) break; a = q_.front(); q_.pop_front(); }
            try {
                if (!mgr) mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                auto s = mgr.GetCurrentSession(); if (!s) { say_(L"Aucune vidéo ouverte sur le PC"); continue; }
                const auto i = s.GetPlaybackInfo(); const auto t = s.GetTimelineProperties(); const bool plays = i.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                if (a == kPause) { if (plays) s.TryPauseAsync().get(); continue; }
                double at = duration<double>(t.Position()).count(); const double end = duration<double>(t.EndTime()).count(); if (plays) at += std::max(0.0, duration<double>(winrt::clock::now() - t.LastUpdatedTime()).count()); if (end > 0) at = std::min(at, end);
                const std::wstring tail = end > 0 ? L"   " + clock(at) + L" / " + clock(end) : L"";
                if (!a) { const bool ok = plays ? s.TryPauseAsync().get() : s.TryPlayAsync().get(); say_(!ok ? L"Cette vidéo ne se commande pas depuis la télé" : (plays ? L"Pause" : L"Lecture") + tail); continue; }
                const auto now = steady_clock::now(); if (now - aimAt < milliseconds(1500)) at = aim;   // la position lue est en retard juste après un saut
                aim = std::max(0.0, end > 0 ? std::min(at + a, end - 1) : at + a); aimAt = now;
                const bool ok = i.Controls().IsPlaybackPositionEnabled() && s.TryChangePlaybackPositionAsync(duration_cast<winrt::Windows::Foundation::TimeSpan>(duration<double>(aim)).count()).get();
                say_(ok ? (a > 0 ? L"Avance   " : L"Recul   ") + clock(aim) + (end > 0 ? L" / " + clock(end) : L"") : L"Impossible d'avancer ou de reculer dans cette vidéo");
            } catch (const winrt::hresult_error&) { mgr = nullptr; say_(L"Cette vidéo ne se commande pas depuis la télé"); }
        } }
        winrt::uninit_apartment();
    }
    Say say_; std::thread t_; std::mutex m_; std::condition_variable cv_; std::deque<int> q_; bool run_ = false;
};
