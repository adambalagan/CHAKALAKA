#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// The whole sound: one siren voice, a crank that sets its speed, and a driven, filtered echo.
namespace chak
{
constexpr double pi = 3.14159265358979323846;

struct Settings
{
    float freq = 520, rate = 0.8f, depth = 42, tone = 16000, rel = 2, velo = 100, delaySec = 0.375f, fb = 60, mix = 45, cut = 2200, res = 20, drive = 0, vol = 70, crank = 0;
    int wave = 1, lfoWave = 2, ftype = 0, slope = 1;
    bool latch = false, dbl = false;
};

// ------------------------------------------------------------------ filter
struct Coefs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    enum Type { lowpass, bandpass, highpass, peaking };

    static Coefs make (int t, double f, double q, double gainDb, double sr)
    {
        const double w = 2 * pi * std::min (f, sr * 0.49) / sr, c = std::cos (w), al = std::sin (w) / (2 * q), A = std::pow (10.0, gainDb / 40);
        double b0, b1, b2, a0, a1 = -2 * c, a2;
        if (t == lowpass)       { b0 = (1 - c) / 2; b1 = 1 - c;    b2 = b0;         a0 = 1 + al;     a2 = 1 - al; }
        else if (t == highpass) { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0;         a0 = 1 + al;     a2 = 1 - al; }
        else if (t == bandpass) { b0 = al;          b1 = 0;        b2 = -al;        a0 = 1 + al;     a2 = 1 - al; }
        else                    { b0 = 1 + al * A;  b1 = -2 * c;   b2 = 1 - al * A; a0 = 1 + al / A; a2 = 1 - al / A; }
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }
    double magnitude (double f, double sr) const
    {
        const double w = 2 * pi * f / sr, c = std::cos (w), s = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        return std::hypot (b0 + b1 * c + b2 * c2, b1 * s + b2 * s2) / std::hypot (1 + a1 * c + a2 * c2, a1 * s + a2 * s2);
    }
};

struct Biquad
{
    Coefs k; double z1 = 0, z2 = 0;
    double run (double x) { const double y = k.b0 * x + z1; z1 = k.b1 * x - k.a1 * y + z2; z2 = k.b2 * x - k.a2 * y; return y; }
    void clear() { z1 = z2 = 0; }
};

// How far the peak sits above or below 0 dB at the cutoff
inline double peakLow (int ftype) { return ftype == 1 ? 0.0 : -3.0; }
inline double peakDb (int ftype, double res) { const double a = peakLow (ftype); return a + (16 - a) * res / 100; }

// The 6 / 12 / 18 / 24 dB filter as up to four chained sections. The screen draws its curve from the same numbers.
struct FilterShape
{
    std::array<Coefs, 4> k; int n = 0; double boost = 1;

    FilterShape() = default;
    FilterShape (int ftype, int slope, double f, double res, double sr)
    {
        const double up = std::pow (10.0, (peakDb (ftype, res) + 3) / 20);
        if (ftype == 1)
        {
            n = slope + 1;
            for (int i = 0; i < n; ++i) k[(size_t) i] = Coefs::make (Coefs::bandpass, f, (0.5 + res / 100 * 5) / std::sqrt ((double) n), 0, sr);
            boost = std::pow (10.0, peakDb (ftype, res) / 20);
            return;
        }
        const int t = ftype == 0 ? Coefs::lowpass : Coefs::highpass;
        auto add = [this] (Coefs c) { k[(size_t) n++] = c; };
        // a one-pole slope: a two-pole section whose second pole is parked at the edge of hearing
        auto onePole = [&]
        {
            const double a = std::tan (pi * f / sr), b = std::tan (pi * (ftype == 0 ? std::min (20000.0, sr * 0.46) : 10.0) / sr), w = std::sqrt (a * b);
            return Coefs::make (t, std::atan (w) * sr / pi, w / (a + b), 0, sr);
        };
        switch (slope)
        {
            case 0:  add (onePole()); add (Coefs::make (Coefs::peaking, f, 1.4, 20 * std::log10 (up), sr)); break;
            case 1:  add (Coefs::make (t, f, 0.7071 * up, 0, sr)); break;
            case 2:  add (onePole()); add (Coefs::make (t, f, up, 0, sr)); break;
            default: add (Coefs::make (t, f, 0.5412, 0, sr)); add (Coefs::make (t, f, 1.3066 * up, 0, sr));
        }
    }
    double db (double f, double sr) const
    {
        double m = boost;
        for (int i = 0; i < n; ++i) m *= k[(size_t) i].magnitude (f, sr);
        return 20 * std::log10 (m + 1e-9);
    }
};

// tanh with first-order antialiasing, so heavy drive doesn't whistle
struct SoftClip
{
    double x1 = 0, F1 = 0;
    static double F (double x) { const double a = std::abs (x); return a - 0.6931471805599453 + std::log1p (std::exp (-2 * a)); }
    double run (double x)
    {
        const double Fx = F (x), d = x - x1, y = std::abs (d) < 1e-4 ? std::tanh (0.5 * (x + x1)) : (Fx - F1) / d;
        x1 = x; F1 = Fx; return y;
    }
    void clear() { x1 = F1 = 0; }
};

struct Smooth
{
    double v = 0, k = 1;
    void time (double sec, double rate) { k = 1 - std::exp (-1.0 / (sec * rate)); }
    double to (double t) { return v += (t - v) * k; }
};

// ------------------------------------------------------------------ voice
struct Voice
{
    bool on = false, fading = false; int wait = 0, age = 0, dur = 0; double ph = 0, lfo = 0, fade = 1, fadeK = 1;

    void start (int waitSamples, int lengthSamples) { *this = {}; on = true; wait = waitSamples; dur = lengthSamples; }
    void stop (double sec, double sr) { if (wait > 0) on = false; else if (! fading) { fading = true; fadeK = std::exp (-1.0 / (sec * sr)); } }

    static double shape (int w, double p)
    {
        switch (w)
        {
            case 0:  return std::sin (2 * pi * p);
            case 1:  return p < 0.5 ? 1 : -1;
            case 2:  return p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4;
            default: return p < 0.5 ? 2 * p : 2 * p - 2;
        }
    }
    static double blep (double p, double d)
    {
        if (p < d) { p /= d; return p + p - p * p - 1; }
        if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; }
        return 0;
    }
    static double osc (int w, double p, double d)
    {
        double y = shape (w, p);
        if (w == 1) y += blep (p, d) - blep (std::fmod (p + 0.5, 1.0), d);
        if (w == 3) y -= blep (std::fmod (p + 0.5, 1.0), d);
        return y;
    }
    double run (int wave, int lfoWave, double baseHz, double lfoHz, double depthCents, bool lead, double sr)
    {
        if (wait > 0) { --wait; return 0; }
        double l = shape (lfoWave, lfo);
        if (lead && age < 0.018 * sr) l -= 2;                       // the little low pickup at the start of a wheel up
        const double hz = std::min (baseHz * std::exp2 (depthCents * l / 1200), sr * 0.45), d = hz / sr;
        const double attack = std::min (1.0, age / (0.008 * sr)), y = osc (wave, ph, d) * attack * fade;
        ph += d; ph -= std::floor (ph); lfo += lfoHz / sr; lfo -= std::floor (lfo); ++age;
        if (dur > 0 && age >= dur) stop (0.016, sr);
        if (fading) { fade *= fadeK; if (fade < 1e-4) on = false; }
        return y;
    }
};

// ------------------------------------------------------------------ engine
class Engine
{
public:
    static constexpr double doubleLength = 0.868, doubleGap = 0.187, blipLength = 0.077;
    Settings s;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        line.assign ((size_t) (sr * 10.5), 0.0f);
        for (auto* x : { &sFb, &sMix, &sVol, &sTone, &sCut, &sRes, &sDrive, &sDepth }) x->time (0.02, sr);
        sFreq.time (0.01, sr); sDelay.time (0.08, sr); sSpin.time (0.002, sr);
        snap(); clear();
    }
    void clear()
    {
        std::fill (line.begin(), line.end(), 0.0f);
        for (auto& f : filt) f.clear();
        toneF.clear(); clipA.clear(); clipB.clear(); clipC.clear();
        for (auto& v : voices) v.on = false;
        mainVoice = -1; nNotes = 0; held = false; late = 0; spin = 0; sSpin.v = 0;
    }

    // velocity sets how fast the disc is thrown. 100 is normal speed.
    double throwOf (int vel) const
    {
        const double x = vel <= 100 ? 0.35 + 0.65 * vel / 100 : 1 + 0.35 * (vel - 100) / 27;
        return 1 + (x - 1) * s.velo / 100;
    }
    void noteOn (int n, int vel)
    {
        drop (n);
        if (s.latch && held && note == n) { letGo(); return; }
        const bool slide = held && nNotes > 0 && ! s.latch;
        if (nNotes < (int) notes.size()) notes[(size_t) nNotes++] = n;
        if (slide) { note = n; goal = throwOf (vel); spin = std::max (spin, goal); }
        else hit (n, vel);
    }
    void noteOff (int n)
    {
        const int before = nNotes; drop (n);
        if (s.latch || before == nNotes) return;
        if (nNotes > 0) note = notes[(size_t) nNotes - 1]; else letGo();
    }
    void releaseAll() { nNotes = 0; if (held) letGo(); }

    // out: the siren with its echo. wet: just the echo, for the spectrum behind the filter graph.
    void process (float* out, float* wet, int num)
    {
        const int len = (int) line.size();
        for (int i = 0; i < num; ++i)
        {
            if (tick == 0) control();
            tick = (tick + 1) & 15;

            const double sp = sSpin.to (spin), f = sFreq.to (s.freq * std::exp2 ((note - 60) / 12.0)) * std::max (0.04, sp), dep = sDepth.to (s.depth) * 24;
            double dry = 0;
            for (auto& v : voices) if (v.on) dry += v.run (s.wave, s.lfoWave, f, s.rate * std::max (0.15, sp), dep, s.dbl, sr);
            dry = toneF.run (dry * 0.5 * std::min (1.0, sp * 1.6));

            const double pos = std::clamp (sDelay.to (s.delaySec) * sr, 4.0, (double) len - 8);
            const double d = drv, x = clipA.run (read (pos, len) * d) / d;
            double y = x;
            for (int k = 0; k < shape.n; ++k) y = filt[(size_t) k].run (y);
            y = clipB.run (y * shape.boost);
            line[(size_t) w] = (float) (dry + y * sFb.to (s.fb / 100.0) * fbScale);
            if (++w >= len) w = 0;
            // below 100% feedback the echo always dies out, whatever drive and resonance do. The loudness comes back here.
            const double e = clipC.run (y * makeup), v = sVol.to (s.vol / 100.0);
            wet[i] = (float) e;
            out[i] = (float) limit ((dry + e * sMix.to (s.mix / 100.0) * 1.4) * v * v * 1.3);
        }
    }
    double spinNow() const { return spin; }
    double detuneSpin() const { return sSpin.v; }
    bool isHeld() const { return held; }

private:
    double sr = 44100, spin = 0, goal = 1, drv = 1, makeup = 1, fbScale = 1;
    int tick = 0, w = 0, note = 60, nNotes = 0, late = 0, sinceHit = 0, mainVoice = -1; bool held = false, wasLatch = false;
    std::array<int, 32> notes {}; std::array<Voice, 6> voices; std::vector<float> line;
    Smooth sFb, sMix, sVol, sTone, sCut, sRes, sDrive, sDepth, sFreq, sDelay, sSpin;
    std::array<Biquad, 4> filt; Biquad toneF; SoftClip clipA, clipB, clipC; FilterShape shape;

    void snap()
    {
        sFb.v = s.fb / 100; sMix.v = s.mix / 100; sVol.v = s.vol / 100; sTone.v = s.tone; sCut.v = s.cut; sRes.v = s.res; sDrive.v = s.drive; sDepth.v = s.depth; sFreq.v = s.freq; sDelay.v = s.delaySec;
    }
    void drop (int n) { int j = 0; for (int i = 0; i < nNotes; ++i) if (notes[(size_t) i] != n) notes[(size_t) j++] = notes[(size_t) i]; nNotes = j; }

    int begin (int wait, int dur)
    {
        int best = 0;
        for (int i = 0; i < (int) voices.size(); ++i) { if (! voices[(size_t) i].on) { best = i; break; } if (voices[(size_t) i].fade < voices[(size_t) best].fade) best = i; }
        voices[(size_t) best].start (wait, dur); return best;
    }
    bool sounding() const { return mainVoice >= 0; }
    void silence() { if (mainVoice >= 0) voices[(size_t) mainVoice].stop (0.006, sr); mainVoice = -1; }
    void hit (int n, int vel)
    {
        const bool hand = s.crank > 0;
        note = n; goal = throwOf (vel); held = true; late = 0; sinceHit = 0;
        if (! sounding()) sFreq.v = s.freq * std::exp2 ((note - 60) / 12.0);
        spin = goal; sSpin.v = goal;
        if (! hand) silence();
        if (! sounding())
        {
            if (s.dbl) { for (auto& v : voices) if (v.on && v.dur > 0) v.stop (0.006, sr); begin (0, (int) (blipLength * sr)); }
            mainVoice = begin (s.dbl ? (int) (doubleGap * sr) : 0, 0);
        }
    }
    void letGo()
    {
        const int left = s.dbl ? (int) (doubleLength * sr) - sinceHit : 0;   // a quick tap still plays the whole signal
        if (left > 0) { late = left; return; }
        held = false; late = 0;
    }
    void control()   // every 16 samples
    {
        if (wasLatch && ! s.latch && held) releaseAll();
        wasLatch = s.latch;
        sinceHit = std::min (sinceHit + 16, 1 << 28);
        if (late > 0 && (late -= 16) <= 0) { late = 0; held = false; }

        const bool hand = s.crank > 0; const double g = std::max (held ? goal : 0.0, (double) s.crank), dt = 16 / sr;
        spin += (g - spin) * (1 - std::exp (-dt / (g > spin ? 0.4 : hand ? 0.6 : s.rel / 3.1)));
        if (spin < 0.045 && g < 0.01) spin = 0;
        if (spin > 0.06 && ! sounding()) mainVoice = begin (0, 0);
        else if (spin < 0.045 && sounding()) silence();

        auto step = [] (Smooth& x, double t) { for (int i = 0; i < 16; ++i) x.to (t); return x.v; };
        const double cut = step (sCut, s.cut), res = step (sRes, s.res);
        drv = std::pow (10.0, step (sDrive, s.drive) / 20);
        makeup = 0.38 * drv / std::tanh (0.4 * drv);
        const int was = shape.n; shape = FilterShape (s.ftype, s.slope, cut, res, sr);
        for (int i = 0; i < 4; ++i) { filt[(size_t) i].k = shape.k[(size_t) i]; if (i >= was) filt[(size_t) i].clear(); }
        fbScale = 1 / std::max (1.0, std::pow (10.0, peakDb (s.ftype, res) / 20));
        toneF.k = Coefs::make (Coefs::lowpass, step (sTone, s.tone), 0.7071, 0, sr);
    }
    double read (double pos, int len) const
    {
        double r = w - pos; if (r < 0) r += len;
        const int i = (int) r; const double t = r - i;
        auto at = [&] (int j) { j += i; if (j < 0) j += len; if (j >= len) j -= len; return (double) line[(size_t) j]; };
        const double a = at (-1), b = at (0), c = at (1), d = at (2);
        const double m1 = 0.5 * (c - a), m2 = a - 2.5 * b + 2 * c - 0.5 * d, m3 = 0.5 * (d - a) + 1.5 * (b - c);
        return ((m3 * t + m2) * t + m1) * t + b;
    }
    static double limit (double x) { const double a = std::abs (x); return a < 0.7 ? x : std::copysign (0.7 + 0.29 * std::tanh ((a - 0.7) / 0.29), x); }
};
} // namespace chak
