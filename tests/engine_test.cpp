// Engine tests for The Lost Hertz: runs lh::Engine directly (no plugin framework) and checks that
//   1. the latency figures match the documented values at 44.1 kHz,
//   2. every setting set below gives finite, bounded output at 44.1, 48 and 96 kHz with block sizes that vary
//      from 1 to 512 frames,
//   3. the default settings pass sound (the output is not silent),
//   4. reset() and configure() during playback do not produce bad values,
//   5. the BENT page: with BEND down the output is bit-identical to the stock engine whatever the bend knobs say
//      (and with BEND up but every bend at zero), every Bins x codec combination at full bend is finite and bounded,
//      and each bend on its own changes the sound.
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
//==============================================================================
// BENT
//==============================================================================
std::vector<float> renderBend (const lh::EngineParams& p, double sr, double seconds, const lh::EngineParams* later = nullptr)
{
    lh::Engine engine;
    engine.prepare (sr, 0);
    engine.configure (p.slow, p.codecOn);
    const size_t n = (size_t) (sr * seconds);
    std::vector<float> l (n), r (n);
    fillSignal (l, r, sr);
    const int sizes[] = { 128, 64, 512, 33, 256, 7, 480, 32 };
    size_t pos = 0;
    int k = 0;
    while (pos < n)
    {
        const int b = (int) std::min ((size_t) sizes[k++ % 8], n - pos);
        const lh::EngineParams& use = (later != nullptr && pos > n / 2) ? *later : p;
        engine.process (l.data() + pos, r.data() + pos, b, use);
        pos += (size_t) b;
    }
    std::vector<float> out (2 * n);
    for (size_t i = 0; i < n; ++i) { out[2 * i] = l[i]; out[2 * i + 1] = r[i]; }
    return out;
}

lh::BendParams fullBend (int bins)
{
    lh::BendParams b;
    b.flip = b.header = b.wound = b.sled = b.preEcho = b.swing = 1.0f;
    b.bins = bins;
    return b;
}

void testBend()
{
    struct Base { const char* name; void (*setup) (lh::EngineParams&); };
    const Base bases[] = {
        { "defaults", [] (lh::EngineParams&) {} },
        { "codec off", [] (lh::EngineParams& p) { p.codecOn = false; } },
        { "codec music + regen + drop", [] (lh::EngineParams& p) { p.algorithm = 1; p.regen = 0.6f; p.drop = 0.2f; p.disorder = 0.3f; } },
        { "jitter, repeat packets", [] (lh::EngineParams& p) { p.mode = 2; p.packets = 0; p.loss = 0.8f; } },
        { "inverse, loss packets, mono", [] (lh::EngineParams& p) { p.mode = 0; p.packets = 2; p.loss = 0.7f; p.stereoMode = 2; } },
        { "slow frame, freeze, verb", [] (lh::EngineParams& p) { p.slow = true; p.freeze = true; p.verb = 0.5f; } },
    };

    // 1. BEND down: bit-identical to the stock engine, with every bend knob at full
    int identical = 0, runs = 0;
    for (const auto& b : bases)
        for (int bins = 0; bins < 3; ++bins)
        {
            lh::EngineParams stock;
            b.setup (stock);
            lh::EngineParams bent = stock;
            bent.bend = fullBend (bins);
            bent.bend.on = false;
            ++runs;
            if (renderBend (stock, 44100.0, 2.0) == renderBend (bent, 44100.0, 2.0)) ++identical;
            else check (false, "BEND down is not bit-identical to the stock engine", b.name);
        }
    // BEND up with every bend at zero changes nothing either
    for (const auto& b : bases)
    {
        lh::EngineParams stock;
        b.setup (stock);
        lh::EngineParams bent = stock;
        bent.bend.on = true;
        ++runs;
        if (renderBend (stock, 44100.0, 2.0) == renderBend (bent, 44100.0, 2.0)) ++identical;
        else check (false, "BEND up with every bend at zero is not bit-identical to stock", b.name);
    }
    std::printf ("bend: %d of %d renders bit-identical to stock (BEND down, or BEND up with all bends at 0)\n", identical, runs);

    // 2. every Bins x codec mode x frame size at full bend: finite, peak below 4, at 44.1 and 96 kHz.
    //    BEND goes down half-way through each render (its state must let go cleanly).
    float worst = 0.0f;
    int boundRuns = 0;
    for (double sr : { 44100.0, 96000.0 })
        for (int codec = 0; codec < 3; ++codec)
            for (int bins = 0; bins < 3; ++bins)
                for (int slow = 0; slow < 2; ++slow)
                {
                    lh::EngineParams p;
                    p.codecOn = codec != 0;
                    p.algorithm = codec == 2 ? 1 : 0;
                    p.slow = slow != 0;
                    p.bend = fullBend (bins);
                    p.bend.on = true;
                    lh::EngineParams off = p;
                    off.bend.on = false;
                    const auto out = renderBend (p, sr, 3.0, &off);
                    bool finite = true;
                    float peak = 0.0f;
                    for (float v : out) { if (! std::isfinite (v)) finite = false; peak = std::max (peak, std::abs (v)); }
                    worst = std::max (worst, peak);
                    ++boundRuns;
                    char what[160];
                    std::snprintf (what, sizeof (what), "full bend, codec %d, bins %d, slow %d at %.0f Hz: finite %d, peak %.2f",
                                   codec, bins, slow, sr, (int) finite, (double) peak);
                    check (finite && peak < 4.0f, what, "bend bounds");
                }
    std::printf ("bend: %d full-bend renders (Bins x codec x frame x 2 rates) finite, worst peak %.2f\n", boundRuns, (double) worst);

    // 3. each bend alone changes the output (mean difference after 0.5 s of pre-roll)
    struct Knob { const char* name; void (*set) (lh::BendParams&); };
    const Knob knobs[] = {
        { "Bit Flip", [] (lh::BendParams& b) { b.flip = 1.0f; } },
        { "Header Hit", [] (lh::BendParams& b) { b.header = 1.0f; } },
        { "Wound", [] (lh::BendParams& b) { b.wound = 1.0f; } },
        { "Sled", [] (lh::BendParams& b) { b.sled = 1.0f; } },
        { "Pre-Echo", [] (lh::BendParams& b) { b.preEcho = 1.0f; } },
        { "Swing", [] (lh::BendParams& b) { b.swing = 1.0f; } },
        { "Bins FLIP", [] (lh::BendParams& b) { b.bins = 1; } },
        { "Bins MIRR", [] (lh::BendParams& b) { b.bins = 2; } },
    };
    lh::EngineParams ref;
    ref.bend.on = true;
    const auto base = renderBend (ref, 44100.0, 3.0);
    const size_t skip = (size_t) (2 * 44100 * 0.5);
    for (const auto& kb : knobs)
    {
        lh::EngineParams p = ref;
        kb.set (p.bend);
        const auto out = renderBend (p, 44100.0, 3.0);
        double d = 0.0, e = 0.0, e0 = 0.0;
        for (size_t i = skip; i < out.size(); ++i)
        {
            d += std::abs ((double) out[i] - (double) base[i]);
            e += (double) out[i] * out[i];
            e0 += (double) base[i] * base[i];
        }
        d /= (double) (out.size() - skip);
        const double levelDb = 10.0 * std::log10 ((e + 1.0e-20) / (e0 + 1.0e-20));
        char what[120];
        std::snprintf (what, sizeof (what), "does nothing on its own (mean difference %.6f)", d);
        check (d > 1.0e-4, what, kb.name);
        std::snprintf (what, sizeof (what), "at full is %.1f dB louder than BEND with nothing bent", levelDb);
        check (levelDb < 6.0, what, kb.name);
        std::printf ("bend: %-10s alone at full: mean difference %.5f, level %+.1f dB\n", kb.name, d, levelDb);
    }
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

    testBend();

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
