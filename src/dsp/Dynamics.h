// The Lost Hertz - limiter and gate that sit at the end of the wet chain.
#pragma once

#include "Util.h"

namespace lh
{
/** Stereo-linked peak limiter. No make-up gain: lower thresholds get quieter (use Loss Gain to compensate). */
class Limiter
{
public:
    void prepare (double sr)
    {
        sampleRate = (float) sr;
        attack = 1.0f - std::exp (-1.0f / (0.0004f * sampleRate));
        release = 1.0f - std::exp (-1.0f / (0.120f * sampleRate));
        env = 0.0f;
    }

    void reset() noexcept { env = 0.0f; reduction = 1.0f; }

    void process (float* L, float* R, int numSamples, float thresholdGain) noexcept
    {
        const float thr = std::max (thresholdGain, 1.0e-4f);
        float minGain = 1.0f;

        for (int n = 0; n < numSamples; ++n)
        {
            const float peak = std::max (std::abs (L[n]), std::abs (R[n]));
            env += (peak > env ? attack : release) * (peak - env);
            const float g = env > thr ? thr / env : 1.0f;
            minGain = std::min (minGain, g);

            // the envelope lags the very first samples of a transient: catch those softly
            L[n] = thr * overshoot (L[n] * g / thr);
            R[n] = thr * overshoot (R[n] * g / thr);
        }
        reduction = minGain;
    }

    /** Exactly linear up to 1, then eases into a ceiling of 1.25. */
    static float overshoot (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 1.0f) return x;
        const float y = 1.0f + 0.25f * (1.0f - std::exp (-(a - 1.0f) * 4.0f));
        return x < 0.0f ? -y : y;
    }

    /** Smallest gain applied in the last block (1 = no limiting). */
    float reduction = 1.0f;

private:
    float sampleRate = 44100.0f, attack = 1.0f, release = 0.001f, env = 0.0f;
};

/** Hard, fast gate: anything quieter than the cutoff is silenced. */
class Gate
{
public:
    void prepare (double sr)
    {
        sampleRate = (float) sr;
        envRelease = 1.0f - std::exp (-1.0f / (0.030f * sampleRate));
        openRate = 1.0f / (0.001f * sampleRate);
        closeRate = 1.0f / (0.012f * sampleRate);
        reset();
    }

    void reset() noexcept { env = 0.0f; gain = 1.0f; open = true; }

    /** `amount` 0..1 crossfades the gate in so switching it on never clicks. */
    void process (float* L, float* R, int numSamples, float thresholdGain, float amountStart, float amountEnd) noexcept
    {
        const float step = numSamples > 0 ? (amountEnd - amountStart) / (float) numSamples : 0.0f;
        float amount = amountStart;

        for (int n = 0; n < numSamples; ++n)
        {
            const float peak = std::max (std::abs (L[n]), std::abs (R[n]));
            env = peak > env ? peak : env + envRelease * (peak - env);

            if (open)  { if (env < thresholdGain * 0.7f) open = false; }
            else       { if (env > thresholdGain)        open = true; }

            gain = open ? std::min (1.0f, gain + openRate) : std::max (0.0f, gain - closeRate);
            const float g = 1.0f + amount * (gain - 1.0f);
            L[n] *= g;
            R[n] *= g;
            amount += step;
        }
    }

    bool isOpen() const noexcept { return open; }

private:
    float sampleRate = 44100.0f, envRelease = 0.001f, openRate = 0.01f, closeRate = 0.001f;
    float env = 0.0f, gain = 1.0f;
    bool open = true;
};
} // namespace lh
