// The Lost Hertz - real-input FFT (no dependencies).
//
// A length-N real transform done as one length-N/2 complex transform, with contiguous
// per-stage twiddle tables so the inner loops vectorise. Written for small ARM cores:
// this routine is the single biggest cost in the spectral engine.
#pragma once

#include "Util.h"

namespace lh
{
class RealFFT
{
public:
    /** N = 1 << order, order >= 4. Allocates; call off the audio thread. */
    void init (int order)
    {
        N = 1 << order;
        M = N / 2;

        int bits = 0;
        while ((1 << bits) < M) ++bits;

        rev.resize ((size_t) M);
        for (int i = 0; i < M; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b))
                    r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }

        // stage twiddles for butterfly spans of 8 and up, stored back to back
        tr.clear();
        ti.clear();
        for (int len = 8; len <= M; len <<= 1)
        {
            const int half = len / 2;
            for (int j = 0; j < half; ++j)
            {
                const double a = 2.0 * 3.14159265358979323846 * (double) j / (double) len;
                tr.push_back ((float) std::cos (a));
                ti.push_back ((float) -std::sin (a));
            }
        }

        wr.resize ((size_t) M + 1);
        wi.resize ((size_t) M + 1);
        for (int k = 0; k <= M; ++k)
        {
            const double a = 2.0 * 3.14159265358979323846 * (double) k / (double) N;
            wr[(size_t) k] = (float) std::cos (a);
            wi[(size_t) k] = (float) -std::sin (a);
        }

        zr.assign ((size_t) M, 0.0f);
        zi.assign ((size_t) M, 0.0f);
    }

    int size() const noexcept { return N; }

    /** x[N] -> re[N/2+1], im[N/2+1]. Unscaled. */
    void forward (const float* x, float* re, float* im) noexcept
    {
        float* const ar = zr.data();
        float* const ai = zi.data();

        for (int n = 0; n < M; ++n)
        {
            const int j = rev[(size_t) n];
            ar[j] = x[2 * n];
            ai[j] = x[2 * n + 1];
        }

        transform (ar, ai, 1.0f);

        for (int k = 0; k <= M; ++k)
        {
            const int a = k & (M - 1), b = (M - k) & (M - 1);
            const float er = 0.5f * (ar[a] + ar[b]);
            const float ei = 0.5f * (ai[a] - ai[b]);
            const float pr = 0.5f * (ai[a] + ai[b]);    // odd part, already multiplied by -j
            const float pi = -0.5f * (ar[a] - ar[b]);
            const float cr = wr[(size_t) k], ci = wi[(size_t) k];
            re[k] = er + cr * pr - ci * pi;
            im[k] = ei + cr * pi + ci * pr;
        }
    }

    /** re/im [N/2+1] -> x[N]. Exact inverse of forward(). im[0] and im[N/2] are taken as zero. */
    void inverse (const float* re, const float* im, float* x) noexcept
    {
        float* const ar = zr.data();
        float* const ai = zi.data();

        for (int k = 0; k < M; ++k)
        {
            const int m = M - k;
            const float imK = k == 0 ? 0.0f : im[k];
            const float imM = m == M ? 0.0f : im[m];
            const float er = 0.5f * (re[k] + re[m]);
            const float ei = 0.5f * (imK - imM);
            const float dr = 0.5f * (re[k] - re[m]);
            const float di = 0.5f * (imK + imM);
            const float cr = wr[(size_t) k], ci = wi[(size_t) k];
            const float pr = cr * dr + ci * di;      // odd part = conj(w^k) * d
            const float pi = cr * di - ci * dr;
            const int j = rev[(size_t) k];
            ar[j] = er - pi;
            ai[j] = ei + pr;
        }

        transform (ar, ai, -1.0f);

        const float scale = 1.0f / (float) M;
        for (int n = 0; n < M; ++n)
        {
            x[2 * n] = ar[n] * scale;
            x[2 * n + 1] = ai[n] * scale;
        }
    }

private:
    /** In-place complex FFT of length M on bit-reversed input. sign = +1 forward, -1 inverse (unscaled). */
    void transform (float* __restrict ar, float* __restrict ai, float sign) const noexcept
    {
        // span 2
        for (int i = 0; i < M; i += 2)
        {
            const float xr = ar[i + 1], xi = ai[i + 1];
            ar[i + 1] = ar[i] - xr;  ai[i + 1] = ai[i] - xi;
            ar[i] += xr;             ai[i] += xi;
        }

        // span 4: twiddles are 1 and -j (or +j for the inverse)
        if (M >= 4)
        {
            for (int i = 0; i < M; i += 4)
            {
                float xr = ar[i + 2], xi = ai[i + 2];
                ar[i + 2] = ar[i] - xr;  ai[i + 2] = ai[i] - xi;
                ar[i] += xr;             ai[i] += xi;

                xr = sign * ai[i + 3];
                xi = -sign * ar[i + 3];
                ar[i + 3] = ar[i + 1] - xr;  ai[i + 3] = ai[i + 1] - xi;
                ar[i + 1] += xr;             ai[i + 1] += xi;
            }
        }

        const float* stageR = tr.data();
        const float* stageI = ti.data();

        for (int len = 8; len <= M; len <<= 1)
        {
            const int half = len >> 1;

            for (int i = 0; i < M; i += len)
            {
                float* __restrict pr = ar + i;
                float* __restrict pi = ai + i;
                float* __restrict qr = ar + i + half;
                float* __restrict qi = ai + i + half;

                for (int j = 0; j < half; ++j)
                {
                    const float cr = stageR[j], ci = sign * stageI[j];
                    const float vr = qr[j] * cr - qi[j] * ci;
                    const float vi = qr[j] * ci + qi[j] * cr;
                    qr[j] = pr[j] - vr;  qi[j] = pi[j] - vi;
                    pr[j] += vr;         pi[j] += vi;
                }
            }

            stageR += half;
            stageI += half;
        }
    }

    int N = 0, M = 0;
    std::vector<int> rev;
    std::vector<float> tr, ti, wr, wi;
    std::vector<float> zr, zi;
};

//==============================================================================
// Cheap approximations for the places where a few thousandths of error cannot be heard.

/** log2 for positive, finite x. Worst error about 0.01. */
inline float fastLog2 (float x) noexcept
{
    uint32_t bits;
    std::memcpy (&bits, &x, 4);
    const float e = (float) ((int) ((bits >> 23) & 255u) - 127);
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;
    float m;
    std::memcpy (&m, &bits, 4);
    return e + ((-0.33582878f * m + 2.0f) * m - 0.65871759f);
}

/** 2^x for |x| up to about 1. Error below 1e-3. */
inline float fastExp2Small (float x) noexcept
{
    return 1.0f + x * (0.69314718f + x * (0.24022651f + x * (0.05550411f + x * 0.00961813f)));
}

/** 2^x for any x in a sane range (-120..120). */
inline float fastExp2 (float x) noexcept
{
    x = clampf (x, -120.0f, 120.0f);
    const float fl = std::floor (x);
    const int i = (int) fl;
    uint32_t bits = (uint32_t) (i + 127) << 23;
    float p;
    std::memcpy (&p, &bits, 4);
    return p * fastExp2Small (x - fl - 0.5f) * 1.41421356f;
}

/** sin and cos of an angle in [-pi, pi], error about 1e-3. */
inline void fastSinCos (float a, float& s, float& c) noexcept
{
    auto sine = [] (float x) noexcept
    {
        const float y = 1.27323954f * x - 0.40528473f * x * std::abs (x);
        return 0.225f * (y * std::abs (y) - y) + y;
    };
    s = sine (a);
    float b = a + 1.57079633f;
    if (b > kPi) b -= kTwoPi;
    c = sine (b);
}
} // namespace lh
