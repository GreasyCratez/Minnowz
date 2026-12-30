// mn_engine.h - Minnowz: what you just played comes back as a shoal. No allocation outside prepare().
//
//   in -> attack detector (note list, Refresh, Dynamics) and a 32 s ring (16 bit, plus low-passed copies)
//      -> algorithm clock -> up to 32 voices (a slice of the ring, repeated: speed, direction, pan, decay)
//      -> Sample Rate -> Filter -> Tremolo -> reverb -> Clarity ducker (four bands, keyed by the dry) -> Width -> Mix
//
// A voice only reads audio that is already behind the write head, and lets go before the head comes round again.
// "Clearing" (Refresh, preset pick) moves a marker: nothing older than it is read again, so no megabytes are wiped.
// SPDX-License-Identifier: MIT
#pragma once
#include "mn_dsp.h"

namespace mn {

constexpr int kVoices = 32, kSlots = 48, kChunk = 32, kNotes = 16;
constexpr float kRingSec = 32.f, kMaxSpeed = 4.f;
constexpr int kMargin = 192;                          // a new slice ends this far behind the head (more than any copy's lag)
enum Mode { Shoal, Glint, Tide, Wake, Eddy, Splash };
enum Dir { Forward, Reverse, PingPong, Random };
enum Target { TCharacter, TLength, TSpread, TDensity, TDecay };

struct Settings {
    float level = 1;
    int mode = Shoal, voices = 12;
    float lengthS = .28f, staggerS = .14f, decayS = 3.8f;
    int repeats = 20, oct = 1, dir = Forward;          // oct: Shoal/Wake 0..3, Glint/Eddy/Splash set 0..4, Tide pattern 0..3
    float glide = 0, swellS = 1.34f, loose = 0;
    float refreshDb = -12, senseDb = -40, depth = 0;   // refreshDb <= -48.5 = Off
    int target = TCharacter;
    bool invert = false, freeze = false, on = true;
    float filter = 0, srate = 1, pitch = 0, wobble = 0, trem = 0, width = 1, clarity = 0, reverb = 0, mix = .5f;
    float bDeaf = 0, bShuffle = 0, bDrag = 0, bStuck = 0, bFlip = 0, bHoles = 0, bSelf = 0;
};

// what was last born, for the tests
struct Born { int64_t start = 0; int len = 0; float speed = 1; bool rev = false; int note = -1; int delay = 0; int count = 0; };

struct Note { int64_t start = 0, end = -1; float peak = 0; uint32_t id = 0; };

struct Voice {
    bool on = false;
    int64_t start = 0;
    int len = 1, wait = 0, level = 0, dirNow = 1, reps = -1, age = 0, life = -1, pat = 0;
    bool pingpong = false, stuck = false;
    int mode = 0, octv = 0;                             // the algorithm it was born in: it keeps its ways while it fades
    double pos = 0;
    float spWas = 0, cycWas = 0, speed = 1, amp = 1, mul = 1, rel = 1, relStep = 0, gl = 1, gr = 1, phase = 0, glideFrom = 1, glideAt = 1, glideStep = 0, offset = 0;
    uint32_t born = 0;
};

class Engine {
public:
    void prepare(float rate) {
        sr = clampf(rate, 8000, 192000);
        size_t n = 1;
        while (n < size_t(sr * kRingSec)) n <<= 1;
        mask = n - 1;
        for (auto& b : buf) b.assign(n, int16_t(0));
        for (auto& l : copy) for (auto& b : l) b.assign(n, int16_t(0));
        for (int l = 0; l < kLevels; l++) {
            const int N = kTaps[l], mid = (N - 1) / 2;
            const double fc = kStop[l] - .5 * (60 - 7.95) / (14.36 * (N - 1));
            std::vector<double> h(size_t(N), 0.0);
            double sum = 0;
            for (int i = 0; i < N; i++) { h[size_t(i)] = 2 * fc * sinc(2 * fc * (i - mid)) * windowed(i - mid, mid + 1, 5.65); sum += h[size_t(i)]; }
            fir[l].assign(size_t((mid + 4) & ~3), 0.f);
            for (int i = 0; i <= mid; i++) fir[l][size_t(i)] = float(h[size_t(i)] / sum * (i == mid ? .5 : 1.0));
        }
        kernel.assign(size_t((kPhases + 1) * kSinc), 0.f);
        for (int p = 0; p <= kPhases; p++) {
            double sum = 0, k[kSinc];
            for (int i = 0; i < kSinc; i++) { const double x = i - (kSinc / 2 - 1) - double(p) / kPhases; k[i] = sinc(x) * windowed(x, kSinc / 2, 7.0); sum += k[i]; }
            for (int i = 0; i < kSinc; i++) kernel[size_t(p * kSinc + i)] = float(k[i] / sum);
        }
        rev.prepare(sr);
        xk[0] = 1 - std::exp(-6.2831853f * 160.f / sr); xk[1] = 1 - std::exp(-6.2831853f * 800.f / sr); xk[2] = 1 - std::exp(-6.2831853f * 3500.f / sr);
        std::memset(hist, 0, sizeof hist); std::memset(back, 0, sizeof back); hp = 0;
        w = 0; warm = false;
        wipe();
    }
    // A preset pick (or a host reset) in mid sound: the wet sound sinks over a few ms, then everything is forgotten.
    void reset() { if (warm) dying = true; else wipe(); }

    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n) {
        for (int at = 0; at < n;) {
            const int m = std::min(n - at, kChunk);
            chunk(s, inL + at, inR + at, outL + at, outR + at, m);
            at += m;
        }
    }

    int active() const { int k = 0; for (auto& v : voices) k += v.on && v.relStep == 0; return k; }
    const Born& last() const { return born; }
    int onsets() const { return onsetCount; }
    int noteCount() const { return nNotes; }
    int refreshes() const { return refreshCount; }
    int64_t head() const { return w; }
    int64_t floorFrame() const { return floorAt; }

private:
    float frand() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return float(seed >> 8) * (1.f / 16777216.f); }
    float bi() { return 2 * frand() - 1; }

    void wipe() {
        for (auto& v : voices) v.on = false;
        rev.clear();
        nNotes = 0; floorAt = w; lastSound = -(int64_t(1) << 40); lastOnset = lastSound; answered = true;
        fast = dyn = 0; tick = wasAt = 0; before = 0; for (auto& x : was) x = 0; refr = 0; pending = 0; armed = true; quietFor = 0;
        clock = 0; dying = false; fade = 1; fresh = true; norm = 1; seed = 0x2545f491; born = Born(); onsetCount = refreshCount = 0;
        for (int c = 0; c < 2; c++) { lpA[c] = lpB[c] = hpA[c] = hpB[c] = held[c] = aa[c] = 0; for (int b = 0; b < 3; b++) zw[c][b] = zd[c][b] = 0; }
        for (int b = 0; b < 4; b++) { ed[b] = 0; bg[b] = 1; }
        shPhase = 1; lfo = 0;
    }
    int64_t oldest() const { return std::max(floorAt, w - int64_t(sr * (kRingSec - .5f))); }

    // ---- voices ------------------------------------------------------------------------------------------------------------
    void release(Voice& v, float ms) { const float st = 1.f / (ms * .001f * sr); if (v.relStep < st) v.relStep = st; v.stuck = false; }
    void releaseAll(float ms) { for (auto& v : voices) if (v.on) { if (v.wait > 0) v.on = false; else release(v, ms); } }
    int limitFor(const Settings& s) const {
        const int v = s.voices < 1 ? 1 : s.voices > kVoices ? kVoices : s.voices;
        if (s.mode == Wake) return std::max(1, v);
        if (s.mode == Eddy) return (v + 3) / 4;
        if (s.mode == Splash) return (v * 5 + 31) / 32;
        return v;
    }
    // A fixed level trim of the wet sound per algorithm, so that none ends up louder than what was played. Where notes pile
    // up (strings, long repeats, overlapping steps) the trim follows that setting; it never follows the signal.
    float modeTrim(const Settings& s) const {
        const int n = limitFor(s);
        float db = 0;
        if (s.mode == Shoal) db = n > 12 || s.bStuck > 0 ? -.6f : 0.f;          // big shoals, and held scraps
        else if (s.mode == Tide) db = -.5f;
        else if (s.mode == Wake) db = -std::max(0.f, std::min(4.f, float(n - 8))) - std::max(0.f, float(s.repeats - 30)) * .06f;
        else if (s.mode == Eddy) db = n >= 3 ? -4.2f : 0.f;
        else if (s.mode == Splash) db = n >= 4 ? -3.6f : n >= 2 ? -2.8f : 0.f;
        return std::pow(10.f, db * .05f);
    }
    Voice* take(int limit) {
        int live = 0; Voice* old = nullptr; Voice* free = nullptr;
        for (auto& v : voices) {
            if (!v.on) { if (!free) free = &v; continue; }
            if (v.relStep > 0) continue;
            live++;
            if (!old || v.born < old->born) old = &v;
        }
        if (live >= limit && old) release(*old, 12);
        return free;
    }
    Voice* spawn(const Settings& s, int64_t start, int len, float speed, int dir, int delay, int limit) {
        if (len < int(.015f * sr) || start < oldest()) return nullptr;
        Voice* v = take(limit);
        if (!v) return nullptr;
        *v = Voice();
        v->on = true; v->born = ++serial; v->mode = s.mode; v->octv = s.oct;
        if (s.bStuck > 0 && frand() < s.bStuck * .35f) { len = std::max(int(.015f * sr), std::min(len, int(.045f * sr))); v->stuck = true; }
        v->start = start; v->len = len; v->speed = clampf(speed, .125f, kMaxSpeed); v->wait = delay;
        v->pingpong = dir == PingPong;
        v->dirNow = dir == Reverse || (dir == Random && frand() < .5f) ? -1 : 1;
        v->mul = std::exp(-6.9f / (std::max(.05f, curDecay) * sr));
        const float pan = bi() * (.55f + .45f * s.loose);
        v->gl = 1 - std::max(0.f, pan); v->gr = 1 + std::min(0.f, pan);
        v->phase = frand();
        v->pat = int(serial & 1);
        v->offset = frand();
        if (s.glide > 0 && s.mode != Tide) { v->glideFrom = std::pow(2.f, -s.glide); v->glideAt = 0; v->glideStep = 1.f / ((.04f + .6f * s.glide) * sr); }
        v->level = -1;
        born.start = start; born.len = len; born.speed = v->speed; born.rev = v->dirNow < 0; born.delay = delay; born.note = -1; born.count++;
        return v;
    }
    float speedNow(const Settings& s) const { return std::pow(2.f, s.pitch / 12.f) * curRate; }
    static float setOf(int set, int k) {                    // five octave sets
        static const float st[5][3] = {{.5f, 1, 0}, {1, 2, 0}, {2, 0, 0}, {1, 2, 4}, {.5f, 1, 2}};
        static const int n[5] = {2, 2, 1, 3, 3};
        const int i = set < 0 ? 0 : set > 4 ? 4 : set;
        return st[i][((k % n[i]) + n[i]) % n[i]];
    }
    static float octOf(int i) { return i <= 0 ? .5f : i == 1 ? 1.f : i == 2 ? 2.f : 4.f; }

    // ---- the four cloud and arpeggio clocks ----------------------------------------------------------------------------------
    void cloud(const Settings& s, int at) {
        int len = int(curLength * sr * (1.f + .08f * bi()));
        int64_t start;
        if (s.freeze) {                                       // the held sound: anywhere in its last four seconds
            const int64_t end = w - kMargin, lo = std::max(oldest(), end - int64_t(4 * sr));
            len = int(std::min<int64_t>(len, end - lo));
            start = lo + int64_t(frand() * float(std::max<int64_t>(0, end - len - lo)));
        } else {
            const int64_t end = w - kMargin;
            start = std::max(end - len, oldest());
            len = int(end - start);
            if (lastSound < start) return;                    // nothing was played in there
        }
        float sp = 1;
        if (s.mode == Shoal) {
            sp = octOf(s.oct);
            const int steps = int(curLoose * 12 + .5f);
            if (steps > 0) sp *= std::pow(2.f, float(int(bi() * (steps + .99f))) / 12.f);
        } else if (s.mode == Glint) {
            sp = setOf(s.oct, deal++);
            if (curLoose > 0 && frand() < curLoose) { static const float iv[6] = {-7, -5, 5, 7, -12, 12}; sp *= std::pow(2.f, iv[int(frand() * 5.99f)] / 12.f); }
        }
        const int lim = limitFor(s);
        spawn(s, start, len, sp * speedNow(s), s.dir, at, lim);
    }
    // the part of the ring that holds note k: from its attack to the next one, no longer than the note length
    bool slice(const Settings&, int k, int64_t& start, int& len) const {
        const Note& nt = notes[k];
        start = std::max(nt.start, oldest());
        int64_t end = nt.end > 0 ? nt.end : w - kMargin;
        end = std::min(end, std::min<int64_t>(start + int64_t(curLength * sr), w - kMargin));
        len = int(end - start);
        return len >= int(.02f * sr);
    }
    int pick(const Settings& s, int k) {                   // the k-th note of the phrase, unless the bend shuffles them
        if (s.bShuffle > 0 && frand() < s.bShuffle) return int(frand() * (nNotes - .001f));
        return k % nNotes;
    }
    void strum(const Settings& s, int at) {                 // Wake: the answer, oldest note first
        answered = true;
        if (nNotes == 0) return;
        const int strings = limitFor(s);              // fewer notes than strings: they are doubled
        float delay = 0;
        for (int k = 0; k < strings; k++) {
            const int i = pick(s, k);
            int64_t start; int len;
            if (!slice(s, i, start, len)) continue;
            const float jitter = curLoose * .45f * bi() * curStagger;
            if (Voice* v = spawn(s, start, len, octOf(s.oct) * speedNow(s), s.dir, at + std::max(0, int((delay + jitter) * sr)), limitFor(s))) {
                v->reps = std::max(1, s.repeats);
                v->amp = .7f;                                       // a whole note again and again: kept under the playing
                v->mul = std::exp(-4.6f / (float(v->reps) * float(len) / v->speed));      // 40 dB down by the last repeat
                v->gl = k & 1 ? .6f : 1.f; v->gr = k & 1 ? 1.f : .6f;
                born.note = i;
            }
            delay += curStagger;
        }
    }
    void arp(const Settings& s, int at) {                   // Eddy and Splash: one step
        if (nNotes == 0) return;
        const bool splash = s.mode == Splash;
        const int i = splash ? int(frand() * (nNotes - .001f)) : pick(s, deal);
        int64_t start; int len;
        if (!slice(s, i, start, len)) return;
        float sp; int dir = s.dir;
        if (splash) { sp = setOf(s.oct, int(frand() * 5.99f)); dir = frand() < .5f ? Reverse : Forward; }
        else sp = setOf(s.oct, deal);
        const int lim = limitFor(s);
        if (Voice* v = spawn(s, start, len, sp * speedNow(s), dir, at, lim)) {
            v->life = std::max(int(.03f * sr), int(curStagger * sr * float(lim)));
            v->mul = 1;
            v->amp = splash ? .5f : .42f;
            born.note = i;
        }
        deal++;
    }

    // ---- listening -----------------------------------------------------------------------------------------------------------
    void listen(const Settings& s, float x, int at) {
        const int64_t now = w + at;
        const float a = std::fabs(x);
        fast = a > fast ? a : fast * fastDecay;
        const float thr = senseLin;
        if (fast > thr * .5f) lastSound = now;
        dyn = fast > dyn ? fast : dyn * dynDecay;
        if (refr > 0) refr--;
        if (++tick >= int(.001f * sr)) { tick = 0; was[wasAt] = fast; wasAt = (wasAt + 1) & 63;
            before = 0; for (int k = 15; k <= 55; k++) before = std::max(before, was[(wasAt - k) & 63]); }   // the loudest of 15..55 ms ago
        if (!armed && (fast < before * 1.15f || fast < thr * .7f)) armed = true;
        if (armed && refr == 0 && fast > thr && fast > before * 1.6f && fast - before > thr * 1.7f && !s.freeze) {
            armed = false; refr = int(.08f * sr);
            if (!(s.bDeaf > 0 && frand() < s.bDeaf * .9f)) onset(s, now);
        }
        if (pending > 0 && nNotes > 0) {
            notes[nNotes - 1].peak = std::max(notes[nNotes - 1].peak, a);
            if (--pending == 0 && s.refreshDb > -48.5f && notes[nNotes - 1].peak > refreshLin) {
                refreshCount++;
                releaseAll(15);
                const Note keep = notes[nNotes - 1];
                notes[0] = keep; nNotes = 1; floorAt = keep.start; deal = 0;
            }
        }
        // the note is over once it has died far away from its own peak
        if (nNotes > 0 && notes[nNotes - 1].end < 0 && pending == 0 && fast < std::max(thr * .5f, notes[nNotes - 1].peak * .05f)) notes[nNotes - 1].end = std::max(now, notes[nNotes - 1].start + int64_t(.06f * sr));
        // "you stopped": quiet against the last attack, or simply no new one for a long while
        const bool quiet = nNotes > 0 && fast < std::max(thr * .7f, notes[nNotes - 1].peak * .3f);
        quietFor = quiet ? quietFor + 1 : 0;
        if (s.mode == Wake && !answered && !s.freeze && (quietFor > int(.3f * sr) || now - lastOnset > int64_t(1.6f * sr))) strum(s, at);
    }
    void onset(const Settings& s, int64_t now) {
        onsetCount++;
        const int64_t start = std::max<int64_t>(floorAt, now - int64_t(.003f * sr));
        // a new phrase: after an answer (Wake) or after two seconds of nothing
        const bool fresh2 = (s.mode == Wake && answered) || now - lastOnset > int64_t(2.f * sr);
        if (fresh2) { nNotes = 0; deal = 0; }
        else if (nNotes > 0 && (notes[nNotes - 1].end < 0 || notes[nNotes - 1].end > start)) notes[nNotes - 1].end = start - int64_t(.004f * sr);
        const int keep = s.mode == Wake ? kNotes : 8;
        while (nNotes >= keep) { std::memmove(notes, notes + 1, sizeof(Note) * size_t(nNotes - 1)); nNotes--; }
        notes[nNotes].start = start; notes[nNotes].end = -1; notes[nNotes].peak = fast; notes[nNotes].id = ++noteId; nNotes++;
        if (lastOnset < now - int64_t(2.f * sr)) clock = curStagger * sr;           // the arpeggio starts one step after you do
        lastOnset = now; answered = false; pending = int(.02f * sr);
    }

    // ---- reading ---------------------------------------------------------------------------------------------------------------
    float hermite(const int16_t* b, double p) const {
        const int64_t i = whole(p);
        const float f = float(p - double(i));
        const float y0 = b[size_t(i - 1) & mask], y1 = b[size_t(i) & mask], y2 = b[size_t(i + 1) & mask], y3 = b[size_t(i + 2) & mask];
        const float c1 = .5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - .5f * y3, c3 = .5f * (y3 - y0) + 1.5f * (y1 - y2);
        return (((c3 * f + c2) * f + c1) * f + y1) * (1.f / kStore);
    }
    float resample(const int16_t* b, double p) const {
        const int64_t i = whole(p);
        const float* k = &kernel[size_t(int((p - double(i)) * kPhases + .5) * kSinc)];
        const size_t at = size_t(i - (kSinc / 2 - 1)) & mask;
        const int16_t* x = b + at;
        int16_t tmp[kSinc];
        if (at + kSinc > mask + 1) { for (int j = 0; j < kSinc; j++) tmp[j] = b[(at + size_t(j)) & mask]; x = tmp; }
        return sum4(load4(x) * load4(k) + load4(x + 4) * load4(k + 4) + load4(x + 8) * load4(k + 8)) * (1.f / kStore);
    }
    static float tideSemi(int pattern, int pat, float p) {
        if (pattern == 0) return -12 + 12 * p;                 // up from an octave below
        if (pattern == 1) return 12 - 24 * p;                  // fall from two times to half
        if (pattern == 2) return 12 * p;                       // up to an octave above
        return (pat ? -12 : 12) * p;                           // half up, half down
    }

    void render(const Settings& s, Voice& v, float* wl, float* wr, float* power, int n) {
        int i = 0;
        if (v.wait > 0) { i = std::min(v.wait, n); v.wait -= i; if (i >= n) return; }
        if (v.start < oldest() - int64_t(.02f * sr) && !s.freeze) release(v, 15);   // the head is coming round
        if (v.life > 0 && v.age >= v.life) release(v, 12);
        // pitch for this chunk
        float sp = v.speed, cyc = 1;
        if (s.wobble > 0 || curWobble > 0) sp *= 1.f + curWobble * .022f * std::sin(6.2831853f * (lfo + v.phase));
        if (s.bDrag > 0) sp *= 1.f - s.bDrag * .3f * (.5f + .5f * std::sin(6.2831853f * (lfo * .17f)));
        if (v.mode == Tide) {
            const double t = double(tideClock) + double(v.offset * curLoose);
            const float p = float(t - std::floor(t));
            sp *= std::pow(2.f, tideSemi(v.octv, v.pat, p) / 12.f);
            const float u = clampf(std::min(p, 1 - p) * s.swellS * 25.f, 0, 1); cyc = u * u * (3 - 2 * u);    // 40 ms in and out of every sweep
        }
        if (v.glideAt < 1) { sp *= v.glideFrom + (1 - v.glideFrom) * v.glideAt; v.glideAt = std::min(1.f, v.glideAt + v.glideStep * float(n - i)); }
        sp = clampf(sp, .1f, kMaxSpeed);
        if (v.level < 0) v.level = levelFor(v.mode == Tide ? std::min(kMaxSpeed, v.speed * (v.octv == 0 ? 1.f : 2.f)) : sp);
        if (v.pos < 1.0 + sp && levelFor(sp) > v.level) v.level = levelFor(sp);   // at a repeat start the envelope is at zero
        const int lv = v.level;
        const int16_t* bl = lv ? copy[lv - 1][0].data() : buf[0].data();
        const int16_t* br = lv ? copy[lv - 1][1].data() : buf[1].data();
        const bool plain = lv == 0 && sp > .94f && sp <= kTop[0];
        const float len = float(v.len), edge = 1.f / std::max(8.f, std::min(.008f * sr, len * .25f));
        const float dHole = (holesG - holesWas) / float(n);
        const float g0 = v.amp * v.rel;
        if (v.spWas <= 0) { v.spWas = sp; v.cycWas = cyc; }
        const float dSp = (sp - v.spWas) / float(n), dCyc = (cyc - v.cycWas) / float(n), cycEnd = cyc, spEnd = sp;
        sp = v.spWas; cyc = v.cycWas; v.spWas = spEnd; v.cycWas = cycEnd;
        for (; i < n; i++) {
            sp += dSp; cyc += dCyc;
            const float p = float(v.pos);
            float e = std::min(p, len - 1 - p) * edge;
            e = e < 0 ? 0 : e > 1 ? 1 : e;
            e = e * e * (3 - 2 * e);                          // no corners at either end of a repeat
            e *= v.amp * v.rel * v.rel * (3 - 2 * v.rel) * cyc;
            const double at = v.dirNow > 0 ? double(v.start) + v.pos : double(v.start) + double(v.len - 1) - v.pos;
            float a, b;
            if (plain) { a = hermite(bl, at); b = hermite(br, at); }
            else { a = resample(bl, at); b = resample(br, at); }
            const float holes = holesWas + dHole * float(i);
            if (holes > 0) {                                  // whole pieces of the memory have dropped out
                const uint32_t cell = uint32_t(int64_t(at) >> 9) * 2654435761u;
                const float gone = clampf((holes * 190.f - float(cell >> 24)) * (1.f / 24.f), 0, 1);
                if (gone > 0) { const float t = float(int64_t(at) & 511), u = clampf(std::min(t, 511 - t) / 128.f, 0, 1), keep = 1 - gone * u * u * (3 - 2 * u); a *= keep; b *= keep; }
            }
            wl[i] += a * e * v.gl; wr[i] += b * e * v.gr;
            if (!v.stuck) v.amp *= v.mul;
            if (v.relStep > 0) { v.rel -= v.relStep; if (v.rel <= 0) { v.on = false; return; } }
            v.age++;
            v.pos += sp;
            if (v.pos >= len - 1) {
                v.pos = 0;
                if (v.pingpong) v.dirNow = -v.dirNow;
                if (v.reps > 0 && --v.reps == 0) { v.on = false; return; }
            }
        }
        if (v.amp < .008f) release(v, 10);
        *power += g0 * g0;
    }

    // What was just written at w, low-passed into the copies (each lands `lag` frames behind, so they line up). From Dotz.
    void record(float l, float r, int64_t now) {
        hp = (hp + 1) & (kHist - 1);
        const int q = (kHist - hp) & (kHist - 1);
        const float x[2] = {l, r};
        for (int c = 0; c < 2; c++) { hist[c][hp] = hist[c][hp + kHist] = x[c]; back[c][q] = back[c][q + kHist] = x[c]; }
        for (int lv = 0; lv < kLevels; lv++) {
            const int N = kTaps[lv], half = int(fir[lv].size());
            const size_t to = size_t(now - int64_t((N - 1) / 2)) & mask;
            for (int c = 0; c < 2; c++) {
                const float* a = &hist[c][hp + kHist - (N - 1)];
                const float* z = &back[c][q];
                V4 acc = {0, 0, 0, 0};
                for (int j = 0; j < half; j += 4) acc += load4(&fir[lv][size_t(j)]) * (load4(a + j) + load4(z + j));
                copy[lv][c][to] = int16_t(clampf(sum4(acc), -3.999f, 3.999f) * kStore);
            }
        }
    }

    void chunk(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n) {
        const float nf = float(n);
        fastDecay = std::exp(-1.f / (.03f * sr)); dynDecay = std::exp(-1.f / (.25f * sr));
        senseLin = std::pow(10.f, s.senseDb * .05f); refreshLin = std::pow(10.f, s.refreshDb * .05f);
        if (s.mode != lastMode) { if (lastMode >= 0) { releaseAll(12); clock = 0; deal = 0; answered = true; } lastMode = s.mode; }

        // ---- dynamics: how hard you play moves one target --------------------------------------------------------------------
        const float db = 20.f * std::log10(dyn + 1e-6f);
        float m = clampf((db - s.senseDb) / std::max(6.f, -6.f - s.senseDb), 0, 1) * s.depth;
        if (s.invert) m = s.depth - m;
        curLength = s.lengthS; curStagger = s.staggerS; curDecay = s.decayS; curLoose = s.loose; curRate = s.srate >= .999f ? 1.f : .25f * std::pow(4.f, s.srate);
        curWobble = s.wobble; float filt = s.filter, width = s.width;
        if (s.depth > 0) switch (s.target) {
            case TLength: curLength *= 1 + 2 * m; break;
            case TSpread: curLoose = clampf(curLoose + m, 0, 1); width = std::min(2.f, width + m); break;
            case TDensity: curStagger /= 1 + 3 * m; break;
            case TDecay: curDecay *= 1 + 3 * m; break;
            default: filt = clampf(filt - .6f * s.depth + .9f * m, -1, 1); curWobble = clampf(curWobble + .5f * m, 0, 1);
        }
        if (s.bDrag > 0) curStagger *= 1 + s.bDrag * (.8f + .8f * std::sin(6.2831853f * lfo * .23f));
        curStagger = std::max(.015f, curStagger);
        lfo += 3.1f * nf / sr; if (lfo > 1000.f) lfo -= 1000.f;
        tideClock += double(nf) / (double(sr) * std::max(.3f, s.swellS)); if (tideClock > 1000.0) tideClock -= 1000.0;

        // ---- ears and clocks -----------------------------------------------------------------------------------------------
        for (int i = 0; i < n; i++) {
            listen(s, .5f * (inL[i] + inR[i]), i);
            if (s.mode <= Tide) {
                clock += 1;
                if (clock >= curStagger * sr) {
                    clock = 0;
                    if (curLoose > 0) clock = bi() * curLoose * .25f * curStagger * sr;
                    cloud(s, i);
                }
            } else if (s.mode >= Eddy) {
                clock += 1;
                const bool running = nNotes > 0 && (s.freeze || w + i - lastOnset < int64_t(5.f * sr));
                if (clock >= curStagger * sr) {
                    clock = 0;
                    if (curLoose > 0) clock = bi() * curLoose * .4f * curStagger * sr;
                    if (running) arp(s, i);
                }
            }
        }

        // ---- the voices -----------------------------------------------------------------------------------------------------
        float wl[kChunk] = {}, wr[kChunk] = {}, power = 0;
        holesWas = holesG;
        holesG = fresh ? s.bHoles : holesG + (s.bHoles - holesG) * std::min(1.f, nf / (.1f * sr));
        if (fresh) holesWas = holesG;
        for (auto& v : voices) if (v.on) render(s, v, wl, wr, &power, n);
        const float want = 1.f / std::sqrt(std::max(1.f, power * .8f));
        const float nk = 1 - std::exp(-nf / ((want < norm ? .012f : .25f) * sr));
        const float dNorm = fresh ? 0.f : (want - norm) * nk / nf;
        if (fresh) norm = want;

        // ---- after the voices --------------------------------------------------------------------------------------------------
        const float k = 1 - std::exp(-nf / (.02f * sr));
        auto ramp = [&](float& v, float t, float& st) { if (fresh || std::fabs(t - v) < 1e-5f) v = t; const float goal = v + (t - v) * k; st = (goal - v) / nf; };
        float dLv, dDry, dWet, dRv, dLp, dHp, dHm, dWd, dSelf;
        ramp(level, s.on ? s.level : 1.f, dLv);
        ramp(dryG, s.on ? std::pow(std::max(0.f, std::cos(s.mix * 1.57079633f)), 1.0f) : 1.f, dDry);
        ramp(wetG, s.on ? std::pow(std::sin(s.mix * 1.57079633f), 1.2f) * 1.14f * modeTrim(s) : 0.f, dWet);
        ramp(revG, s.reverb, dRv);
        ramp(lpK, filt < 0 ? 1 - std::exp(-6.2831853f * 16000.f * std::pow(1.f / 50.f, -filt) / sr) : 1.f, dLp);
        ramp(hpK, 1 - std::exp(-6.2831853f * 20.f * std::pow(100.f, std::max(0.f, filt)) / sr), dHp);
        ramp(hpM, clampf(filt * 8, 0, 1), dHm);
        ramp(widthG, width, dWd);
        ramp(selfG, s.bSelf * .8f, dSelf);
        // tremolo
        const float trem = 1.f - s.trem * (.5f + .5f * std::sin(6.2831853f * lfo * 1.7f));
        if (fresh) tremG = trem;
        const float dTr = (trem - tremG) / nf;
        // Clarity: per band, the wet steps back while the dry is busy there
        float dbg[4];
        {
            const float c = clampf(s.clarity, 0, 1);
            for (int b = 0; b < 4; b++) {
                float busy = clampf(ed[b] * 9.f, 0, 1);
                if (s.bFlip > 0) busy += (1 - 2 * busy) * s.bFlip;          // the ducker inverted
                const float amount = std::max(c, s.bFlip);
                const float g = 1.f - amount * busy * .9f;
                const float gk = 1 - std::exp(-nf / ((g < bg[b] ? .008f : .12f) * sr));
                dbg[b] = fresh ? 0.f : (g - bg[b]) * gk / nf;
                if (fresh) bg[b] = g;
            }
        }
        const float shStep = curRate;                                     // sample and hold at the lowered rate
        const float aaK = curRate >= .999f ? 1.f : 1 - std::exp(-6.2831853f * .42f * curRate);
        const float fadeStep = dying ? -1.f / (.006f * sr) : 1.f / (.01f * sr);

        for (int i = 0; i < n; i++) {
            float wet[2] = {wl[i] * norm, wr[i] * norm};
            shPhase += shStep;
            const bool take = shPhase >= 1;
            if (take) shPhase -= 1;
            const float dl = inL[i], dr = inR[i];
            for (int c = 0; c < 2; c++) {
                if (curRate < .999f) { aa[c] += aaK * (wet[c] - aa[c]); if (take) held[c] = aa[c]; wet[c] = held[c]; }
                lpA[c] += lpK * (wet[c] - lpA[c]) + 1e-20f; lpA[c] -= 1e-20f;
                lpB[c] += lpK * (lpA[c] - lpB[c]);
                hpA[c] += hpK * (lpB[c] - hpA[c]);
                const float h1 = lpB[c] - hpA[c];
                hpB[c] += hpK * (h1 - hpB[c]);
                wet[c] = (lpB[c] + hpM * (h1 - hpB[c] - lpB[c])) * tremG;
            }
            float rl, rr;
            rev.run(wet[0], wet[1], rl, rr);
            const float room = 1.f - .3f * revG;
            float o[2] = {(wet[0] + rl * revG * .9f) * room, (wet[1] + rr * revG * .9f) * room};
            // ---- the ducker's bands (they add back to exactly the input when nothing ducks) ----
            const float dry[2] = {dl, dr};
            float bandD[4] = {0, 0, 0, 0};
            for (int c = 0; c < 2; c++) {
                for (int b = 0; b < 3; b++) { zw[c][b] += xk[b] * (o[c] - zw[c][b]) + 1e-20f; zw[c][b] -= 1e-20f; zd[c][b] += xk[b] * (dry[c] - zd[c][b]) + 1e-20f; zd[c][b] -= 1e-20f; }
                o[c] = zw[c][0] * bg[0] + (zw[c][1] - zw[c][0]) * bg[1] + (zw[c][2] - zw[c][1]) * bg[2] + (o[c] - zw[c][2]) * bg[3];
                bandD[0] += std::fabs(zd[c][0]); bandD[1] += std::fabs(zd[c][1] - zd[c][0]); bandD[2] += std::fabs(zd[c][2] - zd[c][1]); bandD[3] += std::fabs(dry[c] - zd[c][2]);
            }
            for (int b = 0; b < 4; b++) { const float x = bandD[b] * .5f; ed[b] += (x - ed[b]) * (x > ed[b] ? 120.f / sr : 7.f / sr); bg[b] += dbg[b]; }
            const float mid = .5f * (o[0] + o[1]), side = .5f * (o[0] - o[1]) * widthG;
            fade = clampf(fade + fadeStep, 0, 1);
            const float xl = (mid + side) * wetG * fade, xr = (mid - side) * wetG * fade;

            // ---- the memory -------------------------------------------------------------------------------------------------
            if (!s.freeze) {
                float x[2] = {dl, dr};
                const size_t pos = size_t(w) & mask;
                for (int c = 0; c < 2; c++) {
                    if (!(x[c] == x[c])) x[c] = 0;
                    if (selfG > 0) x[c] = x[c] * (1 - .3f * selfG) + soft((c ? xr : xl) * selfG);
                    x[c] = clampf(x[c], -3.99f, 3.99f);
                    buf[c][pos] = int16_t(x[c] * kStore);
                }
                record(x[0], x[1], w);
            }
            // ---- out ------------------------------------------------------------------------------------------------------------
            level += dLv; dryG += dDry; wetG += dWet; revG += dRv; lpK += dLp; hpK += dHp; hpM += dHm; widthG += dWd; selfG += dSelf; norm += dNorm; tremG += dTr;
            if (!s.on && std::fabs(dryG - 1) < 1e-4f && wetG < 1e-4f && std::fabs(level - 1) < 1e-4f) { outL[i] = dl; outR[i] = dr; }
            else {
                const float yl = dl * dryG, yr = dr * dryG;
                const float fl = std::max(.8f, std::fabs(yl)), fr = std::max(.8f, std::fabs(yr));   // the wet never pushes past .99
                outL[i] = level * ceiling(yl + xl, fl, std::max(.001f, .99f - fl));
                outR[i] = level * ceiling(yr + xr, fr, std::max(.001f, .99f - fr));
            }
            if (!s.freeze) w++;
        }
        for (int c = 0; c < 2; c++) if (!(std::fabs(lpA[c]) < 64) || !(std::fabs(zw[c][0]) < 64) || !(std::fabs(zd[c][0]) < 64)) { wipe(); break; }
        warm = true; fresh = false;
        if (dying && fade <= 0) { wipe(); fade = 0; fresh = false; }           // the dry side keeps gliding
    }

    float sr = 44100;
    size_t mask = 0;
    std::vector<int16_t> buf[2], copy[kLevels][2];
    std::vector<float> fir[kLevels], kernel;
    float hist[2][2 * kHist]{}, back[2][2 * kHist]{};
    int hp = 0;
    Reverb rev;
    Voice voices[kSlots];
    Note notes[kNotes];
    Born born;
    int nNotes = 0, deal = 0, lastMode = -1, refr = 0, pending = 0, quietFor = 0, onsetCount = 0, refreshCount = 0;
    uint32_t seed = 1, serial = 0, noteId = 0;
    int64_t w = 0, floorAt = 0, lastSound = 0, lastOnset = 0;
    double tideClock = 0;
    bool answered = true, armed = true, warm = false, fresh = true, dying = false;
    float before = 0, fast = 0, dyn = 0, clock = 0, fade = 1, norm = 1;
    float holesG = 0, holesWas = 0, was[64]{}; int wasAt = 0, tick = 0;
    float fastDecay = .999f, dynDecay = .999f, senseLin = .01f, refreshLin = .25f;
    float curLength = .3f, curStagger = .15f, curDecay = 4, curLoose = 0, curRate = 1, curWobble = 0;
    float level = 1, dryG = 1, wetG = 0, revG = 0, lpK = 1, hpK = 0, hpM = 0, widthG = 1, selfG = 0, tremG = 1, shPhase = 1, lfo = 0;
    float lpA[2]{}, lpB[2]{}, hpA[2]{}, hpB[2]{}, held[2]{}, aa[2]{}, xk[3]{}, zw[2][3]{}, zd[2][3]{}, ed[4]{}, bg[4]{1, 1, 1, 1};
};

}  // namespace mn
