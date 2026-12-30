// mn_dsp.h - Minnowz: the band-limited reading (low-passed copies + windowed sinc) and the small reverb, both from our own
// Dotz. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mn {

inline float clampf(float x, float lo, float hi) { return x < hi ? (x > lo ? x : lo) : hi; }
inline float soft(float x) { x = clampf(x, -1.5f, 1.5f); return x - (4.f / 27.f) * x * x * x; }
inline float ceiling(float x, float from, float room) {             // straight up to `from`, then bends towards from + room
    const float a = std::fabs(x);
    if (!(a > from)) return x == x ? x : 0.f;
    const float o = a - from, y = from + room * o / (o + room);
    return x > 0 ? y : -y;
}
typedef float V4 __attribute__((vector_size(16)));
inline V4 load4(const float* p) { V4 v; std::memcpy(&v, p, sizeof v); return v; }
inline float sum4(V4 v) { return (v[0] + v[1]) + (v[2] + v[3]); }
typedef int16_t S4 __attribute__((vector_size(8)));
inline V4 load4(const int16_t* p) { S4 v; std::memcpy(&v, p, sizeof v); return __builtin_convertvector(v, V4); }
inline int64_t whole(double p) { const int64_t i = int64_t(p); return i - (double(i) > p); }     // floor, without a library call

constexpr int kLevels = 3;
constexpr int kTaps[kLevels] = {95, 95, 191};                     // a 60 dB Kaiser design
constexpr float kStop[kLevels] = {.3125f, .236f, .125f};            // share of the sample rate where nothing is left
constexpr float kTop[kLevels] = {1.07f, 1.6f, 2.12f};               // above this speed a grain needs the next copy
constexpr int kHist = 256, kPhases = 1024, kSinc = 12;
constexpr float kStore = 8192.f;                                    // 16 bit with 12 dB over full scale
inline int levelFor(float speed) { return speed <= kTop[0] ? 0 : speed <= kTop[1] ? 1 : speed <= kTop[2] ? 2 : 3; }
inline int lag(int level) { return level ? (kTaps[level - 1] - 1) / 2 : 0; }     // how far a copy trails the head

inline double bessel(double x) { double t = 1, s = 1; for (int k = 1; k < 40; k++) { t *= x * x / (4.0 * k * k); s += t; } return s; }
inline double windowed(double x, double half, double beta) { const double r = x / half; return r * r >= 1 ? 0 : bessel(beta * std::sqrt(1 - r * r)) / bessel(beta); }
inline double sinc(double x) { return std::fabs(x) < 1e-9 ? 1 : std::sin(3.141592653589793 * x) / (3.141592653589793 * x); }

class Reverb {
public:
    void prepare(float sr) {
        static const float line[4] = {.0297f, .0371f, .0411f, .0437f}, ap[4] = {.0051f, .0077f, .0126f, .0100f};
        for (int i = 0; i < 4; i++) { d[i].assign(size_t(line[i] * sr * 1.6f) + 1, 0.f); a[i].assign(size_t(ap[i] * sr) + 1, 0.f); }
        damp = 1 - std::exp(-6.2831853f * 4200.f / sr);
        for (int i = 0; i < 4; i++) g[i] = std::pow(10.f, -3.f * float(d[i].size()) / (2.6f * sr));   // 2.6 s to -60 dB
        clear();
    }
    void clear() {
        for (int i = 0; i < 4; i++) { std::fill(d[i].begin(), d[i].end(), 0.f); std::fill(a[i].begin(), a[i].end(), 0.f); di[i] = ai[i] = 0; z[i] = 0; }
    }
    void run(float inL, float inR, float& l, float& r) {
        float x[2] = {inL, inR};
        for (int i = 0; i < 4; i++) {
            float& s = a[i][ai[i]];
            float& v = x[i & 1];
            const float y = s - .6f * v;
            s = v + .6f * y; v = y;
            if (++ai[i] == a[i].size()) ai[i] = 0;
        }
        float o[4];
        for (int i = 0; i < 4; i++) { z[i] += damp * (d[i][di[i]] - z[i]); o[i] = z[i] * g[i]; }
        const float s0 = o[0] + o[1], s1 = o[0] - o[1], s2 = o[2] + o[3], s3 = o[2] - o[3];
        const float m[4] = {.5f * (s0 + s2), .5f * (s1 + s3), .5f * (s0 - s2), .5f * (s1 - s3)};
        for (int i = 0; i < 4; i++) {
            d[i][di[i]] = m[i] + x[i & 1] * .5f + 1e-20f;
            if (++di[i] == d[i].size()) di[i] = 0;
        }
        l = (o[0] + o[2]) * .8f; r = (o[1] + o[3]) * .8f;
    }
private:
    std::vector<float> d[4], a[4];
    size_t di[4]{}, ai[4]{};
    float z[4]{}, g[4]{}, damp = .5f;
};

}  // namespace mn
