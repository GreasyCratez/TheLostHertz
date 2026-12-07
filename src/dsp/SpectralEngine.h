// The Lost Hertz - spectral engine.
//
// One STFT pass that runs, in order:  FREEZE -> FILTER -> PACKETS -> LOSS.
// This is an original design: it is not based on any codec or on any other product's
// code. It models the *kinds* of damage heavy data compression does - spectral holes,
// coarse quantisation, smeared transients, dropped and repeated blocks.
//
// Everything works on complex bins directly (no per-bin atan2 / sin / cos): sustained
// material - freezes, repeated packets, smear tails - is kept as a complex value plus a
// unit "rotator" that advances its phase by one hop per frame. That keeps the cost low
// enough for the small ARM cores in standalone MPCs.
#pragma once

#include "Bend.h"
#include "FFT.h"
#include <array>
#include <atomic>

namespace lh
{
struct SpectralParams
{
    float loss      = 0.0f;    // 0..1  depth of the loss + packet effects
    float speed     = 0.5f;    // 0..1  rate of change (slow = smear, fast = garble)
    int   mode      = 1;       // 0 inverse, 1 standard, 2 jitter
    int   packets   = 1;       // 0 repeat, 1 clean, 2 loss
    float filter    = 0.0f;    // 0..1  0 = no filter, 1 = narrowest band
    float freqHz    = 1000.0f; // centre of the band
    int   slope     = 1;       // 0: 6 dB/oct, 1: 24 dB/oct, 2: 96 dB/oct
    bool  invert    = false;   // band-pass -> band-reject
    bool  freeze    = false;
    bool  solid     = false;   // false = slushy (keeps updating), true = held forever
    float freezer   = 1.0f;    // 0 live .. 1 frozen
    int   weighting = 1;       // 0 dark, 1 neutral, 2 bright
    float autoGain  = 0.5f;    // 0..1
    int   stereoMode = 0;      // 0 stereo, 1 joint, 2 mono
    bool  spread    = false;   // packets alternate sides
    BendParams bend;           // the BENT page (nothing of it runs while bend.on is false)
};

class SpectralEngine
{
public:
    static constexpr int kVizBands = 40;
    static constexpr int kMaxBands = 160;

    /** Band levels for the display: linear peak amplitude per band, before and after. */
    std::atomic<float> vizIn[kVizBands], vizOut[kVizBands];
    /** What the packet stage did to the most recent frame. */
    std::atomic<int> packetState { 0 };   // 0 ok, 1 lost, 2 repeated

    SpectralEngine()
    {
        for (int i = 0; i < kVizBands; ++i) { vizIn[i].store (0.0f); vizOut[i].store (0.0f); }
    }

    /** Allocates for the largest frame size. Call off the audio thread. */
    void prepare (double sr)
    {
        sampleRate = (float) sr;
        baseOrder = sr > 120000.0 ? 12 : (sr > 60000.0 ? 11 : 10);
        fft[0].init (baseOrder);
        fft[1].init (baseOrder + 2);

        const size_t maxN = (size_t) 1 << (baseOrder + 2);
        const size_t maxK = maxN / 2 + 1;

        for (int w = 0; w < 2; ++w)
        {
            const int n = 1 << (baseOrder + (w == 0 ? 0 : 2));
            window[w].resize ((size_t) n);
            for (int i = 0; i < n; ++i)
                window[w][(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) n);
        }

        for (auto& s : ch)
        {
            for (auto* v : { &s.inRing, &s.outAcc, &s.time })
                v->assign (maxN, 0.0f);
            for (auto* v : s.binArrays())
                v->assign (maxK, 0.0f);
            s.keep.assign (maxK, 1);
            s.inTail.assign (maxK, 0);
            s.holdLeft.assign (maxK, 0);
        }

        for (auto* v : { &logF, &filt, &strength, &decayTab, &decM2 })
            v->assign (maxK, 0.0f);
        for (auto& d : dist)
            d.assign (maxK, 0.0f);
        bandOf.assign (maxK, 0);
        vizOf.assign (maxK, -1);

        // BENT: 2 s of input history (Wound jumps, Sled), the last output spectrum, bin permutations, a phasor table
        bendHistSize = 1;
        while (bendHistSize < (int) (2.1 * sr) + (int) maxN + 64) bendHistSize <<= 1;
        bendHistMask = bendHistSize - 1;
        for (auto& s : ch)
        {
            s.bhist.assign ((size_t) bendHistSize, 0.0f);
            s.lastR.assign (maxK, 0.0f);
            s.lastI.assign (maxK, 0.0f);
        }
        bendTmpR.assign (maxK, 0.0f);
        bendTmpI.assign (maxK, 0.0f);
        permFlip.assign (maxK, 0);
        permMirr.assign (maxK, 0);
        for (int i = 0; i < kPhasors; ++i)
        {
            phCos[i] = std::cos (kTwoPi * (float) i / (float) kPhasors);
            phSin[i] = std::sin (kTwoPi * (float) i / (float) kPhasors);
        }
        brng.seed (0xB3D0B3D0u);
        bendPos = 0;

        ch[0].rng.seed (0x1234ABCDu);
        ch[1].rng.seed (0x9876FEDCu);
        shared.seed (0x0BADF00Du);
        configure (false);
    }

    /** Switches between the normal and SLOW (4x longer) frame. Allocation-free; clears state. */
    void configure (bool slow)
    {
        slowIdx = slow ? 1 : 0;
        N = 1 << (baseOrder + (slow ? 2 : 0));
        hop = N / 4;
        K = N / 2 + 1;
        hopSec = (float) hop / sampleRate;
        const float binHz = sampleRate / (float) N;
        const float logLo = std::log2 (30.0f), logHi = std::log2 (20000.0f);

        for (int k = 0; k < K; ++k)
        {
            const float f = std::max (binHz * (float) k, binHz * 0.5f);
            logF[(size_t) k] = std::log2 (f);
            const float u = clampf ((logF[(size_t) k] - logLo) / (logHi - logLo), 0.0f, 1.0f);
            dist[0][(size_t) k] = 1.0f - u;                                            // dark: highs go first
            dist[1][(size_t) k] = clampf (std::abs (u - 0.62f) / 0.62f, 0.0f, 1.0f);   // neutral: from the upper mids out
            dist[2][(size_t) k] = u;                                                   // bright: lows go first

            // display band (40 Hz .. 18 kHz, log spaced)
            const float v = (logF[(size_t) k] - std::log2 (40.0f)) / (std::log2 (18000.0f) - std::log2 (40.0f));
            vizOf[(size_t) k] = (v >= 0.0f && v < 1.0f) ? (int) (v * (float) kVizBands) : -1;
        }

        // decision bands: roughly third-octave, never narrower than 3 bins
        numBands = 0;
        int k = 1;
        bandOf[0] = 0;
        while (k < K && numBands < kMaxBands - 1)
        {
            const int width = std::max (3, (int) std::lround ((float) k * 0.26f));
            const int end = std::min (K, k + width);
            for (int i = k; i < end; ++i) bandOf[(size_t) i] = numBands;
            k = end;
            ++numBands;
        }
        for (; k < K; ++k) bandOf[(size_t) k] = numBands - 1;
        numBands = std::max (numBands, 1);

        // BENT "Bins": FLIP bit-reverses the bin order inside each decision band, MIRR swaps highs and lows.
        // DC (bin 0) and Nyquist (bin K-1) stay put in both. Both are permutations (energy is kept).
        for (int i = 0; i < K; ++i) { permFlip[(size_t) i] = i; permMirr[(size_t) i] = i; }
        for (int s = 1; s < K - 1;)
        {
            int e = s + 1;
            while (e < K - 1 && bandOf[(size_t) e] == bandOf[(size_t) s]) ++e;
            const int w = e - s;
            int bits = 0;
            while ((1 << bits) < w) ++bits;
            for (int j = 0; j < w; ++j)
            {
                int r = 0;
                for (int b = 0; b < bits; ++b) if (j & (1 << b)) r |= 1 << (bits - 1 - b);
                if (r < w) permFlip[(size_t) (s + j)] = s + r;
            }
            s = e;
        }
        // MIRR swaps highs and lows inside 0..8 kHz (the voice codec's band), so the swapped lows are not lost
        const int kTop = std::clamp ((int) std::lround (8000.0f / binHz), 2, K - 2);
        for (int k = 1; k <= kTop; ++k) permMirr[(size_t) k] = kTop + 1 - k;

        reset();
    }

    void reset()
    {
        for (auto& s : ch)
        {
            for (auto* v : { &s.inRing, &s.outAcc })
                std::fill (v->begin(), v->end(), 0.0f);
            for (auto* v : s.binArrays())
                std::fill (v->begin(), v->end(), 0.0f);
            std::fill (s.keep.begin(), s.keep.end(), (uint8_t) 1);
            std::fill (s.inTail.begin(), s.inTail.end(), (uint8_t) 0);
            std::fill (s.holdLeft.begin(), s.holdLeft.end(), (uint16_t) 0);
            s.pktLost = s.pktWasLost = false;
            s.jitTau = 0.0f;
        }
        pos = 0;
        hopCount = 0;
        frameCount = 0;
        frzAmt = 0.0f;
        wasFrozen = false;
        frzHasContent = false;
        pktFramesLeft = 0;
        eInS = eOutS = 0.0f;
        lossWasActive = false;
        tabLoss = tabSpeed = -1.0f;
        tabWeighting = -1;
        filtAmount = -1.0f;
        bendReset();
    }

    /** Clears the BENT page's state (not its input history, which refills by itself). Allocation-free. */
    void bendReset() noexcept
    {
        for (auto& s : ch)
        {
            std::fill (s.lastR.begin(), s.lastR.end(), 0.0f);
            std::fill (s.lastI.begin(), s.lastI.end(), 0.0f);
        }
        headerLeft = headerAct = 0;
        woundLeft = woundAct = 0;
        woundJump = 0;
        sledPos = sledVel = 0.0f;
        sledStepLeft = smearLeft = 0;
        bendDelay = 0;
    }

    int latency() const noexcept { return N; }
    int frameSize() const noexcept { return N; }
    bool isSlow() const noexcept { return slowIdx == 1; }

    void process (float* L, float* R, int numSamples, const SpectralParams& p) noexcept
    {
        const bool mono = p.stereoMode == 2;
        const int mask = N - 1;
        auto& a = ch[0];
        auto& b = ch[1];

        for (int i = 0; i < numSamples; ++i)
        {
            float l = L[i], r = R[i];
            if (mono) l = r = 0.5f * (l + r);

            const float ol = a.outAcc[(size_t) pos];
            const float orr = b.outAcc[(size_t) pos];
            a.outAcc[(size_t) pos] = 0.0f;
            b.outAcc[(size_t) pos] = 0.0f;
            a.inRing[(size_t) pos] = l;
            b.inRing[(size_t) pos] = r;
            pos = (pos + 1) & mask;
            a.bhist[(size_t) bendPos] = l;   // BENT history: written always, read only while BEND is up
            b.bhist[(size_t) bendPos] = r;
            bendPos = (bendPos + 1) & bendHistMask;

            L[i] = ol;
            R[i] = mono ? ol : orr;

            if (++hopCount >= hop)
            {
                hopCount = 0;
                processFrame (p, mono ? 1 : 2);
            }
        }
    }

private:
    struct Chan
    {
        std::vector<float> inRing, outAcc, time;
        std::vector<float> xr, xi;          // this frame's input spectrum
        std::vector<float> pr, pi;          // the previous frame's input spectrum
        std::vector<float> yr, yi;          // the spectrum being worked on
        std::vector<float> m2;              // |y|^2 going into the loss stage
        std::vector<float> fzr, fzi, frr, fri, fzMag;   // freeze: unit phasor, rotator, magnitude
        std::vector<float> hr, hi, hrr, hri;            // repeated packet: value, rotator
        std::vector<float> tr, ti, trr, tri, tm2;       // smear tail: value, rotator, |value|^2
        std::vector<float> jr, ji;                      // jitter: phase-error rotator
        std::vector<uint8_t> keep, inTail;
        std::vector<uint16_t> holdLeft;
        std::vector<float> bhist, lastR, lastI;          // BENT: input history, last output spectrum
        Rng rng;
        float jitTau = 0.0f;
        bool pktLost = false, pktWasLost = false;

        // every per-bin float array, for bulk allocate / clear (a fixed array: reset() must not allocate)
        std::array<std::vector<float>*, 23> binArrays() noexcept
        {
            return { { &xr, &xi, &pr, &pi, &yr, &yi, &m2, &fzr, &fzi, &frr, &fri, &fzMag,
                       &hr, &hi, &hrr, &hri, &tr, &ti, &trr, &tri, &tm2, &jr, &ji } };
        }
    };

    /** Unit complex number holding the phase a bin advanced between the previous frame and this one. */
    static inline void rotator (float xr, float xi, float pr, float pi, int k, float& rr, float& ri) noexcept
    {
        const float a = xr * pr + xi * pi;      // x * conj(p)
        const float b = xi * pr - xr * pi;
        const float n2 = a * a + b * b;
        if (n2 > 1.0e-30f)
        {
            const float inv = 1.0f / std::sqrt (n2);
            rr = a * inv;
            ri = b * inv;
        }
        else
        {
            // nothing to measure: assume a steady tone at the bin centre (hop is N/4, so k quarter turns)
            static const float nr[4] = { 1.0f, 0.0f, -1.0f, 0.0f }, ni[4] = { 0.0f, 1.0f, 0.0f, -1.0f };
            rr = nr[k & 3];
            ri = ni[k & 3];
        }
    }

    //==============================================================================
    void processFrame (const SpectralParams& p, int numCh) noexcept
    {
        RealFFT& f = fft[slowIdx];
        const float* win = window[slowIdx].data();
        const int mask = N - 1;
        ++frameCount;

        float vIn[kVizBands] = {}, vOut[kVizBands] = {};

        if (p.bend.on) bendBeginFrame (p.bend);

        // ---- analysis ---------------------------------------------------------
        for (int c = 0; c < numCh; ++c)
        {
            auto& s = ch[c];
            float* t = s.time.data();
            if (p.bend.on && bendDelay > 0)
            {
                // BENT (Wound, Sled): this frame is read from further back in the history
                const int base = bendPos - N - bendDelay;
                for (int i = 0; i < N; ++i)
                    t[i] = s.bhist[(size_t) ((base + i) & bendHistMask)] * win[i];
            }
            else
                for (int i = 0; i < N; ++i)
                    t[i] = s.inRing[(size_t) ((pos + i) & mask)] * win[i];

            f.forward (t, s.xr.data(), s.xi.data());

            for (int k = 0; k < K; ++k)
            {
                const size_t i = (size_t) k;
                s.yr[i] = s.xr[i];
                s.yi[i] = s.xi[i];
                const int vb = vizOf[i];
                if (vb >= 0) vIn[vb] = std::max (vIn[vb], s.xr[i] * s.xr[i] + s.xi[i] * s.xi[i]);
            }
        }

        // ---- freeze -----------------------------------------------------------
        const float frzTarget = p.freeze ? clampf (p.freezer, 0.0f, 1.0f) : 0.0f;

        // Capture on the way in. If there was nothing to capture (freeze engaged in silence, or
        // restored from a saved session) keep capturing until some sound arrives.
        if (p.freeze && (! wasFrozen || ! frzHasContent))
        {
            float energy = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                for (int k = 0; k < K; ++k)
                {
                    const size_t i = (size_t) k;
                    const float m2 = s.xr[i] * s.xr[i] + s.xi[i] * s.xi[i];
                    const float m = std::sqrt (m2);
                    energy += m2;
                    s.fzMag[i] = m;
                    if (m > 1.0e-15f) { s.fzr[i] = s.xr[i] / m; s.fzi[i] = s.xi[i] / m; }
                    else              { s.fzr[i] = 1.0f; s.fzi[i] = 0.0f; }
                    rotator (s.xr[i], s.xi[i], s.pr[i], s.pi[i], k, s.frr[i], s.fri[i]);
                }
            }
            const float floorMag = 1.0e-4f * (float) N * 0.25f;   // about -80 dBFS
            frzHasContent = energy > floorMag * floorMag;
        }
        wasFrozen = p.freeze;
        frzAmt += 0.4f * (frzTarget - frzAmt);

        if (p.freeze || frzAmt > 0.001f)
        {
            const bool slushy = p.freeze && ! p.solid;
            const float tau = 3.0f * std::pow (0.02f, clampf (p.speed, 0.0f, 1.0f));   // 3 s .. 60 ms
            float follow = slushy ? 1.0f - std::exp (-hopSec / tau) : 0.0f;

            if (slushy)
            {
                // Slushy refills from whatever is being played; when the playing stops it holds
                // what it has instead of fading away with the input.
                float eLive = 0.0f, eFrozen = 0.0f;
                for (int c = 0; c < numCh; ++c)
                    for (int k = 0; k < K; ++k)
                    {
                        const size_t i = (size_t) k;
                        eLive += ch[c].xr[i] * ch[c].xr[i] + ch[c].xi[i] * ch[c].xi[i];
                        eFrozen += ch[c].fzMag[i] * ch[c].fzMag[i];
                    }
                follow *= clampf (eLive / (0.05f * eFrozen + 1.0e-12f), 0.0f, 1.0f);
            }

            const float diffuse = slushy ? 0.06f : 0.012f;
            const float b = frzAmt;
            const bool renormalise = (frameCount & 31) == 0;

            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                for (int k = 0; k < K; ++k)
                {
                    const size_t i = (size_t) k;

                    if (follow > 0.0f)
                    {
                        const float m = std::sqrt (s.xr[i] * s.xr[i] + s.xi[i] * s.xi[i]);
                        s.fzMag[i] += follow * (m - s.fzMag[i]);
                        if (m > s.fzMag[i] * 0.7f)
                            rotator (s.xr[i], s.xi[i], s.pr[i], s.pi[i], k, s.frr[i], s.fri[i]);
                    }

                    // advance one hop, with a touch of random drift so it never sounds static
                    const float th = diffuse * s.rng.bip();
                    const float dr = 1.0f - 0.5f * th * th, di = th;
                    const float ur = s.fzr[i] * s.frr[i] - s.fzi[i] * s.fri[i];
                    const float ui = s.fzr[i] * s.fri[i] + s.fzi[i] * s.frr[i];
                    float nr = ur * dr - ui * di;
                    float ni = ur * di + ui * dr;

                    if (renormalise)
                    {
                        const float n2 = nr * nr + ni * ni;
                        if (n2 > 1.0e-20f) { const float inv = 1.0f / std::sqrt (n2); nr *= inv; ni *= inv; }
                        else               { nr = 1.0f; ni = 0.0f; }
                    }
                    s.fzr[i] = nr;
                    s.fzi[i] = ni;

                    s.yr[i] += b * (s.fzMag[i] * nr - s.yr[i]);
                    s.yi[i] += b * (s.fzMag[i] * ni - s.yi[i]);
                }
            }
        }

        // ---- filter -----------------------------------------------------------
        updateFilter (p);
        if (filterActive)
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                for (int k = 0; k < K; ++k)
                {
                    s.yr[(size_t) k] *= filt[(size_t) k];
                    s.yi[(size_t) k] *= filt[(size_t) k];
                }
            }

        // ---- packets ----------------------------------------------------------
        const float speed = clampf (p.speed, 0.0f, 1.0f);
        const float hopMs = hopSec * 1000.0f;
        int pktReport = 0;

        if (p.packets != 1 && p.loss > 0.002f)
        {
            if (--pktFramesLeft <= 0)
            {
                const float lenMs = 12.0f * std::pow (500.0f / 12.0f, 1.0f - speed);
                pktFramesLeft = std::max (1, (int) (lenMs / hopMs * (0.6f + 0.8f * shared.uni()) + 0.5f));
                const float pLost = std::min (0.92f, std::pow (p.loss, 1.3f) * 0.9f);
                const bool lost = shared.uni() < pLost;

                if (! lost)             { ch[0].pktLost = ch[1].pktLost = false; }
                else if (p.spread)      { const bool left = shared.uni() < 0.5f; ch[0].pktLost = left; ch[1].pktLost = ! left; }
                else                    { ch[0].pktLost = ch[1].pktLost = true; }
            }
        }
        else
        {
            ch[0].pktLost = ch[1].pktLost = false;
            pktFramesLeft = 0;
        }

        for (int c = 0; c < numCh; ++c)
        {
            auto& s = ch[c];
            if (s.pktLost)
            {
                if (p.packets == 2)
                {
                    std::fill_n (s.yr.begin(), K, 0.0f);
                    std::fill_n (s.yi.begin(), K, 0.0f);
                    pktReport = 1;
                }
                else
                {
                    if (! s.pktWasLost)
                    {
                        // the packet is gone: hold on to this instant and keep it turning
                        for (int k = 0; k < K; ++k)
                        {
                            const size_t i = (size_t) k;
                            s.hr[i] = s.yr[i];
                            s.hi[i] = s.yi[i];
                            rotator (s.xr[i], s.xi[i], s.pr[i], s.pi[i], k, s.hrr[i], s.hri[i]);
                        }
                    }
                    else
                    {
                        for (int k = 0; k < K; ++k)
                        {
                            const size_t i = (size_t) k;
                            const float nr = s.hr[i] * s.hrr[i] - s.hi[i] * s.hri[i];
                            const float ni = s.hr[i] * s.hri[i] + s.hi[i] * s.hrr[i];
                            s.hr[i] = nr;
                            s.hi[i] = ni;
                            s.yr[i] = nr;
                            s.yi[i] = ni;
                        }
                    }
                    pktReport = 2;
                }
            }
            s.pktWasLost = s.pktLost;
        }
        packetState.store (pktReport, std::memory_order_relaxed);

        // ---- loss -------------------------------------------------------------
        const float L = clampf (p.loss, 0.0f, 1.0f);

        if (L > 0.002f)
        {
            lossWasActive = true;
            updateLossTables (L, std::clamp (p.weighting, 0, 2), speed);

            const float holdMs = 8.0f * std::pow (600.0f / 8.0f, 1.0f - speed);
            const float holdFrames = std::max (0.0f, holdMs / hopMs - 1.0f);
            const bool joint = (p.stereoMode != 0) || numCh == 1;
            const int numDec = joint ? 1 : numCh;
            const int mode = p.mode;

            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                for (int k = 0; k < K; ++k)
                    s.m2[(size_t) k] = s.yr[(size_t) k] * s.yr[(size_t) k] + s.yi[(size_t) k] * s.yi[(size_t) k];
            }

            // decide which bins survive (decisions are held per bin for a random time)
            for (int dc = 0; dc < numDec; ++dc)
            {
                auto& s = ch[dc];
                const float* dm = s.m2.data();
                if (joint && numCh == 2)
                {
                    for (int k = 0; k < K; ++k) decM2[(size_t) k] = ch[0].m2[(size_t) k] + ch[1].m2[(size_t) k];
                    dm = decM2.data();
                }

                float bandPeak[kMaxBands];
                std::fill_n (bandPeak, numBands, 0.0f);
                for (int k = 1; k < K; ++k)
                {
                    const int bnd = bandOf[(size_t) k];
                    bandPeak[bnd] = std::max (bandPeak[bnd], dm[k]);
                }
                float globalPeak = 0.0f;
                for (int bnd = 0; bnd < numBands; ++bnd) globalPeak = std::max (globalPeak, bandPeak[bnd]);

                for (int k = 0; k < K; ++k)
                {
                    const size_t i = (size_t) k;
                    if (s.holdLeft[i] > 0) { --s.holdLeft[i]; continue; }

                    const float st = strength[i];
                    if (st <= 0.0f)
                    {
                        s.keep[i] = 1;
                        s.jr[i] = 1.0f;
                        s.ji[i] = 0.0f;
                    }
                    else
                    {
                        // all comparisons are on squared magnitudes
                        const float bp = bandPeak[bandOf[i]];
                        const float f1 = st * std::sqrt (st) * (0.5f + 0.45f * s.rng.uni());
                        const float f2 = 0.25f * st * st;
                        const bool bandDead = bp < globalPeak * f2 * f2;
                        s.keep[i] = (! bandDead && dm[k] >= bp * f1 * f1) ? 1 : 0;

                        if (mode == 2)
                            fastSinCos (s.rng.bip() * kPi * st, s.ji[i], s.jr[i]);
                    }
                    s.holdLeft[i] = (uint16_t) std::min (65535.0f, s.rng.uni() * 2.0f * holdFrames + 0.5f);
                }
            }

            float eIn = 0.0f, eOut = 0.0f;
            const float level2 = kSmearLevel * kSmearLevel;

            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                const auto& dec = ch[joint ? 0 : c];

                // clock jitter: each frame lands slightly early or late (a linear phase tilt)
                float wr = 1.0f, wi = 0.0f, rr = 1.0f, ri = 0.0f;
                bool shifting = false;
                if (mode == 2)
                {
                    const float maxTau = L * L * 0.10f * (float) N;
                    s.jitTau = lerp (s.jitTau, s.rng.bip() * maxTau, 0.15f + 0.85f * speed);
                    const float tilt = clampf (kTwoPi * s.jitTau / (float) N, -kPi, kPi);
                    shifting = std::abs (tilt) > 1.0e-6f;
                    float sn, cs;
                    fastSinCos (-tilt, sn, cs);
                    wr = cs;
                    wi = sn;
                }

                for (int k = 0; k < K; ++k)
                {
                    const size_t i = (size_t) k;
                    const float st = strength[i];
                    const float m2 = s.m2[i];
                    eIn += m2;

                    float outR = s.yr[i], outI = s.yi[i];

                    if (mode == 1)
                    {
                        if (! dec.keep[i])
                        {
                            outR = outI = 0.0f;
                        }
                        else if (st >= 0.05f && m2 > 1.0e-18f)
                        {
                            // coarse log-domain quantiser: the stronger the loss, the bigger the steps (up to 9 dB)
                            const float step = st * (9.0f / 6.0206f);
                            const float l = 0.5f * fastLog2 (m2);
                            const float g = fastExp2Small (std::round (l / step) * step - l);
                            outR *= g;
                            outI *= g;
                        }
                    }
                    else if (mode == 0)
                    {
                        if (dec.keep[i]) outR = outI = 0.0f;
                    }
                    else
                    {
                        if (st > 0.0f)
                        {
                            const float nr = outR * dec.jr[i] - outI * dec.ji[i];
                            outI = outR * dec.ji[i] + outI * dec.jr[i];
                            outR = nr;
                        }
                        if (shifting)
                        {
                            const float nr = outR * rr - outI * ri;
                            outI = outR * ri + outI * rr;
                            outR = nr;
                            const float tr2 = rr * wr - ri * wi;
                            ri = rr * wi + ri * wr;
                            rr = tr2;
                        }
                    }

                    const float t2 = outR * outR + outI * outI;
                    const float decay = decayTab[i];

                    if (decay > 0.0f && t2 < s.tm2[i] * decay * decay * level2)
                    {
                        // the bin has dropped out: let it ring on and fade (spectral smear)
                        if (! s.inTail[i])
                        {
                            rotator (s.xr[i], s.xi[i], s.pr[i], s.pi[i], k, s.trr[i], s.tri[i]);
                            s.inTail[i] = 1;
                        }
                        const float nr = (s.tr[i] * s.trr[i] - s.ti[i] * s.tri[i]) * decay;
                        const float ni = (s.tr[i] * s.tri[i] + s.ti[i] * s.trr[i]) * decay;
                        s.tr[i] = nr;
                        s.ti[i] = ni;
                        s.tm2[i] *= decay * decay;
                        outR = nr * kSmearLevel;
                        outI = ni * kSmearLevel;
                        eOut += s.tm2[i] * level2;
                    }
                    else
                    {
                        s.tr[i] = outR;
                        s.ti[i] = outI;
                        s.tm2[i] = t2;
                        s.inTail[i] = 0;
                        eOut += t2;
                    }

                    s.yr[i] = outR;
                    s.yi[i] = outI;
                }
            }

            // auto gain: make up for the energy that was thrown away
            eInS += 0.12f * (eIn - eInS);
            eOutS += 0.12f * (eOut - eOutS);
            if (p.autoGain > 0.001f && eInS > 1.0e-12f)
            {
                const float g = std::sqrt (eInS / std::max (eOutS, eInS / 256.0f));   // capped at +24 dB
                const float applied = std::pow (std::max (g, 0.25f), clampf (p.autoGain, 0.0f, 1.0f));
                if (std::abs (applied - 1.0f) > 1.0e-4f)
                    for (int c = 0; c < numCh; ++c)
                        for (int k = 0; k < K; ++k)
                        {
                            ch[c].yr[(size_t) k] *= applied;
                            ch[c].yi[(size_t) k] *= applied;
                        }
            }
        }
        else if (lossWasActive)
        {
            lossWasActive = false;
            for (int c = 0; c < numCh; ++c)
            {
                std::fill_n (ch[c].tm2.begin(), K, 0.0f);
                std::fill_n (ch[c].inTail.begin(), K, (uint8_t) 0);
                std::fill_n (ch[c].holdLeft.begin(), K, (uint16_t) 0);
            }
            eInS = eOutS = 0.0f;
        }

        if (p.bend.on) bendSpectrum (p.bend, numCh);

        // ---- synthesis --------------------------------------------------------
        const float norm = 1.0f / 1.5f;   // Hann^2 at 75 % overlap sums to 1.5

        for (int c = 0; c < numCh; ++c)
        {
            auto& s = ch[c];

            for (int k = 0; k < K; ++k)
            {
                const int vb = vizOf[(size_t) k];
                if (vb >= 0) vOut[vb] = std::max (vOut[vb], s.yr[(size_t) k] * s.yr[(size_t) k] + s.yi[(size_t) k] * s.yi[(size_t) k]);
            }

            float* t = s.time.data();
            f.inverse (s.yr.data(), s.yi.data(), t);

            for (int i = 0; i < N; ++i)
                s.outAcc[(size_t) ((pos + i) & mask)] += t[i] * win[i] * norm;

            // this frame's input becomes "the previous frame" (pointer swap, no copying)
            std::swap (s.xr, s.pr);
            std::swap (s.xi, s.pi);
        }

        const float vizNorm = 4.0f / (float) N;
        for (int i = 0; i < kVizBands; ++i)
        {
            vizIn[i].store (std::sqrt (vIn[i]) * vizNorm, std::memory_order_relaxed);
            vizOut[i].store (std::sqrt (vOut[i]) * vizNorm, std::memory_order_relaxed);
        }
    }

    //==============================================================================
    // BENT
    //==============================================================================
    static constexpr int kPhasors = 1024;

    /** Once per frame, before the analysis: Header Hit / Wound decisions and where the read point sits. */
    void bendBeginFrame (const BendParams& b) noexcept
    {
        const int maxDelay = std::max (0, bendHistSize - N - 64);

        // HEADER HIT: a corrupt header mutes the frame or repeats the previous one (1-4 frames)
        if (headerLeft > 0) --headerLeft;
        if (headerLeft <= 0)
        {
            headerAct = 0;
            if (b.header > 0.0f && brng.uni() < clampf (b.header, 0.0f, 1.0f) * 0.15f)
            {
                headerAct = brng.uni() < 0.5f ? 1 : 2;
                headerLeft = 1 + (int) (brng.next() % 4u);
            }
        }

        // WOUND: error bursts (a Markov state that, once entered, holds 2-20 frames)
        if (woundLeft > 0)
        {
            if (--woundLeft == 0) woundJump = 0;   // the burst is over: back to "now"
        }
        else if (b.wound > 0.0f && brng.uni() < clampf (b.wound, 0.0f, 1.0f) * 0.03f)
        {
            woundLeft = 2 + (int) (brng.next() % 19u);
        }
        woundAct = 0;
        if (woundLeft > 0)
        {
            const float u = brng.uni();
            if (u < 0.35f)      woundAct = 1;   // mute
            else if (u < 0.65f) woundAct = 2;   // repeat
            else if (u < 0.80f)                 // jump back to a random point in the last 2 s
                woundJump = hop + (int) (brng.uni() * (float) std::max (1, std::min (maxDelay, (int) (2.0f * sampleRate)) - hop));
        }
        if (b.wound <= 0.0f) { woundLeft = 0; woundJump = 0; woundAct = 0; }

        // SLED: the read point is pushed around behind "now" in uneven shoves (+-0.5 s per second at full)
        const float x = clampf (b.sled, 0.0f, 1.0f);
        if (x > 0.0f)
        {
            if (--sledStepLeft <= 0)
            {
                sledStepLeft = 2 + (int) (brng.next() % 9u);
                sledVel = clampf (sledVel + brng.bip() * 0.4f * x, -0.5f * x, 0.5f * x);
                smearLeft = 1 + (int) (brng.next() % 3u);
            }
            sledPos += sledVel * hopSec;
            const float maxPos = std::min (2.0f, (float) maxDelay / sampleRate);
            if (sledPos < 0.0f)   { sledPos = 0.0f;   sledVel = std::abs (sledVel); }
            if (sledPos > maxPos) { sledPos = maxPos; sledVel = -std::abs (sledVel); }
        }
        else
        {
            sledPos *= 0.85f;   // let go: the sled springs back to "now"
            if (sledPos * sampleRate < 1.0f) sledPos = 0.0f;
            sledVel = 0.0f;
            smearLeft = 0;
        }

        bendDelay = std::min (maxDelay, woundJump + (int) (sledPos * sampleRate));
    }

    /** Once per frame, on the finished spectrum, just before synthesis. */
    void bendSpectrum (const BendParams& b, int numCh) noexcept
    {
        // BINS: rewire the spectrum (a permutation, so the energy stays the same)
        if (b.bins == 1 || b.bins == 2)
        {
            const int* perm = (b.bins == 1 ? permFlip : permMirr).data();
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                std::copy_n (s.yr.begin(), K, bendTmpR.begin());
                std::copy_n (s.yi.begin(), K, bendTmpI.begin());
                for (int k = 0; k < K; ++k)
                {
                    s.yr[(size_t) k] = bendTmpR[(size_t) perm[k]];
                    s.yi[(size_t) k] = bendTmpI[(size_t) perm[k]];
                }
            }
        }

        // BIT FLIP: 16-bit fixed point relative to the frame's peak; one random bit below the sign bit flips
        if (b.flip > 0.0f)
        {
            const float x = clampf (b.flip, 0.0f, 1.0f);
            const float pFlip = x * x * 0.02f;
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
                for (int k = 0; k < K; ++k)
                    peak = std::max (peak, std::max (std::abs (ch[c].yr[(size_t) k]), std::abs (ch[c].yi[(size_t) k])));
            if (peak > 1.0e-9f)
            {
                const float toQ = 32767.0f / peak, fromQ = peak / 32767.0f;
                for (int c = 0; c < numCh; ++c)
                {
                    auto& s = ch[c];
                    for (int k = 1; k < K; ++k)
                    {
                        if (brng.uni() >= pFlip) continue;
                        const uint32_t r = brng.next();
                        float& v = (r & 1u) ? s.yi[(size_t) k] : s.yr[(size_t) k];
                        int q = (int) std::lround (v * toQ);
                        q ^= 1 << (int) ((r >> 1) % 15u);
                        q = std::clamp (q, -32767, 32767);
                        v = (float) q * fromQ;
                    }
                }
            }
        }

        // PRE-ECHO: scatter the phases, so each frame's energy (and its damage) spreads over the whole window
        if (b.preEcho > 0.0f)
        {
            const float x = clampf (b.preEcho, 0.0f, 1.0f);
            const float spread = x * std::sqrt (x) * 0.5f * (float) kPhasors;   // up to +-half a turn
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                for (int k = 1; k < K - 1; ++k)
                {
                    const int idx = (int) (brng.bip() * spread) & (kPhasors - 1);
                    const float cr = phCos[idx], ci = phSin[idx];
                    const float yr = s.yr[(size_t) k], yi = s.yi[(size_t) k];
                    s.yr[(size_t) k] = yr * cr - yi * ci;
                    s.yi[(size_t) k] = yr * ci + yi * cr;
                }
            }
        }

        // HEADER HIT and WOUND: mute the frame, or play the previous one again
        const int act = headerAct != 0 ? headerAct : woundAct;
        if (act == 1)
        {
            for (int c = 0; c < numCh; ++c)
            {
                std::fill_n (ch[c].yr.begin(), K, 0.0f);
                std::fill_n (ch[c].yi.begin(), K, 0.0f);
            }
        }
        else if (act == 2)
        {
            for (int c = 0; c < numCh; ++c)
            {
                std::copy_n (ch[c].lastR.begin(), K, ch[c].yr.begin());
                std::copy_n (ch[c].lastI.begin(), K, ch[c].yi.begin());
            }
        }

        // SLED: a short smear after every shove, and hiss above ~4 kHz that follows the signal while it moves
        if (b.sled > 0.0f && bendDelay > 0 && act == 0)
        {
            const float x = clampf (b.sled, 0.0f, 1.0f);
            const bool smear = smearLeft > 0;
            if (smear) --smearLeft;
            const int k0 = K / 5;
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = ch[c];
                float e = 0.0f;
                for (int k = 0; k < K; ++k) e += s.yr[(size_t) k] * s.yr[(size_t) k] + s.yi[(size_t) k] * s.yi[(size_t) k];
                const float hiss = 0.3f * x * std::sqrt (e / (float) K) * (0.4f + 1.2f * std::abs (sledVel));
                for (int k = 0; k < K; ++k)
                {
                    const size_t i = (size_t) k;
                    if (smear)
                    {
                        s.yr[i] = 0.5f * (s.yr[i] + s.lastR[i]);
                        s.yi[i] = 0.5f * (s.yi[i] + s.lastI[i]);
                    }
                    if (k >= k0 && k < K - 1)
                    {
                        s.yr[i] += hiss * brng.bip();
                        s.yi[i] += hiss * brng.bip();
                    }
                }
            }
        }

        for (int c = 0; c < numCh; ++c)
        {
            std::copy_n (ch[c].yr.begin(), K, ch[c].lastR.begin());
            std::copy_n (ch[c].yi.begin(), K, ch[c].lastI.begin());
        }
    }

    std::vector<float> bendTmpR, bendTmpI;
    std::vector<int> permFlip, permMirr;
    float phCos[kPhasors] = {}, phSin[kPhasors] = {};
    Rng brng;
    int bendHistSize = 1, bendHistMask = 0, bendPos = 0, bendDelay = 0;
    int headerLeft = 0, headerAct = 0, woundLeft = 0, woundAct = 0, woundJump = 0;
    int sledStepLeft = 0, smearLeft = 0;
    float sledPos = 0.0f, sledVel = 0.0f;

    static constexpr float kSmearLevel = 0.7f;   // smeared tails sit a little under the live signal

    /** Per-bin loss strength and smear decay. Only recomputed when a control actually moves. */
    void updateLossTables (float L, int weighting, float speed) noexcept
    {
        if (L == tabLoss && weighting == tabWeighting && speed == tabSpeed)
            return;
        tabLoss = L; tabWeighting = weighting; tabSpeed = speed;

        // LOSS does two things at once: the affected strip of the spectrum widens, and the
        // damage inside it deepens.
        const auto& d = dist[(size_t) weighting];
        const float depth = 0.3f + 0.7f * L;

        // slow speeds smear: a bin that drops out rings on and fades instead of vanishing.
        // The smear time scales with how hard each bin is being hit, so untouched bins stay clean.
        const float smearTau = speed < 0.75f ? 0.6f * (1.0f - speed / 0.75f) * (1.0f - speed / 0.75f) : 0.0f;
        const float logDecay2 = smearTau > 0.0f ? (-hopSec / smearTau) * 1.44269504f : 0.0f;   // in log2 units

        for (int k = 0; k < K; ++k)
        {
            const float st = depth * smoothstep ((L * 1.35f - d[(size_t) k]) / 0.35f);
            strength[(size_t) k] = st;
            decayTab[(size_t) k] = (logDecay2 < 0.0f && st > 0.03f) ? fastExp2 (logDecay2 / st) : 0.0f;
        }
    }

    void updateFilter (const SpectralParams& p) noexcept
    {
        if (p.filter <= 0.0005f) { filterActive = false; filtAmount = -1.0f; return; }
        filterActive = true;

        if (p.filter == filtAmount && p.freqHz == filtFreq && p.slope == filtSlope && p.invert == filtInvert)
            return;
        filtAmount = p.filter; filtFreq = p.freqHz; filtSlope = p.slope; filtInvert = p.invert;

        static const float orders[3] = { 1.0f, 4.0f, 16.0f };
        static const float peaks[3]  = { 0.0f, 0.4f, 1.3f };
        const int sl = std::clamp (p.slope, 0, 2);
        const float n2 = 2.0f * orders[sl];
        const float pk = peaks[sl];

        const float widthOct = 0.25f * std::pow (80.0f, 1.0f - clampf (p.filter, 0.0f, 1.0f));   // 20 oct .. 1/4 oct
        const float lc = std::log2 (clampf (p.freqHz, 20.0f, 20000.0f));
        const float lLo = lc - 0.5f * widthOct;
        const float lHi = lc + 0.5f * widthOct;
        const float centre = 1.0f + fastExp2 (clampf (-n2 * 0.5f * widthOct, -60.0f, 60.0f));   // makeup so the centre stays at unity

        for (int k = 0; k < K; ++k)
        {
            const float lf = logF[(size_t) k];
            const float xl = clampf (n2 * (lLo - lf), -60.0f, 60.0f);
            const float xh = clampf (n2 * (lf - lHi), -60.0f, 60.0f);
            const float base = std::min (1.0f, centre / std::sqrt ((1.0f + fastExp2 (xl)) * (1.0f + fastExp2 (xh))));

            float emph = 1.0f;
            if (pk > 0.0f)
            {
                // resonant emphasis at the two edges (a pair of narrow bumps)
                const float dl = (lf - lLo) * 10.0f, dh = (lf - lHi) * 10.0f;
                if (std::abs (dl) < 4.0f) emph += pk * fastExp2 (-0.72134752f * dl * dl);
                if (std::abs (dh) < 4.0f) emph += pk * fastExp2 (-0.72134752f * dh * dh);
            }

            filt[(size_t) k] = (p.invert ? 1.0f - base : base) * emph;
        }
    }

    //==============================================================================
    RealFFT fft[2];
    std::vector<float> window[2];
    Chan ch[2];
    Rng shared;

    std::vector<float> logF, filt, strength, decayTab, decM2;
    std::vector<float> dist[3];
    std::vector<int> bandOf, vizOf;

    float sampleRate = 44100.0f, hopSec = 0.0f;
    int baseOrder = 10, slowIdx = 0;
    int N = 1024, hop = 256, K = 513, numBands = 1;
    int pos = 0, hopCount = 0;
    uint32_t frameCount = 0;

    float frzAmt = 0.0f;
    bool wasFrozen = false, frzHasContent = false;
    bool filterActive = false, lossWasActive = false;
    int pktFramesLeft = 0;
    float eInS = 0.0f, eOutS = 0.0f;

    float tabLoss = -1.0f, tabSpeed = -1.0f;
    int tabWeighting = -1;
    float filtAmount = -1.0f, filtFreq = 0.0f;
    int filtSlope = -1;
    bool filtInvert = false;
};
} // namespace lh
