#pragma once

#include "../../library/rumination-lab/sound/Breath.h"
#include "../../library/rumination-lab/sound/Movement.h"
#include "../../library/rumination-lab/sound/Noise.h"
#include "../../library/rumination-lab/sound/Reed.h"
#include "../../library/rumination-lab/sound/Tube.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <bit>
#include <cstddef>
#include <numbers>
#include <vector>

// Wind: a duduk, put together from the library's parts, a mouth, a reed and a tube. Wind, sketch 8 (handoff/sketch.html), at the settings
// MelodyMKR plays it with, but for the three dials it has on the panel. It has one breath, so one note at a time. Its numbers are from Maugeais and Dalmont, What makes the duduk
// special (Acta Acustica 2024), and how it sounds outside was held against recordings by juskiddink (freesound.org 180004 and 184267,
// CC BY 4.0): only measurements of them are used, never the sound.
namespace capsule
{
class Wind
{
public:
    static constexpr std::size_t blockSize = 128;
    using Block = std::array<double, blockSize>;

    // What is on the panel. They start where it was liked by ear.
    struct Dials
    {
        double breath = 0.55, air = 0.3, vibrato = 0.5;
    };
    // At once, in a note that is sounding too.
    void set (const Dials& to) noexcept { dials = to; }

    // Makes room, so not from the audio thread.
    void prepare (double newRate)
    {
        rate = newRate;
        chance = rumination::Chance (20261225u);
        luck = rumination::Chance (1225u);
        breath.prepare (rate, {});
        reed.prepare (rate, {});
        tube.prepare (rate, {});
        movement.prepare (rate, {});
        noise.prepare (rate, {});
        outside = {};
        walls = {};
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t k = 0; k < 6; ++k)
                walls.steps[side][k] = static_cast<std::size_t> (std::floor (echoes[side][k].ms * rate / 1000.0 + 0.5));
        walls.line.assign (std::bit_ceil (static_cast<std::size_t> (0.043 * rate)), 0.0);
        picked = 0;
        accent = since = swayed = 0.0;
        isBlowing = wasBlowing = isTongued = false;
    }

    // tongue: the reed is touched, or the note is slurred on from the last one.
    void strike (int midi, double force, bool tongue) noexcept
    {
        while (midi < lowest)
            midi += 12;
        while (midi > 79)
            midi -= 12;
        wanted = midi;
        accent = 0.2 * force - 0.11;   // an ordinary note is as strong as Breath says
        isBlowing = true;
        isTongued = isTongued || tongue;
    }
    void release() noexcept { isBlowing = false; }

    void process (Block& left, Block& right) noexcept
    {
        constexpr auto near = 0.99;
        const auto waver = dials.vibrato;
        const auto air = dials.air <= 0.3 ? dials.air : 0.3 + airReach * (dials.air - 0.3);   // or it would hardly be heard on quick notes
        const auto seconds = static_cast<double> (blockSize) / rate;
        if (isBlowing && (isTongued || ! wasBlowing))
            touch();
        isTongued = false;
        wasBlowing = isBlowing;

        rumination::Breath::Wants wants;
        wants.blowing = isBlowing;
        wants.moved = wanted != picked && (picked > 0 || ! isBlowing);
        wants.endless = true;
        picked = wanted;
        breath.run (seconds, wants, luck);
        if (breath.begun())
            noise.puff (1.0);
        if (breath.back())
        {
            touch();
            noise.puff (0.8);
        }
        const auto flows = breath.flows();

        // The note and how it moves, then how hard it is blown, then the reed.
        movement.note (seconds, picked, flows, ! breath.taking() || ! breath.breathing() || breath.intakeTime() > 0.02);
        movement.run (seconds, { picked, flows, 2.0 * waver, 2.0 + 2.5 * waver, true }, chance);
        rumination::Breath::Aim aim;
        aim.hand = std::clamp (dials.breath + accent, 0.0, 1.0);
        aim.slow = 0.12 * std::max (0.0, dials.air - 0.35);
        aim.lean = movement.lean();
        aim.drift = movement.drift();
        aim.shift = movement.shift();
        aim.lasted = movement.lasted();
        aim.alive = 0.02 + 0.09 * waver;
        aim.rings = tube.ringing() > 0.12;
        aim.slipping = reed.slipping();
        breath.aim (seconds, aim);

        const auto midi = movement.midi();
        const auto bends = sway (seconds, midi, flows);
        const auto hz = 440.0 * std::pow (2.0, (midi - 69) / 12.0), noteSize = hz / 293.665;
        reed.run (seconds, { noteSize, flows, breath.pushed (1.0), movement.held(), tube.ringing() }, chance);
        tube.to (tuneAt (midi, breath.asked() > 0.0 ? breath.asked() : breath.mouth()) / hz * std::pow (2.0, -(movement.cents() + bends) / 1200.0), movement.jumps());
        tube.run (noteSize, reed.scaled (noteSize), reed.slipping());
        outside.run (rate * rumination::fastSteps, midi, movement.tone() + swayed, breath.mouth(), reed);
        noise.run ({ air, 0.15, flows, breath.sucks(), breath.lungs(), breath.tone() });

        for (std::size_t i = 0; i < blockSize; ++i)
        {
            auto sum = 0.0;
            movement.tick();
            noise.tick (movement.shift(), breath.mouth(), chance);
            for (int step = 0; step < rumination::fastSteps; ++step)
            {
                const auto mouth = breath.tick();
                const auto arriving = tube.arriving (reed.touch(), 0.16 * movement.shift());   // fingers on the move leak a little
                tube.put (reed.meet (arriving, mouth, noise.into (reed.flow())));
                sum += outside.tick (tube.heard(), reed.flow(), tube.ringing());
            }
            tube.count();
            noise.out (reed.flow(), reed.brightness());
            const auto y = 0.4 * (outside.level * sum / rumination::fastSteps * movement.dip (0.5) + noise.hissed()) + noise.inhaled();
            walls.tick (y);
            left[i] = ceiling (y + near * walls.left);
            right[i] = ceiling (y + near * walls.right);
        }
        tube.settle (static_cast<int> (blockSize));
    }

private:
    static constexpr int lowest = 45;
    using Tuned = std::array<double, 7>;
    using Shape = std::array<double, 3>;

    // How long the tube has to be for each note and each breath, against its plain length, or a note would climb as it got louder: measured.
    // A row for every third note from A2, a column for each breath in strengths. A player does this with the lips.
    static constexpr Tuned strengths { 0.34, 0.42, 0.52, 0.66, 0.86, 1.08, 1.32 };
    static constexpr std::array<Tuned, 13> tunes {
        Tuned { 0.9460, 0.9382, 0.9315, 0.9184, 0.9386, 0.9476, 0.9511 },
        Tuned { 0.9405, 0.9328, 0.9291, 0.9235, 0.9421, 0.9472, 0.9486 },
        Tuned { 0.9341, 0.9272, 0.9259, 0.9265, 0.9418, 0.9432, 0.9433 },
        Tuned { 0.9269, 0.9213, 0.9218, 0.9252, 0.9365, 0.9359, 0.9354 },
        Tuned { 0.9184, 0.9139, 0.9159, 0.9174, 0.9266, 0.9251, 0.9246 },
        Tuned { 0.9076, 0.9039, 0.9076, 0.9027, 0.9119, 0.9101, 0.9101 },
        Tuned { 0.8987, 0.8956, 0.8991, 0.8901, 0.8993, 0.8979, 0.8986 },
        Tuned { 0.8993, 0.8962, 0.8998, 0.8908, 0.9000, 0.8986, 0.8992 },
        Tuned { 0.9001, 0.8970, 0.9006, 0.8916, 0.9008, 0.8994, 0.9001 },
        Tuned { 0.9010, 0.8979, 0.9015, 0.8926, 0.9018, 0.9003, 0.9011 },
        Tuned { 0.9021, 0.8990, 0.9026, 0.8938, 0.9029, 0.9014, 0.9022 },
        Tuned { 0.9033, 0.9001, 0.9038, 0.8951, 0.9042, 0.9028, 0.9035 },
        Tuned { 0.9047, 0.9016, 0.9053, 0.8966, 0.9058, 0.9043, 0.9050 }
    };
    // For each row: how much of the even overtones there is, where the top falls away, and how loud it is.
    static constexpr std::array<Shape, 13> shapes {
        Shape { 0.429, 789, 1.121 }, Shape { 0.403, 876, 1.082 }, Shape { 0.394, 868, 1.054 }, Shape { 0.406, 920, 1.034 }, 
        Shape { 0.438, 785, 1.053 }, Shape { 1.245, 1060, 0.977 }, Shape { 2.135, 1115, 0.920 }, Shape { 4.136, 907, 0.851 }, 
        Shape { 6.000, 641, 0.965 }, Shape { 6.000, 828, 0.923 }, Shape { 5.456, 1020, 0.942 }, Shape { 4.267, 1224, 1.030 }, 
        Shape { 3.610, 1332, 1.154 }
    };

    static double rowOf (double midi) noexcept { return std::clamp ((midi - lowest) / 3.0, 0.0, 13.0 - 1.001); }
    static double tuneAt (double midi, double pressure) noexcept
    {
        const auto row = rowOf (midi);
        const auto y = static_cast<std::size_t> (row);
        std::size_t i = 0;
        while (i < strengths.size() - 2 && strengths[i + 1] < pressure)
            ++i;
        const auto x = std::clamp ((pressure - strengths[i]) / (strengths[i + 1] - strengths[i]), 0.0, 1.0);
        const auto at = [&] (const Tuned& t) { return t[i] + (t[i + 1] - t[i]) * x; };
        return at (tunes[y]) + (at (tunes[y + 1]) - at (tunes[y])) * (row - static_cast<double> (y));
    }
    static double shapeAt (double midi, std::size_t k) noexcept
    {
        const auto row = rowOf (midi);
        const auto y = static_cast<std::size_t> (row);
        return shapes[y][k] + (shapes[y + 1][k] - shapes[y][k]) * (row - static_cast<double> (y));
    }

    // What is heard outside: the even overtones, which the tube itself has little of, a top that falls away, and the edge of the reed,
    // the bursts of air it lets through. As the lip squeezes, each falls as the note rises.
    struct Outside
    {
        void run (double fast, double midi, double tone, double mouth, const rumination::Reed& reed) noexcept
        {
            const auto falls = [tone] (double by) { return std::pow (10.0, by * tone / 20.0); };
            even = shapeAt (midi, 0) * falls (-0.03);
            level = shapeAt (midi, 2) * falls (-0.025);
            const auto opens = (0.72 + 0.5 * std::min (1.0, mouth)) * std::pow (2.0, -0.017 * tone);
            edge = rumination::filterAt (std::min (9000.0, shapeAt (midi, 1) * opens * (0.35 + 0.65 * reed.brightness()) * (1.0 + 0.7 * reed.snap())), fast);
            still = rumination::filterAt (60.0, fast);
            top = rumination::filterAt (3000.0, fast);
            low = rumination::filterAt (1300.0, fast);
            buzz = 0.18 * reed.brightness() * (1.0 + 2.0 * reed.snap()) * (0.35 + 0.9 * std::min (1.0, mouth)) * falls (-0.12);
        }
        double tick (double heard, double flow, double ringing) noexcept
        {
            const auto bent = heard + even * heard * heard / (0.25 + ringing);
            mean += (bent - mean) * still;
            one += (bent - mean - one) * edge;
            two += (one - two) * edge;
            usual += (flow - usual) * still;
            const auto burst = std::min (3.0, flow / (usual + 1e-4)), pulse = usual * burst * burst * burst;   // against its own average, so soft notes have it too
            a += (pulse - a) * top;
            b += (a - b) * top;
            c += (b - c) * low;
            d += (b - c - d) * low;
            return two + buzz * (b - c - d);
        }
        double level = 1.0, even = 0.0, edge = 0.0, still = 0.0, top = 0.0, low = 0.0, buzz = 0.0;
        double mean = 0.0, one = 0.0, two = 0.0, usual = 0.0, a = 0.0, b = 0.0, c = 0.0, d = 0.0;
    };

    // The room he sits in: the first echoes off its walls, left and right. With vibrato each overtone slides across the peaks and dips they
    // make, so each swings by its own amount, as on the recordings. Without them it sounds like a wire.
    struct Bounce
    {
        double ms, much;
    };
    static constexpr std::array<std::array<Bounce, 6>, 2> echoes {
        std::array<Bounce, 6> { Bounce { 4.3, 0.42 }, Bounce { 9.7, -0.3 }, Bounce { 15.1, 0.34 }, Bounce { 21.9, 0.27 }, Bounce { 29.3, -0.22 }, Bounce { 37.7, 0.17 } },
        std::array<Bounce, 6> { Bounce { 5.9, 0.4 }, Bounce { 8.3, 0.28 }, Bounce { 17.3, -0.33 }, Bounce { 24.1, 0.26 }, Bounce { 31.7, 0.21 }, Bounce { 41.9, -0.16 } }
    };
    struct Walls
    {
        void tick (double y) noexcept
        {
            const auto round = line.size() - 1;
            line[at] = y;
            std::array<double, 2> sums {};
            for (std::size_t side = 0; side < 2; ++side)
                for (std::size_t k = 0; k < 6; ++k)
                    sums[side] += echoes[side][k].much * line[(at - steps[side][k]) & round];
            at = (at + 1) & round;
            left += (sums[0] - left) * 0.45;
            right += (sums[1] - right) * 0.45;
        }
        std::vector<double> line = std::vector<double> (2048);
        std::array<std::array<std::size_t, 6>, 2> steps {};
        std::size_t at = 0;
        double left = 0.0, right = 0.0;
    };

    // A player's vibrato waits until a note is held, so on a quick tune there is none to hear. Past the middle, Vibrato brings one that comes
    // in at once, in cents. The tone follows the pitch, as late as the tube does: when they move apart it sounds like a machine.
    double sway (double seconds, int midi, bool flows) noexcept
    {
        if (midi != swaying || ! flows)
            since = 0.0;
        swaying = midi;
        since += seconds;
        const auto grown = std::clamp ((since - 0.04) / 0.12, 0.0, 1.0);
        const auto to = swayCents * std::max (0.0, 2.0 * dials.vibrato - 1.0) * grown * std::sin (2.0 * std::numbers::pi * 5.6 * std::max (0.0, since - 0.04));
        swayed += (to - swayed) * (1.0 - std::exp (-seconds / 0.016));
        return to;
    }

    void touch() noexcept
    {
        reed.tap (breath.blows(), luck);
        movement.begin();
    }
    static double ceiling (double x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.7 ? x : std::copysign (0.7 + 0.28 * std::tanh ((a - 0.7) / 0.28), x);
    }

    static constexpr double airReach = 5.0, swayCents = 35.0;   // by ear
    double rate = 48000.0, accent = 0.0, since = 0.0, swayed = 0.0;
    int swaying = 0;
    Dials dials;
    rumination::Chance chance { 20261225u }, luck { 1225u };
    rumination::Breath breath;
    rumination::Reed reed;
    rumination::Tube tube;
    rumination::Movement movement;
    rumination::Noise noise;
    Outside outside;
    Walls walls;
    int picked = 0, wanted = 62;
    bool isBlowing = false, wasBlowing = false, isTongued = false;
};
}
