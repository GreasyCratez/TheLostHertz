// The Lost Hertz - "as digital as could be" reverb.
//
// An 8-line feedback delay network behind four allpass diffusers, deliberately run at
// low internal word length: the tail does not fade to silence, it breaks up into
// quantisation fizz and then sputters out, like an early-90s rack unit.
#pragma once

#include "Util.h"

namespace lh
{
class LoFiReverb
{
public:
    void prepare (double sr)
    {
        sampleRate = (float) sr;
        const float scale = sampleRate / 44100.0f;

        static const int lineLen[kLines] = { 1187, 1447, 1723, 1949, 2281, 2617, 2903, 3299 };
        static const int apLen[2][kAllpass] = { { 142, 379, 107, 277 }, { 151, 397, 113, 293 } };

        for (int i = 0; i < kLines; ++i)
        {
            len[i] = (int) ((float) lineLen[i] * scale);
            line[i].prepare (len[i] + 64);
            lfoPhase[i] = (float) i / (float) kLines;
            damp[i] = 0.0f;
        }

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kAllpass; ++i)
            {
                apN[c][i] = (int) ((float) apLen[c][i] * scale);
                ap[c][i].prepare (apN[c][i] + 4);
            }

        inLp[0].setLowpass (9000.0f, 0.7f, sampleRate);
        inLp[1].setLowpass (9000.0f, 0.7f, sampleRate);
        setDecay (0.5f);
        reset();
    }

    void reset()
    {
        for (auto& l : line) l.clear();
        for (auto& c : ap) for (auto& a : c) a.clear();
        for (auto& d : damp) d = 0.0f;
        inLp[0].reset();
        inLp[1].reset();
    }

    /** 0..1 -> roughly 0.3 s .. 25 s. */
    void setDecay (float amount) noexcept
    {
        const float rt60 = 0.3f * std::pow (25.0f / 0.3f, clampf (amount, 0.0f, 1.0f));
        for (int i = 0; i < kLines; ++i)
            fb[i] = std::pow (10.0f, -3.0f * (float) len[i] / (rt60 * sampleRate));
        dampCoef = lerp (0.42f, 0.22f, clampf (amount, 0.0f, 1.0f));   // longer tails stay a little brighter
    }

    /** Processes in place. `mix` 0..1 is the wet/dry balance, `width` 0..1.2 the stereo width of the wet signal. */
    void process (float* L, float* R, int numSamples, float mixStart, float mixEnd, float width) noexcept
    {
        const float lfoInc = 0.37f / sampleRate;
        const float mixStep = numSamples > 0 ? (mixEnd - mixStart) / (float) numSamples : 0.0f;
        float mix = mixStart;

        for (int n = 0; n < numSamples; ++n)
        {
            const float dryL = L[n], dryR = R[n];

            // band-limit and diffuse the input
            float xl = inLp[0].process (dryL);
            float xr = inLp[1].process (dryR);
            for (int i = 0; i < kAllpass; ++i)
            {
                xl = allpass (ap[0][i], apN[0][i], xl);
                xr = allpass (ap[1][i], apN[1][i], xr);
            }

            // read the lines (four of them slowly modulated to break up ringing)
            float v[kLines];
            float sum = 0.0f;
            for (int i = 0; i < kLines; ++i)
            {
                float out;
                if (i & 1)
                {
                    lfoPhase[i] += lfoInc * (1.0f + 0.13f * (float) i);
                    if (lfoPhase[i] >= 1.0f) lfoPhase[i] -= 1.0f;
                    const float tri = 1.0f - std::abs (2.0f * lfoPhase[i] - 1.0f);
                    out = line[i].tapFrac ((float) len[i] - 6.0f * tri);
                }
                else
                    out = line[i].tap (len[i]);

                damp[i] += dampCoef * (out - damp[i]);
                if (std::abs (damp[i]) < 1.0e-15f) damp[i] = 0.0f;
                v[i] = damp[i] * fb[i];
                sum += v[i];
            }

            // Householder feedback matrix, then write back at 13-bit resolution
            const float h = sum * (2.0f / (float) kLines);
            for (int i = 0; i < kLines; ++i)
            {
                const float in = (i & 1) ? xr : xl;
                const float w = in * 0.5f + v[i] - h;
                line[i].push (std::round (w * kGrit) * (1.0f / kGrit));
            }

            float wl = (v[0] - v[2] + v[4] - v[6]) * 0.6f;
            float wr = (v[1] - v[3] + v[5] - v[7]) * 0.6f;

            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
            wl = mid + side;
            wr = mid - side;

            // the dry side stays near unity until the knob is well past noon
            const float dry = std::cos (mix * mix * kPi * 0.5f);
            const float wet = std::sin (mix * kPi * 0.5f);
            L[n] = dryL * dry + wl * wet;
            R[n] = dryR * dry + wr * wet;
            mix += mixStep;
        }
    }

private:
    static constexpr int kLines = 8;
    static constexpr int kAllpass = 4;
    static constexpr float kGrit = 4096.0f;

    static float allpass (DelayLine& d, int n, float x) noexcept
    {
        const float delayed = d.tap (n);
        const float w = x + 0.6f * delayed;
        d.push (w);
        return delayed - 0.6f * w;
    }

    DelayLine line[kLines];
    DelayLine ap[2][kAllpass];
    Biquad inLp[2];
    int len[kLines] = {};
    int apN[2][kAllpass] = {};
    float fb[kLines] = {};
    float damp[kLines] = {};
    float lfoPhase[kLines] = {};
    float dampCoef = 0.3f;
    float sampleRate = 44100.0f;
};
} // namespace lh
