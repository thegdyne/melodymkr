#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

// Not called Strings.h: a Mac takes that for the system's own strings.h, and nothing builds.
//
// Gut and Steel: plucked strings. Fence Wire, sketch 15 (handoff/sketch.html), at the settings MelodyMKR plays it with, but for
// the three dials each has on the panel.
//
// A Karplus string whose loop is one cycle of the note, 1024 steps long, read by a clock that sets the pitch. Every time round (hop), the
// loop is taken apart into its harmonics by an FFT, each harmonic is changed a little, and it is put back. Between hops the sound
// crosses from the loop as it was to the loop as it is now, so nothing clicks.
//
// Gut's losses are from measurements: Woodhouse and Lynch-Aird, Choosing Strings for Plucked Musical Instruments (2019). Its box: air
// near 100 Hz and top near 230 (Richardson and others). The uneven box in a vibrato: Henry (McGill, 2021), Maher and Beauchamp (1990).
namespace capsule
{
class Strings
{
public:
    static constexpr std::size_t blockSize = 128;
    using Block = std::array<double, blockSize>;

    // What is on the panel. They start where the two were liked by ear.
    struct Dials
    {
        double finger = 0.5;   // Gut: soft flesh at 0, a nail near the bridge at 1
        double body = 0.5;     // Gut: how much of the wooden box is heard
        double gutRing = 9.0;
        double place = 0.2;    // Steel: where it is plucked, in parts of its length
        double lean = -0.35;   // Steel: which harmonics fade first, the high ones below 0 and the low ones above
        double steelRing = 9.0;
    };

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        for (std::size_t i = 0; i < size / 2; ++i)
        {
            const auto turn = tau * static_cast<double> (i) / static_cast<double> (size);
            cosines[i] = std::cos (turn);
            sines[i] = std::sin (turn);
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            swaps[i] = 0;
            for (std::size_t b = 1; b < size; b *= 2)
                if ((i & b) != 0)
                    swaps[i] |= size / 2 / b;
        }
        auto chance = std::uint32_t { 5150 };
        for (std::size_t i = 0; i < grains.size(); ++i)
        {
            chance = chance * 1664525u + 1013904223u;
            grains[i] = ((i & 1) != 0 ? 1.0 : -1.0) * (0.4 + 0.6 * static_cast<double> (chance) / 4294967296.0);
        }
        constexpr std::array<double, wireCount> pans { -0.45, 0.15, -0.15, 0.45 };
        for (std::size_t i = 0; i < wireCount; ++i)
        {
            wires[i] = {};
            wires[i].left = std::cos ((pans[i] + 1.0) * pi / 4.0);
            wires[i].right = std::sin ((pans[i] + 1.0) * pi / 4.0);
        }
        for (std::size_t i = 0; i < box.size(); ++i)
        {
            const auto& [hz, lasts, much, side] = boxes[i];
            auto& m = box[i];
            m = {};
            m.cosine = std::cos (tau * hz / rate);
            m.sine = std::sin (tau * hz / rate);
            m.keep = std::pow (10.0, -3.0 / (lasts * rate));
            m.much = much;
            m.left = std::sqrt (0.5 - side / 2.0);
            m.right = std::sqrt (0.5 + side / 2.0);
        }
        seed = firstSeed;
        own = 8128;
        next = 0;
        hushing = 0.0;
        isStopping = wasStopping = false;
    }

    // Steel or gut, for the notes from now on. One that is ringing stays as it is.
    void choose (bool steel) noexcept { isSteel = steel; }
    // From the next block. How a note is plucked is heard from the next note, and the rest at once. isShort: no note rings longer
    // than 1.3 s, while Hold pulses, or there is no pulse in it.
    void set (const Dials& to, bool isShort) noexcept
    {
        if (std::abs (to.body - dials.body) > 1e-9)
            for (auto& w : wires)
                w.bodyAt = 0.0;   // worked out again
        dials = to;
        if (isShort)
        {
            dials.gutRing = std::min (1.3, dials.gutRing);
            dials.steelRing = std::min (1.3, dials.steelRing);
        }
    }

    // A note takes the next wire, so the ones before it ring on. If that wire is still ringing it is stopped first, in 3 ms.
    void strike (int midi, double force) noexcept
    {
        auto& w = wires[next];
        next = (next + 1) % wireCount;
        w.waits = true;
        w.nextMidi = static_cast<double> (midi);
        w.nextForce = std::floor (999.0 * force + 0.5) / 999.0;
    }
    // A hand laid on the strings, from the next block.
    void hush() noexcept { isStopping = true; }

    // Adds nothing: gives what the strings sound like now.
    void process (Block& left, Block& right) noexcept
    {
        left.fill (0.0);
        right.fill (0.0);
        if (isStopping && ! wasStopping)
            stop();
        wasStopping = isStopping;
        isStopping = false;
        for (auto& w : wires)
            run (w, left, right);
        ringBox (left, right);
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            left[i] = ceiling (1.25 * left[i]);
            right[i] = ceiling (1.25 * right[i]);
        }
    }

private:
    static constexpr std::size_t size = 1024, top = 320, wireCount = 4;
    static constexpr double pi = std::numbers::pi, tau = 2.0 * std::numbers::pi;
    static constexpr double gutLean = 0.35, vibrato = 0.25, stopSeconds = 0.35, scrapePlace = 0.2;
    static constexpr std::uint32_t firstSeed = 2300221244u;   // where the sketch's chances have got to once it has warmed up
    // Gut: how each harmonic dies, h times the note: a steady loss into the box, air (the square root of h), and loss inside the string
    // itself (h cubed), which is small until it is suddenly everything.
    static constexpr double gutSteady = 1.0, gutAir = 0.27, gutInside = 0.001, gutPlace = 0.2, gutSoft = 1000.0, gutHard = 3600.0, gutScrape = 0.3, gutPull = 0.006;
    // A second set of the same harmonics, a little sharp: a string moves two ways at once, and that is why a real one shimmers.
    static constexpr double twinCents = 0.4, twinPart = 0.1;
    // How many dB a dial takes off or adds at 0, 25, 50, 75 and 100% of its travel, so that turning it changes the sound and not the
    // volume. The sketch's, measured there.
    using Trim = std::array<double, 5>;
    static constexpr Trim fingerTrim { 1.21, 0.32, 0.0, -0.16, -0.1 }, bodyTrim { 0.75, 0.39, 0.0, -1.88, -3.43 }, placeTrim { -1.06, -0.15, 0.24, 0.3, 0.58 };
    static double trimAt (const Trim& trim, double x) noexcept
    {
        const auto at = std::clamp (4.0 * x, 0.0, 3.9999);
        const auto i = static_cast<std::size_t> (at);
        return trim[i] + (trim[i + 1] - trim[i]) * (at - static_cast<double> (i));
    }
    static double placeAt (double place) noexcept { return trimAt (placeTrim, (place - 0.04) / 0.46); }
    struct Bump
    {
        double hz, wide, much;
    };
    static constexpr std::array<Bump, 4> body { Bump { 100, 30, 0.35 }, Bump { 230, 60, 0.7 }, Bump { 420, 120, 0.45 }, Bump { 900, 500, 0.4 } };
    // The knock on Gut's wooden box: low, and over so soon that it has no note of its own. Hz, seconds, how loud, where between the sides.
    struct Knock
    {
        double hz, lasts, much, side;
    };
    static constexpr std::array<Knock, 5> boxes { Knock { 100, 0.4, 0.075, -0.1 }, Knock { 230, 0.2, 0.075, 0.15 }, Knock { 415, 0.12, 0.05, -0.2 }, Knock { 620, 0.08, 0.035, 0.2 }, Knock { 870, 0.05, 0.025, -0.1 } };

    using Loop = std::array<double, size>;
    using Harmonics = std::array<double, top + 1>;

    struct Wire
    {
        Loop was {}, now {}, fresh {};   // the loop before and after the last hop, and what has touched it since
        Harmonics re {}, im {}, re2 {}, im2 {}, body {};
        double at = 0.0, hz = 0.0, base = 0.0, pull = 0.0, bodyAt = 0.0, middle = 0.0, bend = 0.0;
        double left = 0.7, right = 0.7, since = 0.0, peak = 0.0, level = 0.0, hit = 0.0, rocks = 0.0, turned = 0.0, held = 1.0, speed = 5.0;
        double scrapeGain = 0.0, midi = 60.0, nextMidi = 60.0, nextForce = 0.0;
        int pass = 0, passes = 1, scrape = 0, scrapeFor = 1;
        bool steel = false, isTouched = false, isAsleep = true, hand = false, waits = false;
    };
    struct Metal
    {
        double cosine = 1.0, sine = 0.0, keep = 0.0, much = 0.0, re = 0.0, im = 0.0, coming = 0.0, left = 0.7, right = 0.7;
    };

    double chance() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<double> (seed) / 4294967296.0;
    }
    static std::size_t place (long i) noexcept { return static_cast<std::size_t> (i) & (size - 1); }
    static int highest (double hz) noexcept { return std::min (static_cast<int> (top), static_cast<int> (std::floor (16500.0 / hz))); }
    static double ceiling (double x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.7 ? x : std::copysign (0.7 + 0.28 * std::tanh ((a - 0.7) / 0.28), x);
    }

    void fft (bool back) noexcept
    {
        for (std::size_t i = 0; i < size; ++i)
            if (swaps[i] > i)
            {
                std::swap (xr[i], xr[swaps[i]]);
                std::swap (xi[i], xi[swaps[i]]);
            }
        for (std::size_t half = 1; half < size; half *= 2)
        {
            const auto stride = size / 2 / half;
            for (std::size_t start = 0; start < size; start += 2 * half)
                for (std::size_t k = 0; k < half; ++k)
                {
                    const auto wr = cosines[k * stride], wi = back ? sines[k * stride] : -sines[k * stride];
                    const auto a = start + k, b = a + half;
                    const auto x = xr[b] * wr - xi[b] * wi, y = xi[b] * wr + xr[b] * wi;
                    xr[b] = xr[a] - x;
                    xi[b] = xi[a] - y;
                    xr[a] += x;
                    xi[a] += y;
                }
        }
    }

    // One touch of the plectrum: a bump on the wire, and the same upside down as far away as the plectrum is from the end.
    static void tick (Wire& w, double v, double where, int wide) noexcept
    {
        const auto off = static_cast<long> (std::floor (where * static_cast<double> (size) + 0.5)), begin = static_cast<long> (std::ceil (w.at));
        for (int i = 0; i < wide; ++i)
        {
            const auto h = v * (0.5 - 0.5 * std::cos (tau * (i + 0.5) / wide));
            const auto a = place (begin + i);
            w.fresh[a] += h;
            w.fresh[place (static_cast<long> (a) + off)] -= h;
        }
        w.isTouched = true;
    }

    // Steel: the wire pulled into a corner at the plectrum and let go, then the plectrum's own scrape.
    void pluckSteel (Wire& w, double force, double pick) noexcept
    {
        constexpr auto half = static_cast<double> (size) / 2.0;
        const auto corner = std::max (8.0, dials.place * half), high = 0.42 * force * (1.0 - 0.45 * pick);
        const auto begin = static_cast<long> (std::ceil (w.at));
        for (std::size_t i = 0; i < size; ++i)
        {
            const auto side = i < size / 2 ? 1.0 : -1.0, x = static_cast<double> (i < size / 2 ? i : size - i);
            w.fresh[place (begin + static_cast<long> (i))] += side * high * (x < corner ? x / corner : (half - x) / (half - corner));
        }
        w.isTouched = true;
        w.scrapeFor = static_cast<int> (std::floor (rate * (0.004 + 0.32 * pick * pick) + 0.5));
        w.scrape = w.scrapeFor;
        w.scrapeGain = force * (0.12 + 0.5 * pick);
    }

    // Gut's pluck is made from its harmonics, so it is as bright as it was hit hard and never quite the same twice.
    void pluckGut (Wire& w, double force) noexcept
    {
        const auto count = highest (w.hz);
        const auto begin = static_cast<long> (std::ceil (w.at));
        const auto finger = dials.finger - 0.5, level = std::pow (10.0, (trimAt (fingerTrim, dials.finger) + trimAt (bodyTrim, dials.body)) / 20.0);
        const auto where = std::max (0.04, gutPlace * std::pow (2.0, -1.6 * finger) + 0.05 * (chance() - 0.5));
        const auto edge = gutSoft * std::pow (2.0, 5.0 * finger) * std::pow (gutHard / gutSoft, force) * (0.92 + 0.16 * chance());
        xr.fill (0.0);
        xi.fill (0.0);
        auto sum = 1e-9;
        for (int k = 1; k <= count; ++k)
        {
            const auto x = k * w.hz / edge, much = std::sin (pi * k * where) / k / (1.0 + x * x);
            xi[static_cast<std::size_t> (k)] = -much;   // a sine each, so it starts from nothing
            sum += much * much;
        }
        fft (true);
        const auto high = 0.3 * level * (0.25 + 0.75 * force) * (0.95 + 0.1 * chance()) / std::sqrt (sum);
        for (std::size_t i = 0; i < size; ++i)
            w.fresh[place (begin + static_cast<long> (i))] += high * xr[i];
        w.isTouched = true;
        w.scrapeFor = w.scrape = static_cast<int> (std::floor (rate * (0.003 + 0.006 * force) + 0.5));
        w.scrapeGain = gutScrape * std::pow (2.0, 3.2 * finger) * level * force * 0.5;
        w.pull = gutPull * force;
        for (auto& m : box)
            m.coming += 2.0 * dials.body * level * m.much * (0.1 + 0.9 * force) * (0.85 + 0.3 * chance());
    }

    // How long a note takes to fall 60 dB. Gut is short to begin with, so past 5 s it reaches further.
    double ringOf (const Wire& w) const noexcept
    {
        const auto ring = w.steel ? dials.steelRing : dials.gutRing;
        return std::max (0.05, ring) * (w.steel ? 1.0 : 0.42 * std::pow (147.0 / w.hz, 0.35) * std::pow (std::max (1.0, ring / 5.0), 0.65));
    }

    // Vibrato, on the newest note only. It starts a moment after the pluck and swells, so quick notes get less and long ones bloom.
    double rock (Wire& w, double seconds) const noexcept
    {
        w.since += seconds;
        w.peak = std::max (w.peak, w.level);
        const auto t = std::clamp ((w.since - 0.12) / 0.5, 0.0, 1.0), swell = t * t * (3.0 - 2.0 * t);
        const auto left = w.peak > 0.0 ? std::min ({ 1.0, 60.0 * w.level / w.peak, 60.0 * std::pow (10.0, -3.0 * w.since / ringOf (w)) }) : 0.0;
        const auto want = w.hand ? vibrato * (w.steel ? 0.5 : 1.0) * swell * left * (0.6 + 0.4 * w.hit) : 0.0;
        w.rocks += (want - w.rocks) * (1.0 - std::exp (-seconds / 0.08));
        if (w.rocks < 0.001)
        {
            w.rocks = w.turned = 0.0;
            return 0.0;
        }
        w.turned = std::fmod (w.turned + seconds * w.speed, 1.0);
        return 15.0 * w.rocks * std::sin (tau * w.turned);
    }
    // The uneven box: a real one answers every frequency differently, so as the pitch moves no harmonic sits still. In dB.
    double grain (double hz) const noexcept
    {
        const auto x = 1200.0 * std::log2 (hz / 40.0) / 45.0, whole = std::floor (x), f = x - whole;
        const auto i = static_cast<long> (whole);
        const auto a = grains[static_cast<std::size_t> (i & 255)], b = grains[static_cast<std::size_t> ((i + 1) & 255)];
        return 8.0 * (a + (b - a) * f * f * (3.0 - 2.0 * f));
    }

    // What the FFT does to a wire each time round.
    void hop (Wire& w) noexcept
    {
        const auto count = static_cast<std::size_t> (highest (w.hz));
        const auto dt = w.passes / w.hz, twin = w.steel ? 0.0 : twinPart;
        if (w.isTouched)
        {
            for (std::size_t i = 0; i < size; ++i)
            {
                xr[i] = w.fresh[i];
                xi[i] = 0.0;
                w.was[i] = w.now[i] + w.fresh[i];
                w.fresh[i] = 0.0;
            }
            fft (false);
            constexpr auto scale = 2.0 / static_cast<double> (size);
            for (std::size_t k = 1; k <= count; ++k)
            {
                w.re[k] += (1.0 - twin) * scale * xr[k];
                w.im[k] += (1.0 - twin) * scale * xi[k];
                w.re2[k] += twin * scale * xr[k];
                w.im2[k] += twin * scale * xi[k];
            }
            w.isTouched = w.isAsleep = false;
        }
        else
            w.was = w.now;
        if (w.isAsleep)
            return;

        const auto base = 6.91 * dt / ringOf (w), apart = std::pow (2.0, twinCents / 1200.0) - 1.0;
        const auto steelTop = 6.0 * std::max (0.0, -dials.lean) * std::pow (w.hz / 1500.0, 1.3), low = w.steel ? std::max (0.0, dials.lean) : 0.0;
        auto climbing = 0.0;   // leaning up, what a low harmonic loses goes to the next one above, so the note climbs instead of only fading
        for (std::size_t k = 1; k <= count; ++k)
        {
            const auto h = static_cast<double> (k);
            auto gain = w.steel ? std::exp (-base * (1.0 + steelTop * std::pow (h, 1.3) + 9.0 * low * std::min (1.0, h / 2.5) / (1.0 + std::pow (h / 7.0, 3.0))))
                                : std::exp (-base * (gutSteady + gutAir * std::sqrt (h) + gutInside * (0.3 + 2.0 * gutLean) * h * h * h));
            if (low > 0.0)
            {
                const auto has = std::sqrt (w.re[k] * w.re[k] + w.im[k] * w.im[k]) + 1e-12, power = has * has;
                const auto grown = std::sqrt (power * gain * gain + climbing) / has;
                climbing = 0.94 * low * std::max (0.0, (power + climbing) * (1.0 - gain * gain));
                gain = std::min (grown, 1e6);
            }
            const auto now = std::sqrt (w.re[k] * w.re[k] + w.im[k] * w.im[k]) * gain, most = 0.42 / std::sqrt (h);
            if (now > most)
                gain *= (most + (now - most) * 0.5) / now;   // one that is fed all the time stops here
            w.re[k] *= gain;
            w.im[k] *= gain;
            if (! w.steel)   // the twin: the same changes, a little sharp
            {
                const auto kept = std::min (1.0, gain), far = tau * dt * h * w.hz * apart;
                const auto c = std::cos (far) * kept, s = std::sin (far) * kept, r = w.re2[k];
                w.re2[k] = r * c - w.im2[k] * s;
                w.im2[k] = r * s + w.im2[k] * c;
            }
        }
        for (auto k = count + 1; k <= top; ++k)
            w.re[k] = w.im[k] = w.re2[k] = w.im2[k] = 0.0;
        build (w, count);
    }

    void build (Wire& w, std::size_t count) noexcept
    {
        xr.fill (0.0);
        xi.fill (0.0);
        if (w.steel)
            for (std::size_t k = 1; k <= count; ++k)
            {
                xr[k] = w.re[k];
                xi[k] = w.im[k];
            }
        else
        {
            // The body is heard, but never goes round again.
            if (std::abs (w.hz / (w.bodyAt > 0.0 ? w.bodyAt : 1.0) - 1.0) > 0.002)
            {
                w.bodyAt = w.hz;
                const auto much = 2.0 * dials.body;
                for (std::size_t k = 1; k <= count; ++k)
                {
                    auto g = 0.6 + 0.5 * std::max (0.0, 1.0 - much);
                    for (const auto& bump : body)
                    {
                        const auto x = (static_cast<double> (k) * w.hz - bump.hz) / bump.wide;
                        g += much * bump.much / (1.0 + x * x);
                    }
                    w.body[k] = g;
                }
            }
            for (std::size_t k = 1; k <= count; ++k)
            {
                xr[k] = (w.re[k] + w.re2[k]) * w.body[k];
                xi[k] = (w.im[k] + w.im2[k]) * w.body[k];
            }
        }
        if (w.bend != 0.0)   // the uneven box: heard, and never goes round again
        {
            const auto bent = std::pow (2.0, w.bend / 1200.0);
            for (std::size_t k = 1; k <= count; ++k)
            {
                const auto at = static_cast<double> (k) * w.middle;
                const auto by = std::pow (10.0, (grain (at * bent) - grain (at)) * (k == 1 ? 0.5 : 1.0) / 20.0);
                xr[k] *= by;
                xi[k] *= by;
            }
        }
        fft (true);   // the real part is the wire
        auto most = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            w.now[i] = xr[i];
            most = std::max (most, std::abs (xr[i]));
        }
        w.level = most;
        if (most < 2e-6)
        {
            w.isAsleep = true;
            silence (w);
        }
    }
    static void silence (Wire& w) noexcept
    {
        w.re.fill (0.0);
        w.im.fill (0.0);
        w.re2.fill (0.0);
        w.im2.fill (0.0);
        w.now.fill (0.0);
    }

    // Between the steps of a loop: a curve through the four nearest.
    static double read (const Loop& t, std::size_t i, double f) noexcept
    {
        const auto a = t[(i - 1) & (size - 1)], b = t[i], d = t[(i + 1) & (size - 1)], e = t[(i + 2) & (size - 1)];
        return b + 0.5 * f * (d - a + f * (2.0 * a - 5.0 * b + 4.0 * d - e + f * (3.0 * (b - d) + e - a)));
    }

    void stop() noexcept
    {
        hushing = stopSeconds;
        for (auto& w : wires)
            if (! w.isAsleep)
                w.held = std::min (w.held, 0.9999);
    }

    void run (Wire& w, Block& left, Block& right) noexcept
    {
        const auto seconds = static_cast<double> (blockSize) / rate;
        const auto stopping = w.waits && ! w.isAsleep;
        if (w.waits && w.isAsleep)
        {
            w.was.fill (0.0);
            w.fresh.fill (0.0);
            silence (w);
            w.midi = w.nextMidi;
            w.hz = w.base = w.pull = w.bodyAt = w.at = 0.0;
            w.pass = 0;
            w.steel = isSteel;
        }
        const auto want = std::clamp (440.0 * std::pow (2.0, (w.midi - 69.0) / 12.0), 30.0, 1500.0);
        w.base = w.base > 0.0 ? w.base + (want - w.base) * 0.25 : want;
        w.pull *= 0.95;
        w.hz = w.base * (1.0 + w.pull);
        const auto cents = rock (w, seconds);
        w.middle = w.hz;
        w.bend = cents;
        if (cents != 0.0)
            w.hz *= std::pow (2.0, cents / 1200.0);
        if (w.waits && ! stopping)
        {
            if (w.steel)
                pluckSteel (w, (0.25 + 0.75 * w.nextForce) * std::pow (10.0, (placeAt (dials.place) - placeAt (Dials {}.place)) / 20.0), 0.05 + 0.1 * w.nextForce);
            else
                pluckGut (w, w.nextForce);
            own = own * 1664525u + 1013904223u;   // its own chance, so it doesn't use up the plucks'
            for (auto& other : wires)
                other.hand = &other == &w;
            w.held = 1.0;
            w.since = w.peak = w.rocks = w.turned = 0.0;
            w.hit = w.nextForce;
            w.speed = 4.7 + 0.7 * static_cast<double> (own) / 4294967296.0;
            w.waits = false;
        }
        if (w.isAsleep && ! w.isTouched)
        {
            w.level = 0.0;
            return;
        }

        constexpr auto steps = static_cast<double> (size);
        const auto wide = std::max (3, static_cast<int> (std::floor (0.00016 * w.hz * steps + 0.5)));
        const auto step = w.hz * steps / rate;
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            const auto slip = 0.09 * (chance() - 0.5);
            // Velvet noise: single touches at random moments, each at its own strength and never quite at the same place.
            if (w.scrape > 0)
            {
                const auto still = static_cast<double> (w.scrape--) / w.scrapeFor;
                if (chance() < 2600.0 / rate)
                    tick (w, w.scrapeGain * still * (chance() - 0.5), (w.steel ? dials.place : scrapePlace) + slip, wide);
            }
            const auto cell = static_cast<std::size_t> (w.at);
            const auto f = w.at - static_cast<double> (cell), across = (w.pass + w.at / steps) / w.passes;
            const auto a = read (w.was, cell, f), b = read (w.now, cell, f);
            auto y = a + (b - a) * across + w.fresh[cell] * (1.0 - f) + w.fresh[(cell + 1) & (size - 1)] * f;
            if (stopping)
                y *= 1.0 - static_cast<double> (i + 1) / static_cast<double> (blockSize);
            if (w.held < 1.0)
            {
                w.held = std::max (0.0, w.held - 1.0 / (stopSeconds * rate));
                y *= w.held * w.held;
            }
            left[i] += y * w.left;
            right[i] += y * w.right;
            w.at += step;
            if (w.at >= steps)
            {
                w.at -= steps;
                if (++w.pass >= w.passes)
                {
                    w.pass = 0;
                    w.passes = std::max (1, static_cast<int> (std::ceil (w.hz / 480.0)));
                    hop (w);
                }
            }
        }
        if (stopping)
        {
            w.isAsleep = true;
            w.isTouched = false;
            w.scrape = 0;
        }
        if (w.held <= 0.0)
        {
            w.was.fill (0.0);
            w.fresh.fill (0.0);
            silence (w);
            w.isAsleep = true;
            w.isTouched = false;
            w.scrape = 0;
            w.level = w.rocks = 0.0;
            w.held = 1.0;
        }
    }

    void ringBox (Block& left, Block& right) noexcept
    {
        const auto seconds = static_cast<double> (blockSize) / rate, hushed = hushing > 0.0 ? std::exp (-seconds / 0.05) : 1.0;
        hushing = std::max (0.0, hushing - seconds);
        for (auto& m : box)
        {
            m.re *= hushed;
            m.im *= hushed;
            m.coming *= hushed;
            if (m.coming < 1e-7 && std::abs (m.re) + std::abs (m.im) < 1e-6)
                continue;
            for (std::size_t i = 0; i < blockSize; ++i)
            {
                // Pushed along the way it is already swinging, or the push would cancel itself.
                const auto comes = m.coming * 0.012, length = std::sqrt (m.re * m.re + m.im * m.im);
                m.coming -= comes;
                const auto grow = length > 1e-9 ? m.keep + comes / length : 0.0;
                const auto re = length > 1e-9 ? m.re * grow : comes, im = m.im * grow;
                m.re = re * m.cosine - im * m.sine;
                m.im = re * m.sine + im * m.cosine;
                left[i] += m.im * m.left;
                right[i] += m.im * m.right;
            }
        }
    }

    double rate = 48000.0, hushing = 0.0;
    Dials dials;
    std::array<Wire, wireCount> wires {};
    std::array<Metal, boxes.size()> box {};
    std::array<double, size / 2> cosines {}, sines {};
    std::array<std::size_t, size> swaps {};
    std::array<double, 256> grains {};
    Loop xr {}, xi {};
    std::uint32_t seed = firstSeed, own = 8128;
    std::size_t next = 0;
    bool isSteel = false, isStopping = false, wasStopping = false;
};
}
