// The Lost Hertz - the BENT page (1.1.0): what a circuit bender did to the board.
//
// Eight appended parameters. BEND is the master: while it is down, nothing in this file runs and the output is
// bit-identical to 1.0.0 (tests/engine_test.cpp proves it). Every bend draws from its own random generator, so the
// stock path's random sequences never move. Nothing here allocates outside prepare().
//
//   BIT FLIP    bodge wire across two data lines of the frame RAM: random bits of the quantised spectrum flip
//               (16-bit fixed point relative to the frame peak, sign bit untouched, so loud but bounded), and with
//               the codec on, random bits of each Opus packet flip before it is decoded.
//   HEADER HIT  finger on the frame-sync pins: whole frames are muted or the previous frame repeats (a stutter).
//   WOUND       tape on the disc (Yasunao Tone's wounded CDs): error bursts that mute, repeat and jump the read
//               point back into the last 2 seconds.
//   SLED        the laser sled pushed by hand: the read point wanders behind "now" (scrubbing), with hiss and a
//               short smear at every push.
//   PRE-ECHO    the window-switch line tied low: phases are scattered across the analysis window, so the
//               quantisation smear arrives before the attack, as in an over-long transform window.
//   SWING       the MUTE pin lifted (Nic Collins' CD hack): short skip loops in a long-short pattern, a click at
//               every seam.
//   BINS        how the spectrum is wired back in: NORM (stock), FLIP (bin order bit-reversed inside each band),
//               MIRR (highs and lows swapped inside 0-8 kHz).
//
// The spectral bends live in SpectralEngine (they need its frames), the packet flips in CodecStage, SWING here.
#pragma once

#include "Util.h"

namespace lh
{
struct BendParams
{
    bool  on      = false;   // the BEND toggle
    float flip    = 0.0f;    // 0..1
    float header  = 0.0f;
    float wound   = 0.0f;
    float sled    = 0.0f;
    float preEcho = 0.0f;
    float swing   = 0.0f;
    int   bins    = 0;       // 0 NORM, 1 FLIP, 2 MIRR

    /** Any bend that changes what reaches the codec (Swing comes after it). */
    bool feedsCodec() const noexcept
    {
        return flip > 0.0f || header > 0.0f || wound > 0.0f || sled > 0.0f || preEcho > 0.0f || bins != 0;
    }
};

//==============================================================================
/** SWING: the lifted MUTE pin. Short skip loops (30-180 ms) of the wet signal, long-short, a click at each seam. */
class SkipLoop
{
public:
    void prepare (double sr)
    {
        sampleRate = (float) sr;
        size = 1;
        while (size < (int) (0.2 * sr) + 64) size <<= 1;
        mask = size - 1;
        ring[0].assign ((size_t) size, 0.0f);
        ring[1].assign ((size_t) size, 0.0f);
        rng.seed (0x5EA4C1A7u);
        reset();
    }

    /** Ends any loop. The ring is not cleared: it is refilled by the live signal within 0.2 s. */
    void reset() noexcept
    {
        looping = false;
        w = 0;
        filled = 0;
        frameCount = 0;
        phase = 0;
        repeatsLeft = 0;
        clickSign = 1.0f;
    }

    void process (float* L, float* R, int n, float amount) noexcept
    {
        if (amount <= 0.0f)
        {
            looping = false;
            return;
        }
        const float x = clampf (amount, 0.0f, 1.0f);
        constexpr float kClick = 0.125f;   // -18 dBFS, one sample: the "clave"

        for (int i = 0; i < n; ++i)
        {
            if (! looping)
            {
                ring[0][(size_t) w] = L[i];
                ring[1][(size_t) w] = R[i];
                w = (w + 1) & mask;
                if (filled < size) ++filled;

                // one roll of the dice per 256 samples (a "frame")
                if (++frameCount >= 256)
                {
                    frameCount = 0;
                    if (rng.uni() < x * 0.1f)
                    {
                        const int lenA = (int) ((0.030f + 0.150f * rng.uni()) * sampleRate);
                        if (lenA + 8 < filled)
                        {
                            const float ratio = 0.85f - 0.45f * x;   // long-short: the short loop is 85 % .. 40 % of the long
                            len[0] = lenA;
                            len[1] = std::max (32, (int) ((float) lenA * ratio));
                            start = (w - lenA) & mask;
                            which = 0;
                            phase = 0;
                            repeatsLeft = 2 + (int) (rng.next() % 7u);
                            looping = true;
                            L[i] += clickSign * kClick;
                            R[i] += clickSign * kClick;
                            clickSign = -clickSign;
                            continue;
                        }
                    }
                }
            }
            else
            {
                const size_t j = (size_t) ((start + phase) & mask);
                L[i] = ring[0][j];
                R[i] = ring[1][j];
                if (++phase >= len[which])
                {
                    phase = 0;
                    which ^= 1;
                    L[i] += clickSign * kClick;
                    R[i] += clickSign * kClick;
                    clickSign = -clickSign;
                    if (--repeatsLeft <= 0)
                        looping = false;
                }
            }
        }
    }

private:
    std::vector<float> ring[2];
    float sampleRate = 44100.0f;
    int size = 0, mask = 0, w = 0, filled = 0, frameCount = 0;
    bool looping = false;
    int start = 0, phase = 0, which = 0, repeatsLeft = 0;
    int len[2] = { 0, 0 };
    float clickSign = 1.0f;
    Rng rng;
};
} // namespace lh
