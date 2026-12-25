#pragma once

#include "../../library/rumination-lab/sound/Echo.h"
#include "../../library/rumination-lab/sound/Reverb.h"
#include "Player.h"
#include "Tine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// The voices, the voice that comes in, and the delay and the room they share. In blocks of 128 samples.
namespace capsule
{
struct Mix
{
    double levelDb = 0.0;
    double delay = 0.35, reverb = 0.5, size = 0.5;   // 0 to 1
};

class Sound
{
public:
    static constexpr bool hasSound (std::size_t v) noexcept { return v == tine || v == string || v == lowTines; }
    static constexpr std::size_t blockSize = Player::blockSize;
    using Block = std::array<double, blockSize>;

    void prepare (double newRate)
    {
        rate = newRate;
        player.prepare (rate);
        for (auto& t : tines)
            t.prepare (rate);
        echo.prepare (rate);
        room.prepare (rate);
    }

    void process (const Block& inLeft, const Block& inRight, Block& outLeft, Block& outRight, const Player::Pads& pads, const Mix& mix) noexcept
    {
        for (const auto& d : player.run (pads))
            obey (d);

        // Delay and room follow their knobs a little behind.
        const auto wasEcho = echoes, wasRoom = wets;
        echoes += (mix.delay - echoes) * 0.05;
        wets += (2.0 * mix.reverb - wets) * 0.05;
        wide += (mix.size - wide) * 0.02;

        auto heard = 0.0;
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            heard = std::max ({ heard, std::abs (inLeft[i]), std::abs (inRight[i]) });
            outLeft[i] = inLeft[i];
            outRight[i] = inRight[i];
            toEcho[0][i] = voiceDelay * inLeft[i];
            toEcho[1][i] = voiceDelay * inRight[i];
            toRoom[0][i] = voiceRoom * inLeft[i];
            toRoom[1][i] = voiceRoom * inRight[i];
        }

        const auto loud = std::pow (10.0, (mix.levelDb + 1.5) / 20.0);
        for (std::size_t v = 0; v < voiceCount; ++v)
        {
            auto& b = bands[v];
            if (! hasSound (v) || (b.rests += static_cast<double> (blockSize) / rate) > 14.0)   // nothing to play: left to rest
                continue;
            tines[tineOf (v)].process (made);
            const auto to = b.isGone ? 0.0 : loud * std::pow (10.0, trims[b.as] / 20.0);
            const auto isLow = v >= lowStrings;
            const auto space = rooms[b.as] * (isLow ? deepRoom : 1.0);
            for (std::size_t i = 0; i < blockSize; ++i)
            {
                b.gain += (to - b.gain) * 0.002;
                const auto y = made[i] * b.gain;
                outLeft[i] += y;
                outRight[i] += y;
                toRoom[0][i] += space * y;
                toRoom[1][i] += space * y;
                if (! isLow)   // no delay on the deep note, or the low end would be mud
                {
                    toEcho[0][i] += y;
                    toEcho[1][i] += y;
                }
            }
        }

        // Both step back a little while somebody speaks, so that the words stay clear.
        const auto wasDuck = speaks;
        const auto duckTo = heard > 0.05 ? 1.0 : 0.0;
        speaks += (duckTo - speaks) * (duckTo > 0.0 ? 0.05 : 0.006);

        // A dotted eighth, so it falls between the notes, and it goes on into the room.
        echo.set ({ static_cast<float> (0.75 * 60.0 / pads.bpm), static_cast<float> (0.3 + 0.25 * mix.delay), 0.7f, 0.35f, 0.1f, false });
        const auto big = static_cast<float> (std::pow (2.0, 2.0 * wide - 1.0));   // half to twice
        room.set ({ big, big, -1.0f, 0.5f, 0.4f, hall, false });
        for (std::size_t i = 0; i < blockSize; ++i)
        {
            const auto along = static_cast<double> (i) / static_cast<double> (blockSize);
            const auto send = wasEcho + (echoes - wasEcho) * along, back = 1.0 - 0.45 * (wasDuck + (speaks - wasDuck) * along);
            const auto again = echo.tick ({ static_cast<float> (toEcho[0][i] * send), static_cast<float> (toEcho[1][i] * send) });
            const auto left = static_cast<double> (again.left) * back, right = static_cast<double> (again.right) * back;
            const auto wet = room.tick ({ static_cast<float> (toRoom[0][i] + echoRoom * left), static_cast<float> (toRoom[1][i] + echoRoom * right) });
            const auto much = back * (wasRoom + (wets - wasRoom) * along);
            outLeft[i] = ceiling (outLeft[i] + left + static_cast<double> (wet.left) * much);
            outRight[i] = ceiling (outRight[i] + right + static_cast<double> (wet.right) * much);
        }
    }

    Player player;

private:
    struct Band
    {
        double rests = 1e9, gain = 1.0;
        std::size_t as = 0;
        bool isGone = false;
    };
    static constexpr std::array<double, padVoices> trims { -7.5, -8.7, -10.0, -11.8, -9.5 };   // dB, so the five are as loud as each other: measured
    static constexpr std::array<double, padVoices> rooms { 0.3, 0.35, 0.45, 0.35, 0.35 };      // how much of the room each has
    static constexpr double deepRoom = 0.3, voiceRoom = 0.2, voiceDelay = 0.15, echoRoom = 0.35;
    static constexpr int hall = 3;

    // Gut, Steel and Wind come in stage B (docs/SPEC.md).
    static constexpr std::size_t tineOf (std::size_t v) noexcept { return v == tine ? 0 : v == string ? 1 : 2; }

    void obey (const Player::Do& d) noexcept
    {
        using What = Player::Do::What;
        auto& b = bands[d.voice];
        const auto sounds = hasSound (d.voice);
        switch (d.what)
        {
            case What::strike:
                b.rests = 0.0;
                b.isGone = false;
                b.as = d.as;
                if (sounds)
                    tines[tineOf (d.voice)].strike (d.slot, d.midi, d.force, d.as == string);
                break;
            case What::release:
                if (sounds)
                    tines[tineOf (d.voice)].release (d.slot);
                break;
            case What::gone:
                b.isGone = true;
                [[fallthrough]];
            case What::hush:
            case What::releaseAll:
                if (sounds)
                    tines[tineOf (d.voice)].releaseAll();
                break;
        }
    }
    static double ceiling (double x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.8 ? x : std::copysign (0.8 + 0.18 * std::tanh ((a - 0.8) / 0.18), x);
    }

    double rate = 48000.0;
    std::array<Tine, 3> tines {};
    std::array<Band, voiceCount> bands {};
    rumination::Echo echo;
    rumination::Reverb room;
    Tine::Block made {};
    std::array<Block, 2> toEcho {}, toRoom {};
    double echoes = 0.0, wets = 0.0, wide = 0.5, speaks = 0.0;
};
}
