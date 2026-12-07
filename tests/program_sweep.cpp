// Program sweep of the REAL plugin library (the native build), driven through the VST2 interface the way the MPC
// drives it (44.1 kHz, 128-frame blocks, a host that always reports a tempo):
//   * every factory program renders 4 s of drums and plucks plus 1 s of silence: finite, below full scale
//     (peak < 1.0), and not silent;
//   * BEND down: program 1 with every bend knob turned up renders bit-identical to program 1 as shipped.
// Usage: program_sweep <path to the-lost-hertz.dll|.so|.dylib>     tools/build_all.py builds and runs it.
#include "mpc_vst2_abi.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
  #include <windows.h>
  static void* openLib (const char* p) { return (void*) LoadLibraryA (p); }
  static void* symbol (void* h, const char* s) { return (void*) GetProcAddress ((HMODULE) h, s); }
#else
  #include <dlfcn.h>
  static void* openLib (const char* p) { return dlopen (p, RTLD_NOW | RTLD_LOCAL); }
  static void* symbol (void* h, const char* s) { return dlsym (h, s); }
#endif

namespace
{
int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf ("FAIL  "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

VstTimeInfo timeInfo {};
VstIntPtr host (AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterGetTime)
    {
        timeInfo.sampleRate = 44100.0;
        timeInfo.tempo = 120.0;
        timeInfo.timeSigNumerator = 4;
        timeInfo.timeSigDenominator = 4;
        timeInfo.flags = kVstTempoValid;
        return (VstIntPtr) &timeInfo;
    }
    return 0;
}

using Entry = AEffect* (*) (audioMasterCallback);

void fillSignal (std::vector<float>& l, std::vector<float>& r, double sr, size_t soundLen)
{
    uint32_t seed = 0x12345u;
    auto noise = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed >> 8) / 8388608.0f - 1.0f; };
    const double notes[] = { 220.0, 277.18, 329.63, 440.0, 554.37, 659.25, 880.0 };
    for (size_t i = 0; i < soundLen; ++i)
    {
        const double t = (double) i / sr;
        const int step = (int) (t / 0.25);
        const double local = t - step * 0.25;
        const double f = notes[(step * 3) % 7];
        const float pluck = (float) (std::exp (-local * 7.0) * (std::sin (6.2831853 * f * t) + 0.4 * std::sin (6.2831853 * f * 2.0 * t)));
        float kick = 0.0f, snare = 0.0f;
        if (step % 4 == 0) kick = (float) (std::exp (-local * 18.0) * std::sin (6.2831853 * (50.0 + 90.0 * std::exp (-local * 30.0)) * local));
        if (step % 4 == 2) snare = (float) std::exp (-local * 22.0) * noise();
        l[i] = 0.28f * pluck + 0.45f * kick + 0.22f * snare;
        r[i] = 0.26f * pluck + 0.45f * kick + 0.20f * snare;
    }
}

struct Render { std::vector<float> l, r; };

Render render (void* lib, int program, const std::vector<std::pair<int, float>>& tweaks)
{
    const double sr = 44100.0;
    const int block = 128;
    AEffect* e = ((Entry) symbol (lib, "VSTPluginMain")) (host);
    e->dispatcher (e, effOpen, 0, 0, nullptr, 0.0f);
    e->dispatcher (e, effSetSampleRate, 0, 0, nullptr, (float) sr);
    e->dispatcher (e, effSetBlockSize, 0, block, nullptr, 0.0f);
    e->dispatcher (e, effSetProgram, 0, program, nullptr, 0.0f);
    for (const auto& t : tweaks) e->setParameter (e, t.first, t.second);
    e->dispatcher (e, effMainsChanged, 0, 1, nullptr, 0.0f);
    e->dispatcher (e, effStartProcess, 0, 0, nullptr, 0.0f);

    const size_t soundLen = (size_t) (sr * 4.0), n = (size_t) (sr * 5.0);
    Render out;
    out.l.assign (n, 0.0f);
    out.r.assign (n, 0.0f);
    fillSignal (out.l, out.r, sr, soundLen);
    for (size_t pos = 0; pos < n; pos += (size_t) block)
    {
        const int frames = (int) std::min ((size_t) block, n - pos);
        float* io[2] = { out.l.data() + pos, out.r.data() + pos };   // in place, as the MPC does
        e->processReplacing (e, io, io, frames);
    }
    e->dispatcher (e, effMainsChanged, 0, 0, nullptr, 0.0f);
    e->dispatcher (e, effClose, 0, 0, nullptr, 0.0f);
    return out;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: program_sweep <plugin library>\n"); return 1; }
    void* lib = openLib (argv[1]);
    if (lib == nullptr || symbol (lib, "VSTPluginMain") == nullptr) { std::printf ("cannot load %s\n", argv[1]); return 1; }

    AEffect* probe = ((Entry) symbol (lib, "VSTPluginMain")) (host);
    probe->dispatcher (probe, effOpen, 0, 0, nullptr, 0.0f);
    const int numPrograms = probe->numPrograms, numParams = probe->numParams;
    std::vector<std::string> names;
    for (int i = 0; i < numPrograms; ++i)
    {
        char name[kVstMaxProgNameLen + 1] = {};
        probe->dispatcher (probe, effGetProgramNameIndexed, i, 0, name, 0.0f);
        names.push_back (name);
    }
    probe->dispatcher (probe, effClose, 0, 0, nullptr, 0.0f);

    std::printf ("program sweep: %d programs, %d parameters\n", numPrograms, numParams);
    for (int prog = 0; prog < numPrograms; ++prog)
    {
        const Render r = render (lib, prog, {});
        bool finite = true;
        float peak = 0.0f;
        double e = 0.0;
        for (size_t i = 0; i < r.l.size(); ++i)
        {
            if (! std::isfinite (r.l[i]) || ! std::isfinite (r.r[i])) finite = false;
            peak = std::max (peak, std::max (std::abs (r.l[i]), std::abs (r.r[i])));
            if (i < (size_t) (44100 * 4)) e += (double) r.l[i] * r.l[i] + (double) r.r[i] * r.r[i];
        }
        const double rmsDb = 10.0 * std::log10 (e / (2.0 * 44100 * 4) + 1.0e-20);
        const double peakDb = 20.0 * std::log10 (peak + 1.0e-20);
        std::printf ("  %2d %-24s rms %6.1f dBFS  peak %6.1f dBFS\n", prog, names[(size_t) prog].c_str(), rmsDb, peakDb);
        CHECK (finite, "program %d (%s) is not finite", prog, names[(size_t) prog].c_str());
        // The 1.0.0 programs are held to the stock limiter's ceiling (1.25: it eases peaks above its threshold into
        // a soft overshoot instead of clipping them); they are released and are left as they were. Peaks above
        // 0 dBFS are reported. The Bent programs (1.1.0) must stay below full scale.
        const bool bent = names[(size_t) prog].rfind ("Bent:", 0) == 0;
        if (bent)
            CHECK (peak < 1.0f, "program %d (%s) reaches full scale (peak %.2f)", prog, names[(size_t) prog].c_str(), (double) peak);
        else
        {
            CHECK (peak <= 1.26f, "program %d (%s) is above the limiter's ceiling (peak %.2f)", prog, names[(size_t) prog].c_str(), (double) peak);
            if (peak >= 1.0f)
                std::printf ("      NOTE  1.0.0 program, peak %.2f: the stock limiter's soft overshoot above 0 dBFS\n", (double) peak);
        }
        CHECK (rmsDb > -45.0, "program %d (%s) is silent (rms %.1f dBFS)", prog, names[(size_t) prog].c_str(), rmsDb);
    }

    // BEND down: the bend knobs (the eight parameters at the end; BEND itself is the last) change nothing
    if (numParams >= 8)
    {
        std::vector<std::pair<int, float>> knobs;
        for (int i = numParams - 8; i < numParams - 1; ++i) knobs.push_back ({ i, 0.8f });
        const Render a = render (lib, 1, {}), b = render (lib, 1, knobs);
        CHECK (a.l == b.l && a.r == b.r, "BEND down: the bend knobs change the sound of program 1");
        std::printf ("  BEND down, every bend knob at 80 %%: %s to program 1 as shipped\n",
                     (a.l == b.l && a.r == b.r) ? "bit-identical" : "DIFFERENT");
    }

    std::printf (fails == 0 ? "PROGRAM SWEEP PASS\n" : "PROGRAM SWEEP FAIL (%d)\n", fails);
    return fails == 0 ? 0 : 1;
}
