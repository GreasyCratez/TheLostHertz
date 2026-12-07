// The Lost Hertz - complete signal chain, free of any plugin framework.
//
//   IN -> [verb PRE] -> FREEZE -> FILTER -> PACKETS -> LOSS -> CODEC (+REGEN)
//      -> loss gain -> LIMITER -> GATE -> [verb POST] -> mix with latency-matched dry -> OUT
//
#pragma once

#include "CodecStage.h"
#include "Dynamics.h"
#include "Reverb.h"
#include "SpectralEngine.h"

namespace lh
{
struct EngineParams
{
    // ---- pedal face (knobs are 0..1)
    float filter = 0.0f, global = 1.0f, verb = 0.0f, freq = 0.5f, speed = 0.5f, loss = 0.5f;
    int slope = 1;        // 0: 6 dB, 1: 24 dB, 2: 96 dB
    int packets = 1;      // 0 repeat, 1 clean, 2 loss
    int mode = 1;         // 0 inverse, 1 standard, 2 jitter
    bool freeze = false, solid = false, gate = false, engage = true, codecOn = true;
    float mix = 1.0f, outputDb = 0.0f, inputDb = 0.0f;

    // ---- codec bay
    float bitrateKbps = 16.0f;
    int algorithm = 0, bandwidth = 0;
    bool conceal = true;
    float drop = 0.0f;
    int pattern = 0;
    float disorder = 0.0f;
    float crunch = 0.0f, crunchFreq = 1000.0f, crunchWidth = 0.5f;
    float noise = 0.0f, noiseColor = 0.5f;
    float regen = 0.0f, regenTimeMs = 250.0f, regenFeedback = 0.4f;
    bool regenSync = false;

    // ---- DIP switches
    bool rampFilter = false, rampFreq = false, rampSpeed = false, rampLoss = false, rampVerb = false;
    bool bounce = false, sweepTop = false, rampSync = false;
    bool miso = false, spread = false, trails = false, verbPost = false, slow = false, invert = false, allWet = false;

    // ---- hidden options
    float gateThresholdDb = -40.0f, freezer = 1.0f, decay = 0.5f, limitDb = 0.0f, autoGain = 0.5f, lossGainDb = 0.0f;
    int weighting = 1, stereoMode = 0;
    float rampRate = 0.5f;

    // ---- BENT page
    BendParams bend;

    // ---- host transport
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
};

/** Maps the 0..1 FREQ knob to Hz (30 Hz .. 18 kHz, exponential). */
inline float freqFromKnob (float v) noexcept { return 30.0f * std::pow (600.0f, clampf (v, 0.0f, 1.0f)); }

/** Tempo divisions shared by Regen Sync and the ramp's SYNC switch (lengths in quarter notes). */
struct SyncTable
{
    static constexpr int kNumRegen = 10;
    static constexpr int kNumRamp = 8;

    static float regenBeats (int i) noexcept
    {
        static const float t[kNumRegen] = { 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f };
        return t[std::clamp (i, 0, kNumRegen - 1)];
    }
    static const char* regenName (int i) noexcept
    {
        static const char* t[kNumRegen] = { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1 bar" };
        return t[std::clamp (i, 0, kNumRegen - 1)];
    }
    static int regenIndex (float timeMs) noexcept
    {
        // the time knob runs 30..2000 ms on a log scale; spread the divisions evenly along it
        const float v = std::log (clampf (timeMs, 30.0f, 2000.0f) / 30.0f) / std::log (2000.0f / 30.0f);
        return std::clamp ((int) (v * (float) kNumRegen), 0, kNumRegen - 1);
    }

    static float rampBeats (int i) noexcept
    {
        static const float t[kNumRamp] = { 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f };
        return t[std::clamp (i, 0, kNumRamp - 1)];
    }
    static const char* rampName (int i) noexcept
    {
        static const char* t[kNumRamp] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };
        return t[std::clamp (i, 0, kNumRamp - 1)];
    }
    static int rampIndex (float rate) noexcept { return std::clamp ((int) (rate * (float) kNumRamp), 0, kNumRamp - 1); }
    static float rampHz (float rate) noexcept { return 0.05f * std::pow (200.0f, clampf (rate, 0.0f, 1.0f)); }
};

//==============================================================================
class Engine
{
public:
    enum ModTarget { modFilter, modFreq, modSpeed, modLoss, modVerb, numModTargets };

    SpectralEngine spectral;
    CodecStage codec;

    /** Knob positions after ramping, for the UI. */
    std::atomic<float> modValue[numModTargets];
    std::atomic<float> meterIn { 0.0f }, meterOut { 0.0f }, limiterGain { 1.0f };
    std::atomic<bool> gateOpen { true };
    std::atomic<int> latencySamples { 0 };

    Engine() { for (auto& m : modValue) m.store (0.0f); }

    /** `codecComplexity` 0..10: encoder effort. Higher costs more CPU; small ARM hosts should use 0. */
    void prepare (double sr, int codecComplexity = 4)
    {
        sampleRate = (float) sr;
        spectral.prepare (sr);
        codecAvailable = codec.prepare (sr, codecComplexity);
        reverb.prepare (sr);
        limiter.prepare (sr);
        gate.prepare (sr);
        skip.prepare (sr);

        const int maxLatency = (1 << 14) + (codecAvailable ? codec.latency() : 0);
        dry[0].prepare (maxLatency + kChunk + 16);
        dry[1].prepare (maxLatency + kChunk + 16);
        engageSmooth.setTime (0.015f, sampleRate / (float) kChunk);
        fadeStep = 1.0f / (0.006f * sampleRate);
        reset();
    }

    void reset()
    {
        spectral.reset();
        codec.reset();
        reverb.reset();
        limiter.reset();
        gate.reset();
        skip.reset();
        prevBend = false;
        guardIn = guardOut = 0.0f;
        guardGain = 1.0f;
        dry[0].clear();
        dry[1].clear();
        primed = false;
        fadeGain = 1.0f;
        fadeTarget = 1.0f;
        rampPhase = 0.0f;
        rampProgress = 1.0f;
        engageSmooth.snap (1.0f);
    }

    /** Applies the latency-affecting switches immediately (use before playback starts). */
    void configure (bool slow, bool codecOn)
    {
        activeSlow = slow;
        activeCodec = codecOn && codecAvailable;
        spectral.configure (activeSlow);
        codec.reset();
        dry[0].clear();
        dry[1].clear();
        latencySamples.store (currentLatency());
    }

    int currentLatency() const noexcept { return spectral.latency() + (activeCodec ? codec.latency() : 0); }
    bool hasCodec() const noexcept { return codecAvailable; }

    //==============================================================================
    void process (float* L, float* R, int numSamples, const EngineParams& p) noexcept
    {
        int done = 0;
        while (done < numSamples)
        {
            const int n = std::min (kChunk, numSamples - done);
            processChunk (L + done, R + done, n, p);
            done += n;
        }
    }

    /** Host bypass: passes audio through delayed by the reported latency. */
    void processBypassed (float* L, float* R, int numSamples) noexcept
    {
        const int lat = currentLatency();
        for (int i = 0; i < numSamples; ++i)
        {
            dry[0].push (L[i]);
            dry[1].push (R[i]);
            L[i] = dry[0].tap (lat + 1);
            R[i] = dry[1].tap (lat + 1);
        }
    }

private:
    static constexpr int kChunk = 128;
    static constexpr float kSilence = 1.0e-18f;   // about -360 dBFS

    struct Ramped
    {
        float prev = 0.0f;
        float step = 0.0f;
        void set (float target, int n, bool isPrimed) noexcept
        {
            if (! isPrimed) prev = target;
            step = (target - prev) / (float) n;
            next = target;
        }
        float start() const noexcept { return prev; }
        void done() noexcept { prev = next; }
        float next = 0.0f;
    };

    void processChunk (float* L, float* R, int n, const EngineParams& p) noexcept
    {
        // ---- BENT: everything it holds is let go when BEND goes down
        if (prevBend && ! p.bend.on)
        {
            spectral.bendReset();
            skip.reset();
            guardIn = guardOut = 0.0f;
            guardGain = 1.0f;
        }
        prevBend = p.bend.on;

        // ---- latency-affecting switches are changed under a short fade
        const bool wantCodec = p.codecOn && codecAvailable;
        if (fadeTarget > 0.5f && (p.slow != activeSlow || wantCodec != activeCodec))
            fadeTarget = 0.0f;

        // ---- ramp / bounce
        float knob[numModTargets] = { p.filter, p.freq, p.speed, p.loss, p.verb };
        applyRamping (knob, n, p);
        for (int i = 0; i < numModTargets; ++i)
            modValue[i].store (knob[i], std::memory_order_relaxed);

        const float G = clampf (p.global, 0.0f, 1.0f);
        const float engaged = engageSmooth.process (p.engage ? 1.0f : 0.0f);

        // ---- input
        const float inGain = dbToGain (p.inputDb);
        gIn.set (inGain, n, primed);
        float peakIn = 0.0f;
        float wl[kChunk], wr[kChunk];
        {
            float g = gIn.start();
            for (int i = 0; i < n; ++i)
            {
                float l = L[i], r = R[i];
                if (p.miso) l = r = 0.5f * (l + r);
                l *= g; r *= g;
                g += gIn.step;
                peakIn = std::max (peakIn, std::max (std::abs (l), std::abs (r)));
                dry[0].push (l);
                dry[1].push (r);
                wl[i] = l;
                wr[i] = r;
            }
            gIn.done();
        }

        // with TRAILS the effect is starved of input instead of being muted, so tails ring out
        gFeed.set (p.trails ? engaged : 1.0f, n, primed);
        if (gFeed.start() != 1.0f || gFeed.next != 1.0f)
        {
            float g = gFeed.start();
            for (int i = 0; i < n; ++i) { wl[i] *= g; wr[i] *= g; g += gFeed.step; }
        }
        gFeed.done();

        // ---- reverb (front or back of the chain)
        const float verbAmount = p.allWet ? 1.0f : knob[modVerb] * G;
        const float verbWidth = p.spread ? std::min (1.2f, 0.3f + 0.9f * knob[modVerb]) : 0.35f;
        gVerb.set (verbAmount, n, primed);
        const bool verbOn = gVerb.start() > 0.0f || gVerb.next > 0.0f;
        if (verbOn)
        {
            reverb.setDecay (p.decay);
            verbIdle = false;
        }
        else if (! verbIdle)
        {
            reverb.reset();   // nothing audible is left in it: empty it once and stop running it
            verbIdle = true;
        }

        if (verbOn && ! p.verbPost)
            reverb.process (wl, wr, n, gVerb.start(), gVerb.next, verbWidth);

        // ---- freeze -> filter -> packets -> loss
        SpectralParams sp;
        sp.loss = knob[modLoss] * G;
        sp.speed = knob[modSpeed];
        sp.mode = p.mode;
        sp.packets = p.packets;
        sp.filter = knob[modFilter] * G;
        sp.freqHz = freqFromKnob (knob[modFreq]);
        sp.slope = p.slope;
        sp.invert = p.invert;
        sp.freeze = p.freeze && p.engage;
        sp.solid = p.solid;
        sp.freezer = p.freezer;
        sp.weighting = p.weighting;
        sp.autoGain = p.autoGain;
        sp.stereoMode = p.stereoMode;
        sp.spread = p.spread;
        sp.bend = p.bend;
        spectral.process (wl, wr, n, sp);

        // ---- codec + regen
        if (activeCodec)
        {
            CodecParams cp;
            cp.bitrateKbps = p.bitrateKbps;
            cp.algorithm = p.algorithm;
            cp.bandwidth = p.bandwidth;
            cp.conceal = p.conceal;
            cp.drop = p.drop;
            cp.pattern = p.pattern;
            cp.disorder = p.disorder;
            cp.crunchDb = clampf (p.crunch, 0.0f, 1.0f) * 36.0f;
            cp.crunchFreq = p.crunchFreq;
            cp.crunchQ = 0.35f * std::pow (20.0f, 1.0f - clampf (p.crunchWidth, 0.0f, 1.0f));   // wide .. narrow
            cp.noise = p.noise;
            cp.noiseColor = p.noiseColor;
            cp.bitFlip = p.bend.on ? p.bend.flip : 0.0f;

            RegenParams rg;
            rg.mix = p.regen;
            rg.feedback = p.regenFeedback * 0.98f;
            float timeMs = p.regenTimeMs;
            if (p.regenSync && p.bpm > 1.0)
                timeMs = SyncTable::regenBeats (SyncTable::regenIndex (p.regenTimeMs)) * 60000.0f / (float) p.bpm;
            rg.timeSamples = clampf (timeMs, 30.0f, 2000.0f) * 0.001f * sampleRate;

            float eBefore = 0.0f;
            const bool guard = p.bend.on && p.bend.feedsCodec();
            if (guard)
                for (int i = 0; i < n; ++i) eBefore += wl[i] * wl[i] + wr[i] * wr[i];

            gCodec.set (G, n, primed);
            codec.process (wl, wr, n, cp, rg, gCodec.start(), gCodec.next);
            gCodec.done();

            if (guard)
                bendGuard (wl, wr, n, eBefore);
        }

        // ---- BENT Swing: the lifted MUTE pin (skip loops), after the codec
        if (p.bend.on)
            skip.process (wl, wr, n, p.bend.swing);

        // ---- loss gain, limiter, gate
        gLoss.set (dbToGain (p.lossGainDb), n, primed);
        {
            float g = gLoss.start();
            for (int i = 0; i < n; ++i) { wl[i] *= g; wr[i] *= g; g += gLoss.step; }
            gLoss.done();
        }

        limiter.process (wl, wr, n, dbToGain (p.limitDb));
        limiterGain.store (limiter.reduction, std::memory_order_relaxed);

        gGate.set (p.gate ? 1.0f : 0.0f, n, primed);
        if (gGate.start() > 0.0f || gGate.next > 0.0f)
            gate.process (wl, wr, n, dbToGain (p.gateThresholdDb), gGate.start(), gGate.next);
        gateOpen.store (! p.gate || gate.isOpen(), std::memory_order_relaxed);
        gGate.done();

        if (verbOn && p.verbPost)
            reverb.process (wl, wr, n, gVerb.start(), gVerb.next, verbWidth);
        gVerb.done();

        // ---- mix with the latency-matched dry signal
        const float wetShare = clampf (p.mix, 0.0f, 1.0f) * (p.allWet ? knob[modVerb] : 1.0f);
        gWet.set (p.trails ? wetShare : wetShare * engaged, n, primed);
        gDry.set (1.0f - wetShare * engaged, n, primed);
        gOut.set (dbToGain (p.outputDb), n, primed);

        const int lat = currentLatency();
        float gw = gWet.start(), gd = gDry.start(), go = gOut.start();
        float peakOut = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const int d = lat + (n - i);
            fadeGain += clampf (fadeTarget - fadeGain, -fadeStep, fadeStep);
            const float f = fadeGain * go;
            float l = (dry[0].tap (d) * gd + wl[i] * gw) * f;
            float r = (dry[1].tap (d) * gd + wr[i] * gw) * f;

            // Decaying tails end up as vanishingly small non-zero numbers; hand the host true silence.
            if (std::abs (l) < kSilence) l = 0.0f;
            if (std::abs (r) < kSilence) r = 0.0f;
            L[i] = l;
            R[i] = r;
            peakOut = std::max (peakOut, std::max (std::abs (l), std::abs (r)));
            gw += gWet.step; gd += gDry.step; go += gOut.step;
        }
        gWet.done(); gDry.done(); gOut.done();
        primed = true;

        meterIn.store (std::max (peakIn, meterIn.load (std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
        meterOut.store (std::max (peakOut, meterOut.load (std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);

        // ---- silent now: safe to swap the frame size / codec in or out
        if (fadeTarget < 0.5f && fadeGain <= 0.0f)
        {
            configure (p.slow, wantCodec);
            fadeTarget = 1.0f;
        }
    }

    /** BENT only: the voice codec can answer scrubbed or bit-flipped input with bursts far louder than what went
        in. This keeps the codec's output within +4.5 dB (energy, ~150 ms average) of its input while BEND is up. */
    void bendGuard (float* wl, float* wr, int n, float eBefore) noexcept
    {
        float eAfter = 0.0f;
        for (int i = 0; i < n; ++i) eAfter += wl[i] * wl[i] + wr[i] * wr[i];
        const float c = std::min (1.0f, (float) n / (0.15f * sampleRate));
        guardIn += c * (eBefore / (float) n - guardIn);
        guardOut += c * (eAfter / (float) n - guardOut);
        const float allowed = 2.8f * guardIn + 1.0e-12f;
        const float target = guardOut > allowed ? std::sqrt (allowed / guardOut) : 1.0f;
        // duck quickly, recover slowly
        const float next = target < guardGain ? guardGain + 0.5f * (target - guardGain)
                                              : guardGain + std::min (1.0f, (float) n / (0.3f * sampleRate)) * (target - guardGain);
        const float step = (next - guardGain) / (float) n;
        float g = guardGain;
        for (int i = 0; i < n; ++i) { g += step; wl[i] *= g; wr[i] *= g; }
        guardGain = next;
    }

    void applyRamping (float* knob, int n, const EngineParams& p) noexcept
    {
        const bool on[numModTargets] = { p.rampFilter, p.rampFreq, p.rampSpeed, p.rampLoss, p.rampVerb };
        const bool any = on[0] || on[1] || on[2] || on[3] || on[4];
        const float dt = (float) n / sampleRate;

        float cycleSec = 1.0f / SyncTable::rampHz (p.rampRate);
        float beats = 0.0f;
        if (p.rampSync && p.bpm > 1.0)
        {
            beats = SyncTable::rampBeats (SyncTable::rampIndex (p.rampRate));
            cycleSec = beats * 60.0f / (float) p.bpm;
        }

        // a one-shot ramp starts when the pedal is engaged or when ramping is first switched on
        if ((p.engage && ! prevEngage) || (any && ! prevAny) || (! p.bounce && prevBounce))
            rampProgress = 0.0f;
        prevEngage = p.engage;
        prevAny = any;
        prevBounce = p.bounce;

        if (beats > 0.0f && p.playing)
        {
            const double pos = p.ppq / (double) beats;
            rampPhase = (float) (pos - std::floor (pos));
        }
        else
        {
            rampPhase += dt / cycleSec;
            rampPhase -= std::floor (rampPhase);
        }
        rampProgress = std::min (1.0f, rampProgress + dt / cycleSec);

        if (! any) return;

        const float extreme = p.sweepTop ? 1.0f : 0.0f;
        const float tri = 1.0f - std::abs (2.0f * rampPhase - 1.0f);
        const float amount = p.bounce ? tri : 1.0f - smoothstep (rampProgress);

        for (int i = 0; i < numModTargets; ++i)
            if (on[i])
                knob[i] = clampf (knob[i] + (extreme - knob[i]) * amount, 0.0f, 1.0f);
    }

    //==============================================================================
    LoFiReverb reverb;
    Limiter limiter;
    Gate gate;
    SkipLoop skip;
    DelayLine dry[2];
    OnePole engageSmooth;
    Ramped gIn, gFeed, gVerb, gCodec, gLoss, gGate, gWet, gDry, gOut;

    float sampleRate = 44100.0f;
    bool codecAvailable = false, activeSlow = false, activeCodec = false, primed = false, verbIdle = true;
    float fadeGain = 1.0f, fadeTarget = 1.0f, fadeStep = 0.01f;
    float rampPhase = 0.0f, rampProgress = 1.0f;
    bool prevEngage = true, prevAny = false, prevBounce = false;
    bool prevBend = false;
    float guardIn = 0.0f, guardOut = 0.0f, guardGain = 1.0f;
};
} // namespace lh
