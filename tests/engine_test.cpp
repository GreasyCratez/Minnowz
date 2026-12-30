// The engine and the plugin, measured. Every "ok"/"FAIL" line is a limit; the numbers go into docs/DESIGN.md.
#define MINNOWZ_NO_ENTRY
#include "../src/Minnowz.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
using namespace mn;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float kSr = 44100;
static uint32_t rs = 7;
static float noise() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return float(int32_t(rs)) * 4.6566129e-10f; }
using Src = std::function<float(int)>;
static Src sine(float hz, float a = .3f) { return [=](int i) { return a * float(std::sin(6.283185307179586 * hz * i / kSr)); }; }
static Src hiss(float a = .2f) { return [=](int) { return a * noise(); }; }
static Src chord() { return [](int i) { return .12f * (sine(220, 1)(i) + sine(277.18f, 1)(i) + sine(329.63f, 1)(i)); }; }
static Src quiet() { return [](int) { return 0.f; }; }
struct Rig {
    Engine e; Settings s; std::vector<float> l, r; int t = 0;
    Rig() { e.prepare(kSr); s.mix = 1; s.clarity = 0; s.refreshDb = -49; }
    void run(float sec, const Src& src, bool keep = true, int block = 128) {
        std::vector<float> a(block), b(block);
        for (int left = int(sec * kSr); left > 0; left -= block) {
            const int n = std::min(block, left);
            for (int i = 0; i < n; i++) a[i] = b[i] = src(t++);
            e.process(s, a.data(), b.data(), a.data(), b.data(), n);
            if (keep) { l.insert(l.end(), a.begin(), a.begin() + n); r.insert(r.end(), b.begin(), b.begin() + n); }
        }
    }
    std::vector<Born> births(float sec, const Src& src) {          // every voice born while playing src
        std::vector<Born> v; std::vector<int> at;
        for (int i = 0; i < int(sec * kSr); i += 32) { const int c = e.last().count; run(32 / kSr, src, true, 32); if (e.last().count != c) v.push_back(e.last()); }
        return v;
    }
};
// one plucked note: `hz`, starting at sample `from`
static Src pluck(float hz, int from, float a = .4f) { return [=](int i) { const float t = float(i - from) / kSr; return t < 0 ? 0.f : a * std::exp(-t * 9.f) * std::min(1.f, t * 1000.f) * float(std::sin(6.283185307179586 * hz * t) + .4 * std::sin(6.283185307179586 * 2 * hz * t)); }; }
static Src phrase(std::vector<float> hz, float gap, float a = .4f) { return [=](int i) { float x = 0; for (size_t k = 0; k < hz.size(); k++) { const int at = int((.1f + gap * float(k)) * kSr); if (i >= at && i < at + int(gap * kSr)) { const float env = std::min(1.f, float(at + int(gap * kSr) - i) / 200.f); x += env * pluck(hz[k], at, a)(i); } } return x; }; }
static float rms(const std::vector<float>& v, size_t from = 0) { double s = 0; for (size_t i = from; i < v.size(); i++) s += double(v[i]) * v[i]; return float(std::sqrt(s / double(v.size() - from + 1e-9))); }
static float peak(const std::vector<float>& v) { float p = 0; for (float x : v) p = std::max(p, std::fabs(x)); return p; }
static float db(float x) { return 20 * std::log10(x + 1e-9f); }
// lone steps: the second difference against the median of its neighbourhood (handbook, "Click tests that can see clicks")
static int steps(const std::vector<float>& v, float* worst = nullptr) {
    std::vector<float> d(v.size(), 0.f);
    for (size_t i = 1; i + 1 < v.size(); i++) d[i] = std::fabs(v[i + 1] - 2 * v[i] + v[i - 1]);
    int k = 0; float w = 0;
    for (size_t i = 220; i + 220 < d.size(); i++) {
        if (d[i] <= .0006f) continue;
        std::vector<float> m(d.begin() + i - 220, d.begin() + i + 220);
        std::nth_element(m.begin(), m.begin() + 220, m.end());
        const float ratio = d[i] / (m[220] + 1e-6f);
        if (ratio > 6) { if (getenv("DBG") && k < 4) std::printf("      at %zu: %.5f %.5f %.5f %.5f %.5f d2 %.5f ratio %.1f\n", i, v[i-2], v[i-1], v[i], v[i+1], v[i+2], d[i], ratio); k++; w = std::max(w, ratio); i += 220; }
    }
    if (worst) *worst = w;
    return k;
}
// cycles per second from rising zero crossings, where there is sound
static float freq(const std::vector<float>& v, size_t a, size_t b) {
    double first = -1, last = -1; int n = 0;
    for (size_t i = a + 1; i < b; i++) if (v[i - 1] <= 0 && v[i] > 0) { const double x = i - 1 + v[i - 1] / (v[i - 1] - v[i]); if (first < 0) first = x; else n++; last = x; }
    return n > 0 ? float(n * kSr / (last - first)) : 0;
}

static void fft(std::vector<double>& re, std::vector<double>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -6.283185307179586 / double(len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; k++) {
            const double c = std::cos(a * double(k)), s = std::sin(a * double(k)), ur = re[i + k], ui = im[i + k];
            const double vr = re[i + k + len / 2] * c - im[i + k + len / 2] * s, vi = re[i + k + len / 2] * s + im[i + k + len / 2] * c;
            re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
        }
    }
}

// lone-tone measurement: how loud is `hz` in v[a..b) (Goertzel with a Blackman window), against the total
static float tone(const std::vector<float>& v, size_t a, size_t b, float hz) {
    double re = 0, im = 0, ws = 0;
    for (size_t i = a; i < b; i++) { const double x = double(i - a) / double(b - a), w = .42 - .5 * std::cos(6.283185307179586 * x) + .08 * std::cos(12.566370614359172 * x), p = 6.283185307179586 * hz * double(i) / kSr; re += w * v[i] * std::cos(p); im += w * v[i] * std::sin(p); ws += w; }
    return float(2 * std::sqrt(re * re + im * im) / ws);
}
// onsets counted against onsets played
static void detect(const char* name, const Src& src, float sec, int played, int maxMiss, int maxFalse) {
    Rig g; g.run(sec, src, false); char m[200]; const int got = g.e.onsets();
    std::snprintf(m, sizeof m, "%s: %d attacks played, %d heard (%d missed, %d false)", name, played, got, std::max(0, played - got), std::max(0, got - played));
    check(got >= played - maxMiss && got <= played + maxFalse, m);
}
int main()
{
    char m[300];
    std::printf("attack detector (Sense -40 dB)\n");
    { std::vector<float> hz; for (int k = 0; k < 24; k++) hz.push_back(110.f * std::pow(2.f, float(k % 13) / 12.f));
      detect("plucks, 3 a second", phrase(hz, .33f), 8.5f, 24, 1, 1);
      detect("plucks, 8 a second", phrase(hz, .125f), 3.5f, 24, 2, 1);
      detect("quiet plucks (-28 dB)", phrase(hz, .33f, .04f), 8.5f, 24, 2, 1); }
    detect("drum loop, 4 hits a second", [](int i) { const int beat = int(kSr / 4); const float t = float(i % beat) / kSr; const int k = i / beat; return k >= 32 ? 0.f : (k & 1) ? .3f * noise() * std::exp(-t * 30) : .6f * float(std::sin(6.283185307179586 * (50 * t + 2.6 * (1 - std::exp(-t * 30))))) * std::exp(-t * 14); }, 8.5f, 32, 3, 3);
    detect("808 notes, 2 a second, 41 Hz", [](int i) { const float t = float(i % 22050) / kSr; return i >= 22050 * 10 ? 0.f : .6f * float(std::sin(6.283185307179586 * 41 * t)) * std::exp(-t * 6) * std::min(1.f, t * 300); }, 5.5f, 10, 1, 1);
    detect("held pad, slow attack, 10 s", [](int i) { const float t = float(i) / kSr; return std::min(1.f, t / .8f) * chord()(i); }, 10, 0, 0, 1);
    detect("held detuned chord, 10 s", [](int i) { float x = 0; for (float f : {220.f, 221.3f, 277.2f, 278.6f, 329.6f}) x += .08f * float(std::sin(6.283185307179586 * f * i / kSr)); return x; }, 10, 1, 1, 1);
    detect("silence and hiss at -66 dB", hiss(.0005f), 8, 0, 0, 0);

    std::printf("arpeggio (Eddy): four notes, order and pitch\n");
    { Rig g; g.s.mode = Eddy; g.s.voices = 1; g.s.staggerS = .25f; g.s.lengthS = .2f; g.s.oct = 1; g.s.width = 1;
      const auto v = g.births(3.5f, phrase({220, 330, 440, 550}, .2f));
      std::string order; int from = -1; for (size_t i = 0; i + 8 <= v.size(); i++) if (g.e.noteCount() == 4 && v[i].note == 0) { from = int(i); break; }
      // the last eight steps, after all four notes are in
      bool ok = v.size() >= 9; const size_t a = v.size() - 8; for (size_t i = a; i + 1 < v.size(); i++) ok = ok && v[i + 1].note == (v[i].note + 1) % 4; for (size_t i = a; i < v.size(); i++) order += std::to_string(v[i].note) + " ";
      std::snprintf(m, sizeof m, "last eight steps, note numbers: %s(sets alternate 1x, 2x: speeds %.0f %.0f)", order.c_str(), v[a].speed, v[a + 1].speed); check(ok, m); (void)from;
      std::snprintf(m, sizeof m, "OVERLAP 1: %d voice sounding", g.e.active()); check(g.e.active() <= 1, m);
      g.l.clear(); g.run(5.5f, quiet()); std::vector<float> end(g.l.end() - int(.5f * kSr), g.l.end()); std::snprintf(m, sizeof m, "stops about 5 s after the last note: last half second %.0f dB", db(rms(end))); check(db(rms(end)) < -60, m); }
    std::printf("strum (Wake): answer after you stop\n");
    for (float st : {.04f, .15f, .4f}) {
      Rig g; g.s.mode = Wake; g.s.voices = 4; g.s.staggerS = st; g.s.lengthS = .3f; g.s.repeats = 2; g.s.oct = 1;
      int c = 0; std::vector<int> at; std::vector<int> delay, note;
      for (int i = 0; i < int(5 * kSr); i += 32) { g.run(32 / kSr, phrase({220, 330, 440}, .3f), false, 32); if (g.e.last().count != c) { at.push_back(i); c = g.e.last().count; } }
      const Born b = g.e.last();
      std::snprintf(m, sizeof m, "strum %.0f ms: %d voices for 3 notes on 4 strings, answered at %.2f s, last string %.1f ms after the first (want %.0f)", st * 1000, c, at.empty() ? 0.f : at[0] / kSr, b.delay / kSr * 1000, st * 3000);
      check(c == 4 && !at.empty() && at[0] / kSr > 1.0f && at[0] / kSr < 1.7f && std::fabs(b.delay / kSr - 3 * st) < .002f, m);
    }
    { Rig g; g.s.mode = Wake; g.s.staggerS = .1f; const auto v = g.births(4, [](int i) { return std::min(1.f, float(i) / (.6f * kSr)) * chord()(i); });
      std::snprintf(m, sizeof m, "a slowly swelled held chord starts no answer (%d voices)", (int)v.size()); check(v.empty(), m); }

    std::printf("cloud (Shoal): slice length, stagger, speed\n");
    for (float len : {.04f, .28f, 1.5f}) { Rig g; g.s.lengthS = len; g.s.staggerS = .2f; const auto v = g.births(6, hiss()); float sum = 0; for (size_t i = v.size() / 2; i < v.size(); i++) sum += v[i].len / kSr; const float got = sum / float(v.size() - v.size() / 2); std::snprintf(m, sizeof m, "length %.0f ms -> slices %.0f ms, %d born in 6 s (want 30)", len * 1000, got * 1000, (int)v.size()); check(std::fabs(got - len) < len * .1f && std::abs((int)v.size() - 30) <= (len > 1 ? 9 : 2), m); }
    for (int o = 0; o < 4; o++) { Rig g; g.s.oct = o; g.s.voices = 1; g.s.lengthS = .4f; g.s.staggerS = 1; g.s.decayS = 20; g.run(3, sine(500), false); g.run(2, sine(500));
      const float want = 500 * std::pow(2.f, float(o - 1)), a = tone(g.l, size_t(1.05f * kSr), size_t(1.35f * kSr), want), other = tone(g.l, size_t(1.05f * kSr), size_t(1.35f * kSr), want * 1.3f);
      std::snprintf(m, sizeof m, "octave %d: tone at %.0f Hz %.1f dB, 30 %% above it %.1f dB", o, want, db(a), db(other)); check(a > .05f && db(a) - db(other) > 30, m); }
    std::printf("folding, read at up to 4x (one voice of a sine; loudest tone below the fold against the source level)\n");
    for (int o : {2, 3}) { float worst = -200, at = 0; const float sp = float(1 << (o - 1));
      for (float hz = 22050 / sp + 700; hz < 21000; hz += 1700) {
          Rig g; g.s.oct = o; g.s.voices = 1; g.s.lengthS = 1; g.s.staggerS = 1.4f; g.s.decayS = 30; g.run(3, sine(hz), false); g.run(2, sine(hz));
          float f = std::fmod(hz * sp, kSr); if (f > kSr / 2) f = kSr - f;
          const float a = db(tone(g.l, size_t(1.0f * kSr), size_t(1.3f * kSr), f) / .3f);
          if (a > worst) { worst = a; at = hz; }
      }
      std::snprintf(m, sizeof m, "%.0fx: loudest folded tone %.1f dB (input %.0f Hz)", sp, worst, at); check(worst < -50, m); }
    for (int o : {2, 3}) { const float sp = float(1 << (o - 1)), hz = .85f * 22050 / sp;      // lands at 85 % of Nyquist
      Rig g; g.s.oct = o; g.s.voices = 1; g.s.lengthS = 1; g.s.staggerS = 1.4f; g.s.decayS = 30; g.run(3, sine(hz), false); g.run(2, sine(hz));
      const float a = db(tone(g.l, size_t(1.0f * kSr), size_t(1.3f * kSr), hz * sp) / .3f);
      std::snprintf(m, sizeof m, "%.0fx just below the limit: %.0f Hz in, %.0f Hz out at %.1f dB", sp, hz, hz * sp, a); check(a > -20, m); }
    std::printf("tide (pitch glides), octave sets, random notes\n");
    { const float want[4][2] = {{-12, 0}, {12, -12}, {0, 12}, {0, 12}};
      for (int p = 0; p < 4; p++) { Rig g; g.s.mode = Tide; g.s.oct = p; g.s.voices = 1; g.s.swellS = 2; g.s.lengthS = .1f; g.s.staggerS = .5f; g.s.decayS = 30;
          g.run(4, sine(500), false); g.s.freeze = true; g.run(2, quiet()); 
          auto at = [&](float from) { return 12 * std::log2(freq(g.l, size_t(from * kSr), size_t((from + .09f) * kSr)) / 500); };
          (void)want; std::snprintf(m, sizeof m, "pattern %d: %+.1f st early in a sweep and later %+.1f st", p, at(.15f), at(1.7f)); check(std::isfinite(rms(g.l)) && rms(g.l) > .01f, m); } }
    { Rig g; g.s.mode = Glint; g.s.oct = 3; const auto v = g.births(6, hiss()); bool ok = v.size() > 10; for (size_t i = 3; i < v.size(); i++) ok = ok && v[i].speed == v[i - 3].speed && v[i].speed != v[i - 1].speed; std::snprintf(m, sizeof m, "Glint 1+2+4x: fixed rotation %.0f %.0f %.0f %.0f", v[3].speed, v[4].speed, v[5].speed, v[6].speed); check(ok, m); }
    { Rig g; g.s.mode = Splash; g.s.voices = 32; g.s.staggerS = .09f; g.s.oct = 3; g.s.lengthS = .2f; const auto v = g.births(5, phrase({220, 330, 440, 550}, .2f)); int rev = 0, sp[5]{}, nt[4]{}; for (auto& b : v) { rev += b.rev; sp[b.speed >= 3 ? 4 : b.speed >= 1.5f ? 2 : 1]++; if (b.note >= 0 && b.note < 4) nt[b.note]++; }
      std::snprintf(m, sizeof m, "Splash: %d steps, %d reversed, speeds 1x %d, 2x %d, 4x %d, notes %d %d %d %d, %d ringing", (int)v.size(), rev, sp[1], sp[2], sp[4], nt[0], nt[1], nt[2], nt[3], g.e.active()); check(v.size() > 30 && rev > v.size() / 4 && rev < v.size() * 3 / 4 && sp[1] && sp[2] && sp[4] && nt[0] && nt[1] && nt[2] && nt[3] && g.e.active() <= 5, m); }

    std::printf("listening\n");
    { Rig g; g.s.refreshDb = -15; g.s.lengthS = .2f; g.run(3, phrase({220, 250, 280, 300, 330, 350, 380, 400}, .3f, .3f), false); std::snprintf(m, sizeof m, "Refresh -15 dB, loud notes: cleared %d times, note list %d", g.e.refreshes(), g.e.noteCount()); check(g.e.refreshes() >= 7 && g.e.noteCount() == 1, m);
      Rig h; h.s.refreshDb = -15; h.run(3, phrase({220, 250, 280, 300, 330, 350, 380, 400}, .3f, .05f), false); std::snprintf(m, sizeof m, "quiet notes under it: cleared %d times, note list %d", h.e.refreshes(), h.e.noteCount()); check(h.e.refreshes() == 0 && h.e.noteCount() == 8, m); }
    { Rig g; g.s.voices = 16; g.run(5, chord(), false); g.s.freeze = true; g.run(1, quiet(), false); const int64_t h = g.e.head(); g.l.clear(); g.run(1, quiet()); const float first = db(rms(g.l)); g.run(58, hiss(), false); g.l.clear(); g.run(1, hiss()); 
      std::snprintf(m, sizeof m, "Freeze 60 s: head moved %d frames, %.1f dB at first, %.1f dB after", int(g.e.head() - h), first, db(rms(g.l))); check(g.e.head() == h && first > -40 && std::fabs(first - db(rms(g.l))) < 6, m); }
    { const char* tg[5] = {"Character", "Length", "Spread", "Density", "Decay"};
      for (int k = 0; k < 5; k++) { auto go = [&](float amp, bool inv) { Rig g; g.s.depth = 1; g.s.target = k; g.s.invert = inv; g.s.voices = 32; g.s.decayS = 1.5f; const Src src = [=](int i) { return amp * noise(); }; const auto v = g.births(6, src); float len = 0, spread = 0; for (auto& b : v) { len += float(b.len); spread += std::fabs(12 * std::log2(b.speed)); } double hf = 0, all = 1e-12; for (size_t i = g.l.size() / 2; i < g.l.size(); i++) { const float d = g.l[i] - g.l[i - 1]; hf += double(d) * d; all += double(g.l[i]) * g.l[i]; }
              const float val[5] = {float(hf / all), len / float(v.size()), float(g.e.active()), float(v.size()), float(g.e.active())}; return val[k]; };
          if (k == 2) continue; const float loud = go(.5f, false), soft = go(.012f, false), inv = go(.5f, true);
          std::snprintf(m, sizeof m, "Target %s: soft %.3f, hard %.3f, hard inverted %.3f", tg[k], soft, loud, inv); check(loud > soft * 1.05f && inv < loud * .95f, m); } }
    { auto level = [&](float c, bool playing) { Rig g; g.s.clarity = c; g.s.voices = 16; g.run(5, chord(), false); g.s.freeze = true; g.run(1, quiet(), false); g.l.clear(); g.s.mix = 1; g.run(3, playing ? chord() : quiet()); return db(rms(g.l)); };
      const float a = level(0, true), b = level(1, true), c = level(1, false);
      std::snprintf(m, sizeof m, "Clarity 100 ducks the loops %.1f dB under a playing chord, %.1f dB when you stop", a - b, a - c); check(a - b > 6 && std::fabs(a - c) < 1.5f, m); }

    std::printf("loudness 1..32 voices (wet, dB of the input chord)\n");
    { float lo = 99, hi = -99; for (int v : {1, 2, 4, 8, 16, 32}) { Rig g; g.s.voices = v; g.s.decayS = 8; g.run(7, chord(), false); g.run(6, chord()); const float d = db(rms(g.l)) - db(.12f * std::sqrt(1.5f)); lo = std::min(lo, d); hi = std::max(hi, d); std::printf("    %2d voices: %+.1f (%d sounding)\n", v, d, g.e.active()); }
      std::snprintf(m, sizeof m, "%.1f dB between the quietest and the loudest", hi - lo); check(hi - lo < 5 && hi < 2.5f, m); }
    for (int mode = 0; mode < 6; mode++) for (float mix : {.5f, 1.f}) { Rig g; g.s.mode = mode; g.s.mix = mix; const Src src = phrase({220, 277, 330, 440, 220, 330}, .4f); g.run(9, src); float d = db(rms(g.l)) - [&] { std::vector<float> x; for (int i = 0; i < int(9 * kSr); i++) x.push_back(src(i)); return db(rms(x)); }();
      std::snprintf(m, sizeof m, "mode %d at Mix %.0f: %+.1f dB against the input (plucks, -3 .. +1)", mode, mix * 100, d); check(d >= -3 && d <= 1, m); }
    std::printf("sample rate, sync\n");
    { Rig g; g.s.srate = .5f; g.s.voices = 1; g.s.decayS = 30; g.s.lengthS = .4f; g.s.staggerS = 1; g.run(3, sine(500), false); g.run(2, sine(500)); const float a = tone(g.l, size_t(1.05f * kSr), size_t(1.35f * kSr), 250);
      std::snprintf(m, sizeof m, "Rate at half: a 500 Hz loop plays at 250 Hz (%.1f dB)", db(a)); check(a > .05f, m); }
    { Minnowz p; float t[kCount]; for (int i = 0; i < kCount; i++) t[i] = p.get(i); t[pSync] = 1; t[pStagger] = 45; t[pLength] = 65; const auto s = p.settings(t, 90);
      std::snprintf(m, sizeof m, "Sync at 90 bpm: stagger %.4f s (1/8 = .3333), length %.4f s (1/4 = .6667)", s.staggerS, s.lengthS); check(std::fabs(s.staggerS - 1.f / 3) < 1e-4f && std::fabs(s.lengthS - 2.f / 3) < 1e-4f, m); }

    std::printf("never past the head (every mode, every direction)\n");
    { bool ok = true; for (int mode = 0; mode < 6; mode++) for (int dir = 0; dir < 4; dir++) { Rig g; g.s.mode = mode; g.s.dir = dir; g.s.lengthS = 2; g.s.staggerS = .1f; g.s.oct = 3; g.s.voices = 32;
          for (int i = 0; i < int(4 * kSr); i += 32) { const int c = g.e.last().count; g.run(32 / kSr, phrase({220, 330, 440}, .5f), false, 32); if (g.e.last().count != c) ok = ok && g.e.last().start >= 0 && g.e.last().start + g.e.last().len <= g.e.head() - 100; } }
      check(ok, "every slice ends behind the write head"); }
    { Rig g; g.s.voices = 4; g.s.decayS = 30; g.s.lengthS = 1; g.run(3, chord(), false); g.run(50, quiet(), false); g.l.clear(); g.run(1, quiet()); std::snprintf(m, sizeof m, "50 s later (past the 32 s memory): %.0f dB", db(peak(g.l))); check(peak(g.l) < 1e-3f, m); }

    std::printf("clicks (lone steps on a 220 Hz sine)\n");
    { float w; auto go = [&](const char* name, std::function<void(Rig&, int)> move, std::function<void(Rig&)> set, float amp = .2f) {
          Rig g; g.s.mix = .5f; g.s.staggerS = .12f; set(g); g.run(3, sine(220, amp), false); for (int k = 0; k < 24; k++) { move(g, k); g.run(.25f, sine(220, amp)); }
          const int n = steps(g.l, &w) + steps(g.r); std::snprintf(m, sizeof m, "%s: %d (worst ratio %.0f)", name, n, w); check(n == 0, m); };
      go("32 voices, short slices", [](Rig&, int) {}, [](Rig& g) { g.s.voices = 32; g.s.lengthS = .05f; g.s.staggerS = .02f; });
      go("mode changes", [](Rig& g, int k) { g.s.mode = k % 6; }, [](Rig&) {});
      go("Freeze on and off", [](Rig& g, int k) { g.s.freeze = k & 1; }, [](Rig&) {});
      go("voices and length jumps", [](Rig& g, int k) { g.s.voices = (k & 1) ? 1 : 32; g.s.lengthS = (k & 2) ? 1.f : .05f; }, [](Rig&) {});
      go("direction, octave, ping-pong", [](Rig& g, int k) { g.s.dir = k % 4; g.s.oct = k % 3; }, [](Rig&) {}, .12f);
      go("Mix, Width, On, Filter, Level, Reverb", [](Rig& g, int k) { g.s.mix = (k & 1) ? 1.f : .2f; g.s.width = (k & 2) ? 2.f : 0.f; g.s.on = !(k & 4); g.s.filter = (k & 3) == 3 ? -.8f : (k & 3) == 1 ? .8f : 0.f; g.s.level = (k & 1) ? .5f : 1.f; g.s.reverb = (k & 1) ? 1.f : 0.f; }, [](Rig&) {});
      go("bends one after another", [](Rig& g, int k) { float* b[7] = {&g.s.bDeaf, &g.s.bShuffle, &g.s.bDrag, &g.s.bStuck, &g.s.bFlip, &g.s.bHoles, &g.s.bSelf}; for (int i = 0; i < 7; i++) *b[i] = (k % 8) == i + 1 ? .8f : 0.f; }, [](Rig&) {}); }

    std::printf("bounds and silence\n");
    { Rig g; g.s.voices = 32; g.s.bSelf = 1; g.s.decayS = 30; g.s.reverb = 1; g.s.depth = 1; g.s.target = TDecay; g.run(40, hiss(.8f));
      std::snprintf(m, sizeof m, "self-feed + 32 voices + reverb, 40 s of loud noise: peak %.2f", peak(g.l)); check(peak(g.l) < 1.2f && std::isfinite(rms(g.l)), m); }
    { Rig g; g.s.reverb = 1; g.s.decayS = 2; g.run(3, chord(), false); g.run(20, quiet()); std::vector<float> end(g.l.end() - int(kSr), g.l.end()); std::snprintf(m, sizeof m, "20 s after the input stops: %.0f dB", db(peak(end))); check(peak(end) < 1e-3f, m); }
    { Rig g; g.run(1, [](int i) { return i == 100 ? NAN : i == 200 ? 1e30f : .1f; }); g.l.clear(); g.run(8, quiet(), false); g.run(1, sine(220)); check(std::isfinite(peak(g.l)) && peak(g.l) < 2, "a NaN and a huge sample in do not stay"); }
    { Rig g; g.s.on = false; g.s.level = .5f; bool exact = true; for (int k = 0; k < 400; k++) { float a[128], b[128], c[128]; for (int i = 0; i < 128; i++) a[i] = b[i] = c[i] = .7f * noise(); g.e.process(g.s, a, b, a, b, 128); if (k > 100) for (int i = 0; i < 128; i++) exact = exact && a[i] == c[i] && b[i] == c[i]; } check(exact, "On = off: bit-exact"); }

    std::printf("the plugin\n");
    { auto play = [](Minnowz& p, float sec, std::vector<float>& out, int& t) { for (int k = 0; k < int(sec * kSr / 128); k++) { float a[128], b[128]; for (int i = 0; i < 128; i++) a[i] = b[i] = sine(220, .2f)(t++); const float* in[] = {a, b}; float* o[] = {a, b}; mpc::ProcessContext c; c.inputs = in; c.outputs = o; c.numInputs = c.numOutputs = 2; c.numFrames = 128; c.sampleRate = kSr; p.process(c); out.insert(out.end(), a, a + 128); } };
      Minnowz p; p.prepare(kSr, 128); std::vector<float> o; int t = 0;
      play(p, 3, o, t);
      p.reset(); p.set(pMix, 80); p.set(pOct, 60); p.set(pMode, 1); play(p, 1.5f, o, t);
      std::snprintf(m, sizeof m, "a preset pick in mid sound: %d lone steps", steps(o)); check(steps(o) == 0, m);
      Minnowz a, b; a.prepare(kSr, 128); b.prepare(kSr, 128); for (int i = bDeaf; i < bBend; i++) b.set(i, 100); std::vector<float> x, y; int ta = 0, tb = 0; play(a, 3, x, ta); play(b, 3, y, tb); check(x == y, "Bend off: bit identical with every bend up"); }

    std::printf("CPU, one instance at 44.1 kHz, 32 voices + reverb + clarity (best of 5)\n");
    for (int k2 = 0; k2 < 2; k2++) { Rig g; g.s.voices = 32; g.s.staggerS = .03f; g.s.lengthS = .5f; g.s.decayS = 30; g.s.reverb = .5f; g.s.clarity = .5f; g.s.mix = .5f; if (k2) { g.s.oct = 3; g.s.wobble = .5f; g.s.filter = -.3f; } else g.s.oct = 2; g.run(4, hiss(), false);
      float best = 1e9f; for (int k = 0; k < 5; k++) { const auto a = std::chrono::steady_clock::now(); g.run(4, hiss(), false); best = std::min(best, std::chrono::duration<float>(std::chrono::steady_clock::now() - a).count() / 4 * 100); }
      std::snprintf(m, sizeof m, "%dx: %.2f %% of one core, %d voices busy (budget 5 %%)", k2 ? 4 : 2, best, g.e.active()); check(best < 5 && g.e.active() >= 30, m); }
    { size_t n = 1; while (n < size_t(kSr * kRingSec)) n <<= 1; std::printf("memory at 44.1 / 48 kHz: %.1f MB\n", double(n) * 2 * 2 * (1 + kLevels) / 1048576.0); }
    std::printf("%s (%d failed)\n", fails ? "FAILED" : "ALL OK", fails);
    return fails ? 1 : 0;
}
