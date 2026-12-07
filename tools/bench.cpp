// Engine benchmark: times lh::Engine directly (no plugin framework) for a set of settings.
// Reports the average load and the busiest blocks. Build: see tools/build_all.py bench.
#include "dsp/Engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

static void fillSignal (std::vector<float>& l, std::vector<float>& r, double sr)
{
    lh::Rng rng;
    const double notes[] = { 220.0, 277.18, 329.63, 440.0, 554.37, 659.25, 880.0 };
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double) i / sr;
        const int step = (int) (t / 0.25);
        const double local = t - step * 0.25;
        const double f = notes[(step * 3) % 7];
        const float pluck = (float) (std::exp (-local * 7.0) * (std::sin (6.2831853 * f * t) + 0.4 * std::sin (6.2831853 * f * 2.0 * t)));
        float kick = 0.0f, snare = 0.0f;
        if (step % 4 == 0) kick = (float) (std::exp (-local * 18.0) * std::sin (6.2831853 * (50.0 + 90.0 * std::exp (-local * 30.0)) * local));
        if (step % 4 == 2) snare = (float) std::exp (-local * 22.0) * rng.bip();
        l[i] = 0.28f * pluck + 0.45f * kick + 0.22f * snare;
        r[i] = 0.26f * pluck + 0.45f * kick + 0.20f * snare;
    }
}

struct Case { const char* name; void (*setup) (lh::EngineParams&); };

int main (int argc, char** argv)
{
    const double sr = 44100.0;
    const int block = argc > 1 ? std::atoi (argv[1]) : 128;
    const int complexity = argc > 2 ? std::atoi (argv[2]) : 0;   // 0 = what the MPC build uses; higher = more encoder effort
    const int seconds = 20;
    std::vector<float> srcL ((size_t) (sr * seconds)), srcR (srcL.size());
    fillSignal (srcL, srcR, sr);

    const Case cases[] = {
        { "all effects at zero, codec off", [] (lh::EngineParams& p) { p.loss = 0; p.codecOn = false; } },
        { "standard loss, fast (no smear)", [] (lh::EngineParams& p) { p.codecOn = false; p.speed = 0.9f; } },
        { "standard loss, default speed  ", [] (lh::EngineParams& p) { p.codecOn = false; } },
        { "jitter + packet repeat        ", [] (lh::EngineParams& p) { p.codecOn = false; p.mode = 2; p.packets = 0; p.loss = 0.7f; } },
        { "freeze (slushy) + filter      ", [] (lh::EngineParams& p) { p.codecOn = false; p.freeze = true; p.filter = 0.5f; } },
        { "verb only                     ", [] (lh::EngineParams& p) { p.codecOn = false; p.loss = 0; p.verb = 0.5f; } },
        { "codec voice 16k only          ", [] (lh::EngineParams& p) { p.loss = 0; } },
        { "codec music 16k only          ", [] (lh::EngineParams& p) { p.loss = 0; p.algorithm = 1; } },
        { "codec voice + regen           ", [] (lh::EngineParams& p) { p.loss = 0; p.regen = 0.5f; } },
        { "DEFAULT (loss + codec voice)  ", [] (lh::EngineParams&) {} },
        { "everything on                 ", [] (lh::EngineParams& p) { p.verb = 0.4f; p.filter = 0.4f; p.regen = 0.5f; p.packets = 0; p.drop = 0.1f; p.crunch = 0.5f; p.noise = 0.2f; p.freeze = true; p.freezer = 0.5f; } },
        { "SLOW frame, default           ", [] (lh::EngineParams& p) { p.slow = true; } },
        { "DEFAULT + BEND, nothing bent  ", [] (lh::EngineParams& p) { p.bend.on = true; } },
        { "DEFAULT + every bend at 50 %  ", [] (lh::EngineParams& p) { p.bend.on = true; p.bend.flip = p.bend.header = p.bend.wound = 0.5f;
                                                                       p.bend.sled = p.bend.preEcho = p.bend.swing = 0.5f; p.bend.bins = 2; } },
        { "everything on + every bend    ", [] (lh::EngineParams& p) { p.verb = 0.4f; p.filter = 0.4f; p.regen = 0.5f; p.packets = 0; p.drop = 0.1f; p.crunch = 0.5f;
                                                                       p.noise = 0.2f; p.freeze = true; p.freezer = 0.5f; p.bend.on = true; p.bend.flip = 1.0f;
                                                                       p.bend.header = p.bend.wound = p.bend.sled = p.bend.preEcho = p.bend.swing = 1.0f; p.bend.bins = 1; } },
    };

    std::printf ("block %d frames at %.0f Hz (budget %.2f ms per block), encoder effort %d\n", block, sr, 1000.0 * block / sr, complexity);
    for (const auto& c : cases)
    {
        lh::Engine engine;
        engine.prepare (sr, complexity);
        lh::EngineParams p;
        c.setup (p);
        engine.configure (p.slow, p.codecOn);

        std::vector<float> l = srcL, r = srcR;
        double total = 0.0;
        std::vector<double> times;
        const double budget = (double) block / sr;
        for (size_t pos = 0; pos + (size_t) block <= l.size(); pos += (size_t) block)
        {
            const auto t0 = std::chrono::steady_clock::now();
            engine.process (l.data() + pos, r.data() + pos, block, p);
            const double dt = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            total += dt;
            if (pos > (size_t) sr) times.push_back (dt);
        }
        std::sort (times.begin(), times.end());
        const double p999 = times[(size_t) ((double) times.size() * 0.999)];
        std::printf ("  %s  avg %5.2f %%   busiest blocks (99.9th pct) %5.1f %%\n", c.name, 100.0 * total / seconds, 100.0 * p999 / budget);
    }
    return 0;
}
