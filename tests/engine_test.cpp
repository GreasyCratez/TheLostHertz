// Engine tests for The Lost Hertz: runs lh::Engine directly (no plugin framework) and checks that
//   1. the latency figures match the documented values at 44.1 kHz,
//   2. every setting set below gives finite, bounded output at 44.1, 48 and 96 kHz with block sizes that vary
//      from 1 to 512 frames,
//   3. the default settings pass sound (the output is not silent),
//   4. reset() and configure() during playback do not produce bad values.
// Exit code 0 = pass. tools/build_all.py builds and runs it.
#include "dsp/Engine.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const char* what, const char* name)
{
    if (! ok)
    {
        std::printf ("FAIL  %s: %s\n", name, what);
        ++failures;
    }
}

void fillSignal (std::vector<float>& l, std::vector<float>& r, double sr)
{
    lh::Rng rng;
    const double notes[] = { 110.0, 220.0, 329.63, 440.0, 659.25, 880.0, 1760.0 };
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double) i / sr;
        const int step = (int) (t / 0.2);
        const double local = t - step * 0.2;
        const double f = notes[(step * 3) % 7];
        const float tone = (float) (std::exp (-local * 6.0) * std::sin (6.283185307 * f * t));
        const float hit = (step % 2 == 0) ? (float) std::exp (-local * 25.0) * rng.bip() : 0.0f;
        l[i] = 0.5f * tone + 0.4f * hit;
        r[i] = 0.45f * tone + 0.4f * hit;
    }
}

struct Case
{
    const char* name;
    void (*setup) (lh::EngineParams&);
};

const Case cases[] = {
    { "defaults", [] (lh::EngineParams&) {} },
    { "codec off", [] (lh::EngineParams& p) { p.codecOn = false; } },
    { "codec music, 2 kbps", [] (lh::EngineParams& p) { p.algorithm = 1; p.bitrateKbps = 2.0f; } },
    { "codec voice, 128 kbps, 4 kHz band", [] (lh::EngineParams& p) { p.bitrateKbps = 128.0f; p.bandwidth = 1; } },
    { "drop, disorder, no conceal", [] (lh::EngineParams& p) { p.drop = 1.0f; p.disorder = 1.0f; p.conceal = false; p.pattern = 2; } },
    { "crunch and noise at full", [] (lh::EngineParams& p) { p.crunch = 1.0f; p.crunchFreq = 60.0f; p.crunchWidth = 1.0f; p.noise = 1.0f; p.noiseColor = 0.0f; } },
    { "regen at full feedback", [] (lh::EngineParams& p) { p.regen = 1.0f; p.regenFeedback = 1.0f; p.regenTimeMs = 30.0f; } },
    { "regen synced", [] (lh::EngineParams& p) { p.regen = 0.7f; p.regenSync = true; p.playing = true; p.bpm = 174.0; } },
    { "jitter, repeat packets, full loss", [] (lh::EngineParams& p) { p.mode = 2; p.packets = 0; p.loss = 1.0f; p.speed = 1.0f; } },
    { "inverse, loss packets, slow speed", [] (lh::EngineParams& p) { p.mode = 0; p.packets = 2; p.loss = 1.0f; p.speed = 0.0f; } },
    { "solid freeze, narrow 96 dB filter", [] (lh::EngineParams& p) { p.freeze = true; p.solid = true; p.filter = 1.0f; p.slope = 2; p.freq = 1.0f; } },
    { "inverted filter, low freq", [] (lh::EngineParams& p) { p.filter = 1.0f; p.invert = true; p.freq = 0.0f; p.slope = 0; } },
    { "verb post, all wet, long decay", [] (lh::EngineParams& p) { p.verb = 1.0f; p.verbPost = true; p.allWet = true; p.decay = 1.0f; p.spread = true; } },
    { "slow frame", [] (lh::EngineParams& p) { p.slow = true; } },
    { "bounce ramp on every knob, synced", [] (lh::EngineParams& p) { p.rampFilter = p.rampFreq = p.rampSpeed = p.rampLoss = p.rampVerb = true;
                                                                      p.bounce = true; p.rampSync = true; p.rampRate = 1.0f; p.playing = true; } },
    { "gate, limiter, gains at the ends", [] (lh::EngineParams& p) { p.gate = true; p.gateThresholdDb = 0.0f; p.limitDb = -36.0f;
                                                                     p.lossGainDb = 36.0f; p.inputDb = 24.0f; p.outputDb = 12.0f; p.autoGain = 1.0f; } },
    { "miso, mono codec, bright", [] (lh::EngineParams& p) { p.miso = true; p.stereoMode = 2; p.weighting = 2; } },
    { "bypassed with trails", [] (lh::EngineParams& p) { p.engage = false; p.trails = true; p.verb = 0.8f; } },
    { "global and mix at zero", [] (lh::EngineParams& p) { p.global = 0.0f; p.mix = 0.0f; } },
};

void runCase (const Case& c, double sr)
{
    lh::Engine engine;
    engine.prepare (sr, 0);
    lh::EngineParams p;
    c.setup (p);
    engine.configure (p.slow, p.codecOn);

    const size_t n = (size_t) (sr * 3.0);
    std::vector<float> l (n), r (n);
    fillSignal (l, r, sr);

    // Block sizes vary: the MPC calls process() with anything up to the block size.
    const int sizes[] = { 128, 1, 512, 33, 256, 64, 7, 480, 32 };
    size_t pos = 0;
    int k = 0;
    while (pos < n)
    {
        const int b = (int) std::min ((size_t) sizes[k++ % 9], n - pos);
        engine.process (l.data() + pos, r.data() + pos, b, p);
        pos += (size_t) b;
        if (pos > n / 2 && pos - (size_t) b <= n / 2)
            engine.configure (! p.slow, p.codecOn);   // switch the frame size once, mid-stream
    }

    bool finite = true;
    float peak = 0.0f;
    double energy = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) finite = false;
        peak = std::max (peak, std::max (std::abs (l[i]), std::abs (r[i])));
        energy += (double) l[i] * l[i] + (double) r[i] * r[i];
    }

    char what[160];
    std::snprintf (what, sizeof (what), "non-finite output at %.0f Hz", sr);
    check (finite, what, c.name);
    std::snprintf (what, sizeof (what), "peak %.2f is above 8.0 (+18 dBFS) at %.0f Hz", (double) peak, sr);
    check (peak <= 8.0f, what, c.name);
    if (c.setup == cases[0].setup)
    {
        std::snprintf (what, sizeof (what), "the default settings are silent at %.0f Hz", sr);
        check (energy > 1.0, what, c.name);
    }

    // reset in the middle of playback, then go on
    engine.reset();
    engine.configure (p.slow, p.codecOn);
    std::vector<float> a (512, 0.25f), b (512, -0.25f);
    engine.process (a.data(), b.data(), 512, p);
    for (int i = 0; i < 512; ++i)
        if (! std::isfinite (a[(size_t) i]) || ! std::isfinite (b[(size_t) i])) { check (false, "non-finite output after reset", c.name); break; }
}
} // namespace

int main()
{
    {
        lh::Engine e;
        e.prepare (44100.0, 0);
        e.configure (false, false);
        check (e.currentLatency() == 1024, "latency with the codec off is not 1024 samples", "latency");
        e.configure (false, true);
        check (e.currentLatency() == 2296, "latency with the codec on is not 2296 samples", "latency");
        e.configure (true, true);
        check (e.currentLatency() == 2296 + 3072, "SLOW does not add 3072 samples", "latency");
        std::printf ("latency at 44.1 kHz: codec off 1024, codec on 2296, slow adds 3072 samples\n");
    }

    int runs = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (const auto& c : cases)
        {
            runCase (c, sr);
            ++runs;
        }

    std::printf ("%d setting sets x 3 sample rates = %d runs, %d failure%s\n", (int) (sizeof (cases) / sizeof (cases[0])), runs,
                 failures, failures == 1 ? "" : "s");
    std::printf (failures == 0 ? "ENGINE TESTS PASS\n" : "ENGINE TESTS FAIL\n");
    return failures == 0 ? 0 : 1;
}
