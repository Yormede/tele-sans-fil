// Essais contre le gel : une couche graphique par-dessus la vidéo, et le rythme des images. La couche 2 est ouverte par défaut : sans elle, la télé empile des images et l'écran se fige à la première touche.
//   couche : 0 aucune, 1 immobile, 2 un pixel réécrit sur place à chaque image, 3 une nouvelle image de couche à chaque image vidéo
//   saute : une image sur tant n'est pas affichée ; tout_de_suite : pas d'heure d'affichage demandée
#pragma once
#include <android/hardware_buffer.h>
#include <android/surface_control.h>
#include <dlfcn.h>
#include <atomic>
#include <cstring>
#include <mutex>
struct QueueTrial {
    static inline std::atomic<int> layer{0}, skip{0}, now{0};
    static inline ASurfaceControl* sc = nullptr; static inline AHardwareBuffer* b[3] = {}; static inline uint32_t* p[3] = {}; static inline int n = 0, frames = 0, stride = 0;
    static inline std::mutex m;   // ouverte par le fil de l'interface, réécrite par celui de la vidéo
    static bool open(ASurfaceControl* parent) {
        std::lock_guard<std::mutex> l(m); shut(); if (!layer || !parent) return false;
        for (int i = 0; i < (layer == 3 ? 3 : 1); ++i) {
            AHardwareBuffer_Desc d{}; d.width = 1920; d.height = 1080; d.layers = 1; d.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
            d.usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY;
            if (AHardwareBuffer_allocate(&d, &b[i])) { b[i] = nullptr; shut(); return false; }
            AHardwareBuffer_describe(b[i], &d); stride = int(d.stride); void* v = nullptr;
            if (AHardwareBuffer_lock(b[i], AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, nullptr, &v)) { shut(); return false; }
            p[i] = static_cast<uint32_t*>(v); std::memset(p[i], 0, size_t(stride) * 1080 * 4); p[i][stride * 1070 + 1900] = 0x01000000;
        }
        sc = ASurfaceControl_create(parent, "couche d'essai"); if (!sc) { shut(); return false; }
        ASurfaceTransaction* t = ASurfaceTransaction_create(); ASurfaceTransaction_setBuffer(t, sc, b[0], -1); ASurfaceTransaction_setZOrder(t, sc, 10);
        ASurfaceTransaction_setBufferTransparency(t, sc, ASURFACE_TRANSACTION_TRANSPARENCY_TRANSLUCENT); ASurfaceTransaction_setVisibility(t, sc, ASURFACE_TRANSACTION_VISIBILITY_SHOW); ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t); return true;
    }
    static void close() { std::lock_guard<std::mutex> l(m); shut(); }
    static void shut() {
        if (sc) { ASurfaceTransaction* t = ASurfaceTransaction_create(); ASurfaceTransaction_reparent(t, sc, nullptr); ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t); ASurfaceControl_release(sc); sc = nullptr; }
        for (int i = 0; i < 3; ++i) if (b[i]) { if (p[i]) AHardwareBuffer_unlock(b[i], nullptr); AHardwareBuffer_release(b[i]); b[i] = nullptr; p[i] = nullptr; }
    }
    /** À chaque image vidéo ; vrai : ne pas l'afficher. */
    static bool frame() {
        std::lock_guard<std::mutex> g(m); ++frames; const int l = layer;
        if (sc && l >= 2) {
            const int i = l == 2 ? 0 : (n = (n + 1) % 3); p[i][stride * 1070 + 1900] = frames & 1 ? 0x01000000 : 0x02000000;
            if (l == 3) { ASurfaceTransaction* t = ASurfaceTransaction_create(); ASurfaceTransaction_setBuffer(t, sc, b[i], -1); ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t); }
        }
        return skip > 1 && frames % skip == 0;
    }
};
