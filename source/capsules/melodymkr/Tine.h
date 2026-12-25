#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

// Tine and String: struck metal in front of a magnet, as in an electric piano, and the same pickup in front of a plucked steel
// string. Sketch 2 of Tine (handoff/sketch.html), at the settings MelodyMKR plays it with, but for the
// three dials each has on the panel.
//
// CREDIT: the approach, and the figures marked NE, are from NACHTEULE by swtdr34mz (@errorkit),
// https://github.com/swtdr34mz-afk/NACHTEULE, GPL-3.0-or-later, Copyright (C) 2026 swtdr34mz. It was tuned against jRhodes3d by
// Jeff Learman (CC BY 4.0). The code here is written afresh.
namespace capsule
{
class Tine
{
public:
    static constexpr std::size_t blockSize = 128, voiceCount = 8;
    using Block = std::array<double, blockSize>;

    // What is on the panel. They start where the two were liked by ear.
    struct Dials
    {
        double voicing = 0.4;    // where the metal rests: off to one side at 0, straight in front of the magnet at 1
        double distance = 0.0;   // -1 far from the magnet, 1 close
        double bell = 0.4;       // the tine's chime
        double ring = 1.0;       // the string: how many times as long it rings, and how much more slowly it is let go
    };
    // From the next block. Bell is heard from the next note, and the rest at once.
    void set (const Dials& forTine, const Dials& forString) noexcept { dials = { forTine, forString }; }

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        fast = rate * over;
        voices = {};
    }

    // force: 0 to 1. wire: the string, not the tine.
    void strike (std::size_t slot, int midi, double force, bool wire) noexcept
    {
        auto& v = voices[slot % voiceCount];
        const auto strength = std::round (999.0 * force) / 999.0;
        const auto m = static_cast<double> (midi);
        v.midi = m;
        v.hz = 440.0 * std::pow (2.0, (m - 69.0) / 12.0);
        v.wire = wire;
        if (wire)
            stringPartials (v, m);
        else
        {
            const auto bell = dials[0].bell;
            tinePartials (v, m, midi, bell * 6.0 * std::max (1.0, std::pow (bell / 0.4, 0.7)) * (0.12 + 0.88 * strength), 1.0 / (1.0 + 2.5 * std::max (0.0, bell - 0.4)));
        }
        const auto hard = (wire ? 1.1 : 1.0) * table (keys, hardest, m), soft = table (keys, softest, m);
        const auto swing = soft * std::pow (hard / soft, std::pow (strength, wire ? 0.8 : 0.5));
        v.swing = soft * std::pow (hard / soft, 0.55);
        v.leap = v.isOn ? v.was : 0.0;   // one that is still ringing fades out under the new note
        v.pickup.clear();
        v.isHeld = v.isOn = true;
        v.damp = 0.0;
        // The hammer: a push that rises and falls, shorter the harder it is hit. Its size is set so that the note itself swings as
        // far as it should.
        v.hitLong = std::max (6, static_cast<int> (std::floor (fast * (wire ? 0.0009 : table (touchKeys, touches, m) / v.hz) * (1.35 - 0.35 * strength) + 0.5)));
        auto a = 0.0, b = 0.0;
        const auto w = tau * v.hz / fast;
        for (int i = 0; i < v.hitLong; ++i)
        {
            const auto f = std::sin (pi * (i + 0.5) / v.hitLong);
            a += f * std::cos (w * i);
            b += f * std::sin (w * i);
        }
        v.push = swing * fast / std::sqrt (a * a + b * b) / (wire ? 1.0 : 0.9);
        v.hit = v.hitLong;
        // The ear hears the high ones loudest.
        v.trim = (wire ? 0.6 : 1.0) * std::pow (10.0, -(0.5 * std::max (0.0, m - 66.0) - 0.08 * std::max (0.0, 57.0 - m)) / 20.0);
    }
    void release (std::size_t slot) noexcept { voices[slot % voiceCount].isHeld = false; }
    void releaseAll() noexcept
    {
        for (auto& v : voices)
            v.isHeld = false;
    }

    // Mono: it is the same on both sides.
    void process (Block& out) noexcept
    {
        out.fill (0.0);
        for (auto& v : voices)
        {
            if (! v.isOn)
                continue;
            v.damp += ((v.isHeld ? 0.0 : 1.0) - v.damp) * (1.0 - std::exp (-static_cast<double> (blockSize) / rate / 0.012));
            const auto& dial = dials[v.wire ? 1 : 0];
            const auto ring = v.wire ? dial.ring : 1.0;
            v.run (fast, 1.0 / (1.0 / ring + 14.0 * v.damp * std::pow (2.0, (v.midi - 60.0) / 30.0) / (ring * ring)));
            v.pickup.run (fast, restOf (dial.voicing, v.wire), nearOf (dial.distance, v.wire), v.hz, v.swing);
            const auto fades = std::exp (-1.0 / (0.002 * rate));
            auto most = 0.0;
            for (auto& sample : out)
            {
                auto x = 0.0, y = 0.0;
                for (int o = 0; o < over; ++o)
                {
                    x = v.move (v.hit > 0 ? v.push * std::sin (pi * (v.hit-- - 0.5) / v.hitLong) : 0.0);
                    y = v.pickup.tick (x);
                }
                v.was = v.trim * y + v.leap;
                v.leap *= fades;
                sample += v.was;
                most = std::max (most, std::abs (x));
            }
            if (most < 1e-5 && v.hit <= 0)
                v.isOn = false;
        }
        for (auto& sample : out)
            sample = ceiling (1.1 * sample);
    }

private:
    static constexpr int over = 4;   // the pickup bends the wave, which makes new overtones, so it is worked out at four times the rate
    static constexpr double pi = std::numbers::pi, tau = 2.0 * std::numbers::pi;

    // What Voicing and Distance do. A string brings overtones of its own, so a little goes a long way. A tine is nearly pure and has only
    // what the pickup makes, so its dials reach further at the top. Both pass through 0.38 at 40%, where a real one's rests.
    static double restOf (double voicing, bool wire) noexcept
    {
        return wire ? 0.62 - 0.6 * voicing : voicing < 0.4 ? 0.5 - 0.3 * voicing : 0.38 * (1.0 - (voicing - 0.4) / 0.6);
    }
    static double nearOf (double distance, bool wire) noexcept { return std::pow (wire ? 1.9 : distance > 0.0 ? 3.8 : 2.4, distance); }
    static constexpr std::size_t mostPartials = 22;

    // ===== A magnet and a coil =====
    // The magnet's pull is strongest straight in front of it and falls away on both sides, so as the metal swings past the pull
    // rises and falls. The coil hears only how fast the pull is changing. Small swings stay pure, big ones growl.
    // Distances are in parts of the gap between the magnet and the metal.
    class Pickup
    {
    public:
        void clear() noexcept { isMade = hasLast = false; }
        // newRest, newNear: where the metal rests, in parts of the gap, and how many times nearer than usual the magnet is.
        void run (double fastRate, double newRest, double newNear, double hz, double swing) noexcept
        {
            ease = 1.0 - std::exp (-1.0 / (0.02 * fastRate));
            if (isMade && std::abs (newRest - restTo) < 1e-9 && std::abs (newNear - nearTo) < 1e-9)
                return;
            restTo = newRest;
            nearTo = newNear;
            // The coil itself: dull above 5.2 kHz (NE).
            const auto w = tau * 5200.0 / fastRate, al = std::sin (w) / 1.6, a0 = 1.0 + al, k = (1.0 - std::cos (w)) / 2.0 / a0;
            f = { k, 2.0 * k, k, -2.0 * std::cos (w) / a0, (1.0 - al) / a0 };
            // As loud for any note's middling swing.
            auto sum = 0.0, was = pull (-restTo);
            for (int i = 1; i <= 128; ++i)
            {
                const auto now = pull (swing * nearTo * std::sin (tau * i / 128.0) - restTo);
                sum += (now - was) * (now - was);
                was = now;
            }
            to = 0.1 / std::sqrt (sum / 128.0) / (128.0 * hz / fastRate);
            if (! isMade)
            {
                gain = to;
                rest = restTo;
                near = nearTo;
            }
            isMade = true;
        }
        double tick (double x) noexcept
        {
            gain += (to - gain) * ease;
            rest += (restTo - rest) * ease;
            near += (nearTo - near) * ease;
            const auto now = pull (x * near - rest), volts = hasLast ? (now - last) * gain : 0.0;
            last = now;
            hasLast = true;
            const auto y = f[0] * volts + f[1] * a1 + f[2] * a2 - f[3] * b1 - f[4] * b2;
            a2 = a1;
            a1 = volts;
            b2 = b1;
            b1 = y;
            return y;
        }

    private:
        static constexpr double side = 0.18;
        static double pull (double x) noexcept
        {
            const auto u = 1.0 + x * x + side * side;
            return 1.0 / (u * std::sqrt (u));
        }
        std::array<double, 5> f {};
        double rest = 0.38, restTo = 0.38, near = 1.0, nearTo = 1.0, gain = 0.0, to = 0.0, ease = 0.0, last = 0.0, a1 = 0.0, a2 = 0.0, b1 = 0.0, b2 = 0.0;
        bool isMade = false, hasLast = false;
    };

    // One small spring for each partial, each with its own pitch, decay and loudness.
    struct Voice
    {
        void add (double at, double fades, double loudness) noexcept
        {
            if (at * hz >= 15000.0 || count >= mostPartials)
                return;
            ats[count] = at;
            lasts[count] = 60.0 / fades;
            loud[count] = loudness;
            re[count] = im[count] = 0.0;
            ++count;
        }
        void run (double fastRate, double ring) noexcept
        {
            for (std::size_t k = 0; k < count; ++k)
            {
                const auto turn = tau * hz * ats[k] / fastRate, keep = std::pow (10.0, -3.0 / (ring * lasts[k] * fastRate));
                cosine[k] = keep * std::cos (turn);
                sine[k] = keep * std::sin (turn);
            }
            push1 = 1.0 / fastRate;
        }
        double move (double added) noexcept
        {
            auto out = 0.0;
            for (std::size_t k = 0; k < count; ++k)
            {
                const auto a = re[k] + push1 * added, b = im[k];
                re[k] = a * cosine[k] - b * sine[k];
                im[k] = a * sine[k] + b * cosine[k];
                out += loud[k] * im[k];
            }
            return out;
        }

        std::array<double, mostPartials> ats {}, lasts {}, loud {}, re {}, im {}, cosine {}, sine {};
        std::size_t count = 0;
        double push1 = 0.0, midi = 60.0, hz = 261.6, swing = 1.0, push = 0.0, damp = 0.0, trim = 1.0, was = 0.0, leap = 0.0;
        int hit = 0, hitLong = 1;
        bool isOn = false, isHeld = false, wire = false;
        Pickup pickup;
    };

    // ===== What is in front of it =====
    static constexpr std::array<double, 12> keys { 24, 35, 45, 50, 57, 62, 65, 71, 76, 81, 88, 100 };
    // How far a tine swings, hardest and softest (NE).
    static constexpr std::array<double, 12> hardest { 2, 1.75, 1.6, 1.4, 1.05, 0.85, 0.68, 0.55, 0.38, 0.25, 0.13, 0.06 };
    static constexpr std::array<double, 12> softest { 0.22, 0.21, 0.18, 0.15, 0.1, 0.08, 0.065, 0.055, 0.038, 0.024, 0.014, 0.008 };
    static constexpr std::array<double, 12> fadesAt { 1.5, 1.5, 1.7, 2.3, 3, 3.6, 4, 4.8, 6, 6.8, 9, 20 };   // dB a second (NE)
    static constexpr std::array<double, 7> touchKeys { 28, 40, 48, 60, 72, 84, 100 };
    static constexpr std::array<double, 7> touches { 0.085, 0.12, 0.15, 0.19, 0.22, 0.25, 0.3 };   // how long the hammer stays on, in parts of a swing (NE)

    template <std::size_t size>
    static double table (const std::array<double, size>& at, const std::array<double, size>& values, double m) noexcept
    {
        std::size_t i = 0;
        while (i < size - 2 && at[i + 1] < m)
            ++i;
        return values[i] + (values[i + 1] - values[i]) * std::clamp ((m - at[i]) / (at[i + 1] - at[i]), 0.0, 1.0);
    }

    // chime: how much of it. dies: 1 as a real one's, less and it rings on.
    static void tinePartials (Voice& v, double m, int midi, double chime, double dies) noexcept
    {
        v.count = 0;
        const auto up = std::clamp ((m - 28.0) / 73.0, 0.0, 1.0), d = table (keys, fadesAt, m), low = std::pow (2.0, (60.0 - m) / 24.0);
        const auto own = static_cast<double> ((midi * 7919) % 97) / 97.0;   // each key its own, always the same
        const auto high = 0.26 / (1.0 + std::pow (2.0, (m - 66.0) / 6.0)) * std::pow (10.0, -std::max (0.0, 55.0 - m) * 0.55 / 20.0) / (0.82 * (1.0 - 0.45 * up)) * (1.0 - 0.45 * up) * chime;
        const auto shorter = std::pow (low, 0.3);
        // The rod twice, a hair apart, as it is one prong of a fork: the slow movement in a long note. Then its three upper bends,
        // the chime (NE).
        v.add (1.0, d, 0.82);
        v.add (1.0 + (0.08 + 0.13 * own) / v.hz, 1.9 * d, 0.09);
        v.add (7.15 + 0.3 * (own - 0.5), 150.0 * dies / shorter + d, high * (3.9 + 1.5 * up) / 7.15);
        v.add (20.1, 330.0 * dies / shorter + d, high * (3.6 + 7.4 * up) / 20.1);
        v.add (37.8, 600.0 * dies / shorter + d, high * (1.0 + 9.8 * up) / 37.8);
    }
    // A steel string, plucked near its end and heard near its end. By guess, and liked by ear.
    static void stringPartials (Voice& v, double m) noexcept
    {
        v.count = 0;
        const auto d = 5.0 * std::pow (2.0, (m - 52.0) / 24.0);
        for (int i = 1; i <= static_cast<int> (mostPartials); ++i)
        {
            const auto h = static_cast<double> (i);
            v.add (h * std::sqrt (1.0 + 0.00004 * h * h), d * (1.0 + 0.35 * std::sqrt (h) + 0.012 * h * h),
                   std::sin (pi * h * 0.17) * std::sin (pi * h * 0.13) / (h * h) / (std::sin (pi * 0.17) * std::sin (pi * 0.13)));
        }
    }
    static double ceiling (double x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.7 ? x : std::copysign (0.7 + 0.28 * std::tanh ((a - 0.7) / 0.28), x);
    }

    double rate = 48000.0, fast = 192000.0;
    std::array<Voice, voiceCount> voices {};
    std::array<Dials, 2> dials {};   // the tine's, the string's
};
}
