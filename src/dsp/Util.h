// The Lost Hertz - DSP utilities.
// Everything under src/dsp is plain C++17 with no plugin-framework dependency.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lh
{
constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float clampf (float v, float lo, float hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerp (float a, float b, float t) noexcept     { return a + (b - a) * t; }
inline float dbToGain (float db) noexcept                  { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept                   { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float smoothstep (float x) noexcept                 { x = clampf (x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }

/** Wraps a phase value into [-pi, pi]. */
inline float wrapPhase (float p) noexcept
{
    p += kPi;
    p -= kTwoPi * std::floor (p * (1.0f / kTwoPi));
    return p - kPi;
}

/** Small, fast, deterministic random generator (xorshift32). */
struct Rng
{
    uint32_t s = 0x9E3779B9u;

    void seed (uint32_t v) noexcept { s = v ? v : 0x9E3779B9u; }

    uint32_t next() noexcept
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }

    /** Uniform in [0, 1). */
    float uni() noexcept { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    /** Uniform in [-1, 1). */
    float bip() noexcept { return uni() * 2.0f - 1.0f; }
};

/** One-pole parameter / envelope smoother. */
struct OnePole
{
    float z = 0.0f, a = 1.0f;

    void setTime (float seconds, float sampleRate) noexcept
    {
        a = seconds <= 0.0f ? 1.0f : 1.0f - std::exp (-1.0f / (seconds * sampleRate));
    }

    void snap (float v) noexcept { z = v; }
    float process (float target) noexcept
    {
        z += a * (target - z);
        if (std::abs (target - z) < 1.0e-6f) z = target;   // arrive, rather than approach for ever
        return z;
    }
};

/** Linear per-block gain ramp that avoids zipper noise without per-sample maths elsewhere. */
struct BlockRamp
{
    float current = 0.0f;
    bool primed = false;

    /** Returns the per-sample increment to reach `target` over `numSamples`; call advance() afterwards. */
    float begin (float target, int numSamples) noexcept
    {
        if (! primed) { current = target; primed = true; }
        return numSamples > 0 ? (target - current) / (float) numSamples : 0.0f;
    }

    void finish (float target) noexcept { current = target; }
};

/** Transposed direct-form II biquad. */
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void reset() noexcept { z1 = z2 = 0.0f; }

    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    /** RBJ peaking EQ. A boost of +g and a cut of -g with the same f/Q are exact inverses. */
    void setPeak (float freq, float q, float gainDb, float sampleRate) noexcept
    {
        const float A  = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = kTwoPi * clampf (freq, 10.0f, sampleRate * 0.45f) / sampleRate;
        const float cs = std::cos (w0), sn = std::sin (w0);
        const float alpha = sn / (2.0f * std::max (q, 0.05f));
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * cs) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha / A) / a0;
    }

    void setLowpass (float freq, float q, float sampleRate) noexcept
    {
        const float w0 = kTwoPi * clampf (freq, 10.0f, sampleRate * 0.45f) / sampleRate;
        const float cs = std::cos (w0), sn = std::sin (w0);
        const float alpha = sn / (2.0f * std::max (q, 0.05f));
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f - cs) * 0.5f) / a0;
        b1 = (1.0f - cs) / a0;
        b2 = b0;
        a1 = (-2.0f * cs) / a0;
        a2 = (1.0f - alpha) / a0;
    }
};

/** Integer-sample circular delay line. */
class DelayLine
{
public:
    void prepare (int maxSamples)
    {
        size = 1;
        while (size < maxSamples + 2) size <<= 1;
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        w = 0;
    }

    void clear() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); }

    void push (float x) noexcept
    {
        buf[(size_t) w] = x;
        w = (w + 1) & mask;
    }

    /** delay = 1 returns the sample pushed most recently. */
    float tap (int delay) const noexcept { return buf[(size_t) ((w - delay) & mask)]; }

    /** Fractional tap with linear interpolation. */
    float tapFrac (float delay) const noexcept
    {
        const int d = (int) delay;
        const float f = delay - (float) d;
        return lerp (tap (d), tap (d + 1), f);
    }

    int capacity() const noexcept { return size - 2; }

private:
    std::vector<float> buf;
    int size = 0, mask = 0, w = 0;
};

/** Cheap, well-behaved saturator used inside feedback paths. */
inline float softClip (float x) noexcept
{
    if (x > 1.5f)  return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - (4.0f / 27.0f) * x * x * x;
}
} // namespace lh
