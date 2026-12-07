// The Lost Hertz - codec stage.
//
// Audio is really encoded and decoded, packet by packet, with the open-source Opus codec
// (BSD licence, https://opus-codec.org). Everything destructive happens to real packets:
// starving the bitrate, dropping them, repeating them, shuffling their order.
//
// The codec always believes it is running at 48 kHz. At 44.1/48 kHz host rates samples are
// handed over one-to-one (so the codec's bands simply scale with the host rate); at higher
// rates the signal is decimated by 2 or 4 first.
#pragma once

#include "Util.h"
#include <atomic>
#include <opus.h>

namespace lh
{
struct CodecParams
{
    float bitrateKbps = 16.0f;
    int   algorithm   = 0;       // 0 voice, 1 music
    int   bandwidth   = 0;       // 0 auto, 1: 4 kHz, 2: 6 kHz, 3: 8 kHz, 4: 12 kHz, 5: 20 kHz
    bool  conceal     = true;    // let the decoder paper over lost packets
    float drop        = 0.0f;    // 0..1 chance a packet is lost
    int   pattern     = 0;       // 0 random, 1 smooth (drifting), 2 repeat
    float disorder    = 0.0f;    // 0..1 packets arrive out of order
    float crunchDb    = 0.0f;    // pre-emphasis boost, undone after decoding
    float crunchFreq  = 1000.0f;
    float crunchQ     = 1.0f;
    float noise       = 0.0f;    // 0..1 gated noise added before the encoder
    float noiseColor  = 0.5f;    // 0 brown .. 1 white
    float bitFlip     = 0.0f;    // BENT Bit Flip (0 while BEND is down): random bits of each packet flip before decoding
};

struct RegenParams
{
    float mix = 0.0f;            // 0..1 level of the re-encoded echoes
    float timeSamples = 11025;   // echo time at the host rate
    float feedback = 0.4f;       // 0..0.98
};

//==============================================================================
/** One encoder/decoder pair with its frame FIFO. */
class OpusLane
{
public:
    static constexpr int kFrame = 960;        // 20 ms on the codec's clock
    static constexpr int kMaxPacket = 1500;
    static constexpr int kHistory = 25;
    static constexpr int kTicker = 64;

    /** Recent packet fates for the display: 0 ok, 1 lost, 2 repeated, 3 out of order. */
    std::atomic<uint8_t> ticker[kTicker];
    std::atomic<int> tickerHead { 0 };
    std::atomic<int> lastPacketBytes { 0 };

    OpusLane() { for (auto& t : ticker) t.store (0); }
    ~OpusLane() { destroy(); }

    /** `complexity` 0..10 is the encoder's effort: lower is cheaper (and codes a little worse). */
    bool prepare (bool withTicker, int complexity)
    {
        destroy();
        reportTicker = withTicker;
        int err = 0;
        enc[0] = opus_encoder_create (48000, 2, OPUS_APPLICATION_VOIP, &err);
        enc[1] = opus_encoder_create (48000, 2, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
        dec = opus_decoder_create (48000, 2, &err);
        if (enc[0] == nullptr || enc[1] == nullptr || dec == nullptr) { destroy(); return false; }

        for (auto* e : enc)
        {
            opus_encoder_ctl (e, OPUS_SET_COMPLEXITY (std::clamp (complexity, 0, 10)));
            opus_encoder_ctl (e, OPUS_SET_VBR (0));
            opus_encoder_ctl (e, OPUS_SET_DTX (0));
        }
        opus_encoder_ctl (enc[0], OPUS_SET_SIGNAL (OPUS_SIGNAL_VOICE));
        opus_encoder_ctl (enc[1], OPUS_SET_SIGNAL (OPUS_SIGNAL_MUSIC));

        for (int i = 0; i < 2; ++i)
        {
            opus_int32 la = 0;
            opus_encoder_ctl (enc[i], OPUS_GET_LOOKAHEAD (&la));
            lookahead[i] = (int) la;
        }
        maxLookahead = std::max (lookahead[0], lookahead[1]);

        inBuf.assign ((size_t) kFrame * 2, 0.0f);
        outBuf.assign ((size_t) kFrame * 2, 0.0f);
        history.assign ((size_t) kHistory * kMaxPacket, 0);
        lastGood.assign ((size_t) kMaxPacket, 0);
        flipBuf.assign ((size_t) kMaxPacket, 0);
        brng.seed (0xF11BF11Bu);
        pad[0].prepare (maxLookahead + 8);
        pad[1].prepare (maxLookahead + 8);
        ready = true;
        reset();
        return true;
    }

    void reset()
    {
        if (! ready) return;
        for (auto* e : enc) opus_encoder_ctl (e, OPUS_RESET_STATE);
        opus_decoder_ctl (dec, OPUS_RESET_STATE);
        std::fill (inBuf.begin(), inBuf.end(), 0.0f);
        std::fill (outBuf.begin(), outBuf.end(), 0.0f);
        std::fill (histLen, histLen + kHistory, 0);
        pad[0].clear();
        pad[1].clear();
        for (auto& b : pre) b.reset();
        for (auto& b : post) b.reset();
        fill = 0; histHead = 0; histCount = 0; lastGoodLen = 0;
        lastBitrate = -1; lastBandwidth = -1; activeAlgo = -1;
        muteGain = 1.0f; muteTarget = 1.0f;
        env = 0.0f; noiseLp[0] = noiseLp[1] = 0.0f;
        drift = 0.5f; driftTarget = 0.5f; driftCount = 0;
        lastCrunchDb = -1.0f;
    }

    bool isReady() const noexcept { return ready; }

    /** Delay through the lane, in codec-clock samples. Constant for both algorithms. */
    int latency() const noexcept { return kFrame + maxLookahead; }

    void process (float* L, float* R, int numSamples, const CodecParams& p) noexcept
    {
        if (! ready) return;
        updateTone (p);

        const int algo = std::clamp (p.algorithm, 0, 1);
        const int padDelay = maxLookahead - lookahead[algo];
        const bool crunch = p.crunchDb > 0.05f;
        const bool noisy = p.noise > 0.0005f;

        for (int i = 0; i < numSamples; ++i)
        {
            float l = L[i], r = R[i];

            if (noisy)
            {
                // gated: the noise follows the signal's level, so silence stays silent
                const float peak = std::max (std::abs (l), std::abs (r));
                env += (peak > env ? 0.02f : 0.0003f) * (peak - env);
                const float g = env * p.noise * noiseGain;
                noiseLp[0] += noiseCoef * (rng.bip() - noiseLp[0]);
                noiseLp[1] += noiseCoef * (rng.bip() - noiseLp[1]);
                l += noiseLp[0] * g;
                r += noiseLp[1] * g;
            }

            if (crunch)
            {
                l = pre[0].process (l);
                r = pre[1].process (r);
            }

            const size_t j = (size_t) fill * 2;
            float ol = outBuf[j], orr = outBuf[j + 1];
            inBuf[j] = l;
            inBuf[j + 1] = r;

            muteGain += clampf (muteTarget - muteGain, -1.0f / 64.0f, 1.0f / 64.0f);
            ol *= muteGain;
            orr *= muteGain;

            if (++fill == kFrame)
            {
                fill = 0;
                codeFrame (p, algo);
            }

            if (padDelay > 0)
            {
                pad[0].push (ol);
                pad[1].push (orr);
                ol = pad[0].tap (padDelay + 1);
                orr = pad[1].tap (padDelay + 1);
            }

            if (crunch)
            {
                ol = post[0].process (ol);
                orr = post[1].process (orr);
            }

            L[i] = ol;
            R[i] = orr;
        }
    }

private:
    void destroy()
    {
        for (auto*& e : enc) { if (e != nullptr) opus_encoder_destroy (e); e = nullptr; }
        if (dec != nullptr) opus_decoder_destroy (dec);
        dec = nullptr;
        ready = false;
    }

    void updateTone (const CodecParams& p) noexcept
    {
        if (p.crunchDb != lastCrunchDb || p.crunchFreq != lastCrunchFreq || p.crunchQ != lastCrunchQ)
        {
            lastCrunchDb = p.crunchDb; lastCrunchFreq = p.crunchFreq; lastCrunchQ = p.crunchQ;
            for (int c = 0; c < 2; ++c)
            {
                pre[c].setPeak (p.crunchFreq, p.crunchQ, p.crunchDb, 48000.0f);
                post[c].setPeak (p.crunchFreq, p.crunchQ, -p.crunchDb, 48000.0f);
            }
        }

        const float cutoff = 150.0f * std::pow (20000.0f / 150.0f, clampf (p.noiseColor, 0.0f, 1.0f));
        noiseCoef = cutoff >= 19000.0f ? 1.0f : 1.0f - std::exp (-kTwoPi * cutoff / 48000.0f);
        noiseGain = 0.6f * std::min (10.0f, std::sqrt (1.0f / std::max (noiseCoef, 0.01f)));
    }

    void codeFrame (const CodecParams& p, int algo) noexcept
    {
        if (algo != activeAlgo)
        {
            opus_encoder_ctl (enc[algo], OPUS_RESET_STATE);
            activeAlgo = algo;
            lastBitrate = -1;
            lastBandwidth = -1;
        }

        OpusEncoder* e = enc[algo];

        const int bps = (int) clampf (p.bitrateKbps * 1000.0f, 1000.0f, 256000.0f);
        if (bps != lastBitrate)
        {
            opus_encoder_ctl (e, OPUS_SET_BITRATE (bps));
            lastBitrate = bps;
        }

        if (p.bandwidth != lastBandwidth)
        {
            static const int widths[6] = { OPUS_AUTO, OPUS_BANDWIDTH_NARROWBAND, OPUS_BANDWIDTH_MEDIUMBAND,
                                           OPUS_BANDWIDTH_WIDEBAND, OPUS_BANDWIDTH_SUPERWIDEBAND, OPUS_BANDWIDTH_FULLBAND };
            opus_encoder_ctl (e, OPUS_SET_BANDWIDTH (widths[std::clamp (p.bandwidth, 0, 5)]));
            lastBandwidth = p.bandwidth;
        }

        // ---- encode: this is the newest packet "on the wire"
        histHead = (histHead + 1) % kHistory;
        unsigned char* slot = history.data() + (size_t) histHead * kMaxPacket;
        const int bytes = (int) opus_encode_float (e, inBuf.data(), kFrame, slot, kMaxPacket);
        histLen[histHead] = bytes > 0 ? bytes : 0;
        histCount = std::min (histCount + 1, kHistory);
        lastPacketBytes.store (std::max (bytes, 0), std::memory_order_relaxed);

        // ---- decide this packet's fate
        float pDrop = clampf (p.drop, 0.0f, 1.0f);
        if (p.pattern == 1)
        {
            // "smooth": the connection quality drifts, so losses arrive in waves
            if (--driftCount <= 0) { driftCount = 8 + (int) (rng.uni() * 30.0f); driftTarget = rng.uni(); }
            drift += 0.08f * (driftTarget - drift);
            pDrop = clampf (pDrop * 2.2f * drift * drift, 0.0f, 1.0f);
        }

        int state = 0;
        const unsigned char* data = nullptr;
        int len = 0;

        if (pDrop > 0.0f && rng.uni() < pDrop)
        {
            if (p.pattern == 2 && lastGoodLen > 0) { data = lastGood.data(); len = lastGoodLen; state = 2; }
            else                                   { state = 1; }
        }
        else
        {
            int pick = histHead;
            if (p.disorder > 0.0005f && histCount > 2 && rng.uni() < p.disorder * 0.7f)
            {
                const int maxAge = 1 + (int) (clampf (p.disorder, 0.0f, 1.0f) * (float) (histCount - 2));
                const int age = 1 + (int) (rng.next() % (uint32_t) maxAge);
                pick = (histHead - age + kHistory) % kHistory;
                state = 3;
            }

            len = histLen[pick];
            if (len > 0)
            {
                data = history.data() + (size_t) pick * kMaxPacket;
                std::memcpy (lastGood.data(), data, (size_t) len);
                lastGoodLen = len;
            }
            else
                state = 1;
        }

        // ---- BENT Bit Flip: a copy of the packet with some payload bits flipped (the TOC byte is left alone)
        if (p.bitFlip > 0.0f && data != nullptr && len > 1)
        {
            const float x = clampf (p.bitFlip, 0.0f, 1.0f);
            if (brng.uni() < x)
            {
                std::memcpy (flipBuf.data(), data, (size_t) len);
                const int flips = 1 + (int) (x * x * 6.0f);
                for (int f = 0; f < flips; ++f)
                {
                    const uint32_t r = brng.next();
                    const int byte = 1 + (int) ((r >> 3) % (uint32_t) (len - 1));
                    flipBuf[(size_t) byte] ^= (unsigned char) (1u << (r & 7u));
                }
                data = flipBuf.data();
            }
        }

        // ---- decode (a null packet asks the decoder to conceal the gap)
        const int got = (int) opus_decode_float (dec, data, data != nullptr ? len : 0, outBuf.data(), kFrame, 0);
        if (got < kFrame)
            std::fill (outBuf.begin() + (size_t) std::max (got, 0) * 2, outBuf.end(), 0.0f);

        muteTarget = (state == 1 && ! p.conceal) ? 0.0f : 1.0f;

        if (reportTicker)
        {
            const int h = (tickerHead.load (std::memory_order_relaxed) + 1) % kTicker;
            ticker[h].store ((uint8_t) state, std::memory_order_relaxed);
            tickerHead.store (h, std::memory_order_relaxed);
        }
    }

    OpusEncoder* enc[2] = { nullptr, nullptr };
    OpusDecoder* dec = nullptr;
    bool ready = false, reportTicker = false;
    int lookahead[2] = { 0, 0 }, maxLookahead = 0;

    std::vector<float> inBuf, outBuf;
    std::vector<unsigned char> history, lastGood, flipBuf;
    int histLen[kHistory] = {};
    int fill = 0, histHead = 0, histCount = 0, lastGoodLen = 0;
    int lastBitrate = -1, lastBandwidth = -1, activeAlgo = -1;

    DelayLine pad[2];
    Biquad pre[2], post[2];
    float lastCrunchDb = -1.0f, lastCrunchFreq = 0.0f, lastCrunchQ = 0.0f;
    float muteGain = 1.0f, muteTarget = 1.0f;
    float env = 0.0f, noiseLp[2] = { 0.0f, 0.0f }, noiseCoef = 1.0f, noiseGain = 1.0f;
    float drift = 0.5f, driftTarget = 0.5f;
    int driftCount = 0;
    Rng rng;
    Rng brng;   // BENT only: never touches the stock sequence above
};

//==============================================================================
/** The full codec bay: main lane, the Regen loop (echoes that get re-encoded on every pass), rate adaption. */
class CodecStage
{
public:
    OpusLane main, regen;

    bool prepare (double sr, int complexity = 4)
    {
        sampleRate = (float) sr;
        factor = sr > 100000.0 ? 4 : (sr > 50000.0 ? 2 : 1);
        const bool ok = main.prepare (true, complexity) && regen.prepare (false, complexity);

        // low-pass used both ways when the host runs at 2x / 4x the codec clock
        taps = factor > 1 ? 32 * factor + 1 : 1;
        fir.assign ((size_t) taps, 1.0f);
        if (factor > 1)
        {
            const int M = (taps - 1) / 2;
            const double fc = 0.45 / (double) factor;
            double sum = 0.0;
            for (int i = 0; i < taps; ++i)
            {
                const double x = (double) (i - M);
                const double sinc = x == 0.0 ? 2.0 * fc : std::sin (2.0 * 3.14159265358979 * fc * x) / (3.14159265358979 * x);
                const double w = 0.42 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / (taps - 1)) + 0.08 * std::cos (4.0 * 3.14159265358979 * i / (taps - 1));
                fir[(size_t) i] = (float) (sinc * w);
                sum += sinc * w;
            }
            for (auto& h : fir) h = (float) (h / sum);
        }

        for (int c = 0; c < 2; ++c)
        {
            decim[c].prepare (taps + 8);
            interp[c].prepare (taps / factor + 8);
            echo[c].prepare ((int) (2.6 * 48000.0));
            clean[c].prepare (latency() + kMaxBlock + 16);
        }
        reset();
        return ok;
    }

    void reset()
    {
        main.reset();
        regen.reset();
        for (int c = 0; c < 2; ++c) { decim[c].clear(); interp[c].clear(); echo[c].clear(); clean[c].clear(); }
        phase = 0;
        echoDelay = 0.0f;
        regenWasActive = false;
    }

    bool isReady() const noexcept { return main.isReady() && regen.isReady(); }

    /** Delay through the stage in host samples. */
    int latency() const noexcept
    {
        return factor == 1 ? main.latency() : main.latency() * factor + (taps - 1);
    }

    /** In place. `blend` 0..1 crossfades between the (time-aligned) clean input and the coded signal. */
    void process (float* L, float* R, int numSamples, const CodecParams& p, const RegenParams& rg, float blendStart, float blendEnd) noexcept
    {
        if (! isReady()) return;
        const int lat = latency();

        for (int i = 0; i < numSamples; ++i)
        {
            clean[0].push (L[i]);
            clean[1].push (R[i]);
        }

        if (factor == 1)
        {
            processLow (L, R, numSamples, p, rg);
        }
        else
        {
            const int M = taps;
            for (int i = 0; i < numSamples; ++i)
            {
                decim[0].push (L[i]);
                decim[1].push (R[i]);

                if (phase == 0)
                {
                    float l = 0.0f, r = 0.0f;
                    for (int t = 0; t < M; ++t)
                    {
                        l += fir[(size_t) t] * decim[0].tap (t + 1);
                        r += fir[(size_t) t] * decim[1].tap (t + 1);
                    }
                    processLow (&l, &r, 1, p, rg);
                    interp[0].push (l);
                    interp[1].push (r);
                }

                float ol = 0.0f, orr = 0.0f;
                for (int t = phase, j = 1; t < M; t += factor, ++j)
                {
                    ol += fir[(size_t) t] * interp[0].tap (j);
                    orr += fir[(size_t) t] * interp[1].tap (j);
                }
                L[i] = ol * (float) factor;
                R[i] = orr * (float) factor;
                phase = (phase + 1) % factor;
            }
        }

        const float step = numSamples > 0 ? (blendEnd - blendStart) / (float) numSamples : 0.0f;
        float b = blendStart;
        for (int i = 0; i < numSamples; ++i)
        {
            const int d = lat + (numSamples - i);
            L[i] = lerp (clean[0].tap (d), L[i], b);
            R[i] = lerp (clean[1].tap (d), R[i], b);
            b += step;
        }
    }

private:
    /** Runs at the codec clock: main lane, then the Regen loop. */
    void processLow (float* L, float* R, int numSamples, const CodecParams& p, const RegenParams& rg) noexcept
    {
        main.process (L, R, numSamples, p);

        const bool active = rg.mix > 0.0005f;
        if (active && ! regenWasActive)
        {
            echo[0].clear();
            echo[1].clear();
            regen.reset();
        }
        regenWasActive = active;
        if (! active) return;

        CodecParams q = p;
        q.drop = 0.0f; q.disorder = 0.0f; q.crunchDb = 0.0f; q.noise = 0.0f; q.bitFlip = 0.0f;

        const float target = std::max ((float) kChunk + 2.0f, rg.timeSamples / (float) factor - (float) regen.latency());
        if (echoDelay < (float) kChunk + 2.0f) echoDelay = target;
        const float fb = clampf (rg.feedback, 0.0f, 0.98f);

        int done = 0;
        while (done < numSamples)
        {
            const int n = std::min (kChunk, numSamples - done);
            float el[kChunk], er[kChunk];

            for (int i = 0; i < n; ++i)
            {
                echoDelay += 0.0004f * (target - echoDelay);   // glides like tape when the time moves
                const float d = std::max (2.0f, echoDelay - (float) i);
                el[i] = echo[0].tapFrac (d);
                er[i] = echo[1].tapFrac (d);
            }

            regen.process (el, er, n, q);   // every trip round the loop costs another generation

            for (int i = 0; i < n; ++i)
            {
                echo[0].push (softClip (L[done + i] + fb * el[i]));
                echo[1].push (softClip (R[done + i] + fb * er[i]));
                L[done + i] += rg.mix * el[i];
                R[done + i] += rg.mix * er[i];
            }
            done += n;
        }
    }

    static constexpr int kChunk = 32;

public:
    /** Callers must not pass more than this many samples to process() at once. */
    static constexpr int kMaxBlock = 4096;

private:
    float sampleRate = 48000.0f;
    int factor = 1, taps = 1, phase = 0;
    std::vector<float> fir;
    DelayLine decim[2], interp[2], echo[2], clean[2];
    float echoDelay = 0.0f;
    bool regenWasActive = false;
};
} // namespace lh
