// MelodyMKR's own tests: that it makes and plays what the sketch does (SketchTakes.h), that the pads do what they say with the
// window closed, that a project keeps its melody, that the host's buffer size changes nothing, and that nothing blows up.
// Whether it sounds good is judged by ear. Run them with ./Tests "[capsule]".

#include "SketchTakes.h"
#include <Capsule.h>
#include <algorithm>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using Values = std::map<std::string, float>;
constexpr double rate = 48000.0;

capsule::Settings settingsFrom (const Values& values)
{
    return capsule::Capsule::read ([&] (const auto& p) {
        const auto found = values.find (p.id);
        if (found != values.end())
            return found->second;
        if constexpr (requires { p.defaultIndex; })
            return static_cast<float> (p.defaultIndex);
        else
            return static_cast<float> (p.defaultValue);
    });
}

// The capsule in a host: its controls, and what it moves itself.
struct Rig
{
    explicit Rig (std::uint32_t seed = 7u) : capsule (std::make_unique<capsule::Capsule> (seed)) { capsule->prepare (rate, settingsFrom (values)); }

    std::vector<float> play (double seconds, int block = 256, float in = 0.0f)
    {
        std::vector<float> heard;
        const auto count = static_cast<std::size_t> (block);
        std::vector<float> left (count), right (count);
        for (auto still = static_cast<long> (seconds * rate); still > 0; still -= block)
        {
            const auto now = static_cast<int> (std::min<long> (still, block));
            std::fill (left.begin(), left.end(), in);
            std::fill (right.begin(), right.end(), in);
            capsule->process (left.data(), right.data(), now, settingsFrom (values));
            capsule->takeMoves ([&] (const auto& p, float value) { values[p.id] = value; });
            heard.insert (heard.end(), left.begin(), left.begin() + now);
        }
        return heard;
    }
    void press (const std::string& pad, double held = 0.05)
    {
        values[pad] = 1.0f;
        play (held);
        values[pad] = 0.0f;
        play (0.02);
    }
    std::vector<float> shown (const std::string& list)
    {
        std::vector<float> found;
        capsule->live ([&] (const char* name, std::span<const float> v) { if (list == name) found.assign (v.begin(), v.end()); });
        return found;
    }
    float state (std::size_t i) { return shown ("state")[i]; }
    std::vector<std::uint8_t> saved() const
    {
        std::vector<std::uint8_t> out;
        capsule->saveData (out);
        return out;
    }

    Values values;
    std::unique_ptr<capsule::Capsule> capsule;
};
constexpr std::size_t atTune = 1, atRunning = 2, atRound = 3, atPlaying = 4, atEnding = 5, atHold = 8, atVoice = 13;

float loudest (const std::vector<float>& x)
{
    auto top = 0.0f;
    for (const auto v : x)
        top = std::max (top, std::abs (v));
    return top;
}
bool isFinite (float value) { return (std::bit_cast<std::uint32_t> (value) & 0x7f800000u) != 0x7f800000u; }   // whatever fast maths thinks

std::string printed (const char* format, auto... values)
{
    std::array<char, 96> text {};
    std::snprintf (text.data(), text.size(), format, values...);
    return text.data();
}
}

TEST_CASE ("The melodies are the sketch's", "[capsule][sketch]")
{
    for (std::size_t i = 0; i < takes::songs.size(); ++i)
    {
        const auto song = capsule::hooks::songOf (static_cast<std::uint32_t> (takes::firstSong + static_cast<int> (i) * takes::songStep));
        std::string made = capsule::hooks::kindNames[static_cast<std::size_t> (song.kind)];
        for (const auto& tune : song.tunes)
        {
            made += "|";
            for (std::size_t n = 0; n < tune.count; ++n)
                made += printed ("%g,%d,%.2f ", tune[n].beat, tune[n].place, tune[n].force);
        }
        made.pop_back();
        CHECK (made == takes::songs[i]);
    }
}

TEST_CASE ("The answer mostly starts lower than the question, and never higher", "[capsule]")
{
    constexpr int songs = 4000;
    for (std::size_t scale = 0; scale < capsule::scales.size(); ++scale)
    {
        auto same = 0, step = 0, far = 0;
        for (std::uint32_t number = 0; number < songs; ++number)
        {
            const auto song = capsule::hooks::songOf (number);
            const auto starts = [&] (std::size_t i) { const auto laid = capsule::Laid::of (song.tunes[i], 0, scale, 1); return laid.midi (laid.notes[0].rung); };
            const auto down = starts (0) - starts (1);
            REQUIRE ((down >= 0 && down <= 7));
            ++(down == 0 ? same : down <= 2 ? step : far);
        }
        CHECK ((same > songs * 0.17 && same < songs * 0.23));
        CHECK (step > songs * 0.5);
        CHECK (far > songs * 0.15);
    }
}

TEST_CASE ("The pads play what the sketch plays", "[capsule][sketch]")
{
    using capsule::Player;
    for (const auto& take : takes::runs)
    {
        const auto player = std::make_unique<Player>();
        player->prepare (44100.0);
        capsule::hooks::Song song;
        Player::Pads pads;
        std::size_t scale = 0;
        int key = 0, laid = 0, chosen = 0;
        long at = 0, until = 0;
        std::string played, what;
        const auto lay = [&] {
            ++laid;
            for (std::size_t i = 0; i < song.tunes.size(); ++i)
                player->setTune (i, capsule::Laid::of (song.tunes[i], key, scale, laid));
        };
        std::istringstream script (take.pressed);
        std::string line;
        while (std::getline (script, line, ';'))
        {
            std::istringstream words (line);
            if (! (words >> until >> what))
                continue;
            for (; at < until; ++at)
            {
                for (const auto& done : player->run (pads))
                    if (done.what == Player::Do::What::strike)
                        played += printed ("%ld %zu %d %.3f %.3f; ", at, done.voice, done.midi, done.force, done.beats);
                pads.pressed = Player::none;
            }
            if (what == "new" || what == "dice")
            {
                std::uint32_t number = 0;
                words >> number >> key;
                if (what == "new")
                    words >> scale >> pads.voice;
                song = capsule::hooks::songOf (number);
                lay();
                if (player->isRunning())
                    pads.pressed = chosen;
            }
            else if (what == "q" || what == "a" || what == "b")
                pads.pressed = chosen = what == "q" ? 0 : what == "a" ? 1 : 2;
            else if (what == "end")
                pads.pressed = Player::endPad;
            else if (what == "hold" || what == "free")
                pads.hold = what == "hold";
            else if (what[0] == 'i')
                pads.voice = static_cast<std::size_t> (what[1] - '0');
            else if (const auto to = static_cast<std::size_t> (what[1] - '0'); to != scale)
            {
                scale = to;
                lay();
            }
        }
        CHECK (played == take.played);
    }
}

TEST_CASE ("A melody starts at once, two bars and two of silence, until End", "[capsule]")
{
    Rig rig;
    CHECK (loudest (rig.play (1.0)) < 1e-6f);
    rig.values["play_2"] = 1.0f;
    CHECK (loudest (rig.play (0.06)) > 0.01f);
    rig.values["play_2"] = 0.0f;
    CHECK (rig.state (atTune) == 1.0f);
    const auto bar = 4.0 * 60.0 / 88.0;
    rig.play (0.5 * bar);
    for (int go = 0; go < 2; ++go)
        for (int round = 1; round <= 4; ++round)
        {
            CHECK (std::lround (rig.state (atRound)) == round);
            CHECK ((rig.state (atPlaying) > 0.5f) == (round < 3));
            rig.play (bar);
        }
    rig.press ("quiet");
    rig.play (bar);
    CHECK (rig.state (atEnding) > 0.5f);
    CHECK (rig.state (atRunning) < 0.5f);
    rig.play (3.0 * bar);
    CHECK (rig.state (atPlaying) < 0.5f);
    rig.play (20.0);
    CHECK (loudest (rig.play (1.0)) < 1e-3f);
}

TEST_CASE ("End pressed again stops it at once, wherever it is, in every voice", "[capsule]")
{
    const auto bar = 4.0 * 60.0 / 88.0;
    for (int voice = 1; voice <= 5; ++voice)
        for (const auto first : { 0.2 * bar, 0.7 * bar, 1.3 * bar, 2.5 * bar })
            for (const auto between : { 0.0, 0.5 * bar, 1.5 * bar })
            {
                INFO ("voice " << voice << ", End at " << first << ", again after " << between);
                Rig rig;
                rig.values["delay"] = rig.values["reverb"] = 0.0f;
                rig.press ("sound_" + std::to_string (voice));
                rig.press ("play_3");
                rig.play (first);
                rig.press ("quiet");
                rig.play (between);
                rig.press ("quiet");
                CHECK (rig.state (atRunning) < 0.5f);
                CHECK (rig.state (atPlaying) < 0.5f);
                rig.play (0.6);
                CHECK (loudest (rig.play (8.0)) < 0.01f);
                // And a green pad starts it again.
                rig.press ("play_1");
                CHECK (loudest (rig.play (0.3)) > 0.01f);
            }
}

TEST_CASE ("The tempo is the host's", "[capsule]")
{
    Rig rig;
    rig.capsule->setTempo (120.0);
    rig.press ("play_1");
    rig.play (2.5);
    CHECK (std::lround (rig.state (atRound)) == 2);
    rig.play (2.0);
    CHECK (std::lround (rig.state (atRound)) == 3);
}

TEST_CASE ("Hold pulses the note it is on, and lets go", "[capsule]")
{
    Rig rig;
    rig.press ("play_1");
    rig.play (0.5);
    rig.values["hold"] = 1.0f;
    rig.play (0.5);
    CHECK (rig.state (atHold) > 0.5f);
    rig.values["hold"] = 0.0f;
    rig.play (0.1);
    CHECK (rig.state (atHold) < 0.5f);
}

TEST_CASE ("Dice gives another melody in another key, and a scale's pad keeps both", "[capsule]")
{
    Rig rig;
    const auto first = rig.shown ("song");
    rig.press ("roll");
    const auto second = rig.shown ("song");
    CHECK (std::lround (first[1]) != std::lround (second[1]));
    CHECK (first != second);
    const auto was = rig.saved();
    rig.press ("mood_4");
    rig.play (0.3);
    CHECK (rig.saved() == was);
    CHECK (rig.shown ("song")[2] == 3.0f);
    CHECK (rig.values["mood"] == 0.0f);
    // The slider, by hand: where it stops counts, and the scales it passes don't.
    rig.values["mood"] = 2.0f;
    rig.play (0.05);
    CHECK (rig.shown ("song")[2] == 3.0f);
    rig.values["mood"] = 3.0f;
    rig.play (0.3);
    CHECK (rig.shown ("song")[2] == 0.0f);
}

TEST_CASE ("The voices sound as the sketch's do", "[capsule][sketch]")
{
    const auto song = capsule::hooks::songOf (5);
    for (std::size_t voice = 0; voice < takes::loudness.size(); ++voice)
    {
        const auto sound = std::make_unique<capsule::Sound>();
        sound->prepare (44100.0);
        for (std::size_t i = 0; i < song.tunes.size(); ++i)
            sound->player.setTune (i, capsule::Laid::of (song.tunes[i], 9, 2, 1));
        capsule::Player::Pads pads;
        pads.voice = voice;
        const capsule::Sound::Block none {};
        capsule::Sound::Block left {}, right {};
        auto block = 0;
        for (const auto wanted : takes::loudness[voice])
        {
            auto sum = 0.0;
            for (int i = 0; i < takes::loudBlocks; ++i, ++block)
            {
                pads.pressed = block == 20 ? 0 : block == 2600 ? 2 : block == 4300 ? capsule::Player::endPad : capsule::Player::none;
                pads.hold = block > 3000 && block < 3400;
                sound->process (none, none, left, right, pads, { 0.0, 0.0, 0.0, 0.5 });
                for (std::size_t k = 0; k < left.size(); ++k)
                    sum += left[k] * left[k] + right[k] * right[k];
            }
            const auto heard = std::sqrt (sum / (2.0 * takes::loudBlocks * static_cast<double> (left.size())));
            INFO ("voice " << voice << ", block " << block);
            CHECK (std::abs (heard - wanted) < 0.02 * wanted + 1e-4);
        }
    }
}

TEST_CASE ("Only the green pads start anything: Dice, a scale and a voice are heard from the next note", "[capsule]")
{
    using capsule::Player;
    constexpr double beatsABlock = 128.0 / 48000.0 * 88.0 / 60.0;
    for (std::uint32_t number = 0; number < 300; ++number)
        for (const auto what : { "dice", "scale", "voice" })
        {
            const std::string pad = what;
            const auto player = std::make_unique<Player>(), same = std::make_unique<Player>();
            Player::Pads pads, before;
            const auto lay = [] (Player& p, std::uint32_t song, int key, std::size_t scale, int laid) {
                const auto made = capsule::hooks::songOf (song);
                for (std::size_t i = 0; i < made.tunes.size(); ++i)
                    p.setTune (i, capsule::Laid::of (made.tunes[i], key, scale, laid));
            };
            for (auto* p : { player.get(), same.get() })
            {
                p->prepare (48000.0);
                lay (*p, number, 9, 2, 1);
            }
            pads.voice = before.voice = number % 5;
            pads.pressed = before.pressed = static_cast<int> (number % 3);
            // Pressed somewhere in the two bars, or in the silence.
            const auto pressed = 10 + static_cast<int> (number * 13 % 3900);
            const auto after = pad == "dice" ? number + 1000 : number;
            const auto tune = capsule::hooks::songOf (after).tunes[number % 3];
            for (int block = 0; block < 8000; ++block)
            {
                if (block == pressed)
                {
                    if (pad == "voice")
                        pads.voice = (number + 1 + number / 5 % 4) % 5;
                    else
                        lay (*player, after, pad == "dice" ? 2 : 9, pad == "scale" ? 3 : 2, 2);
                }
                const auto& now = player->run (pads);
                const auto& was = same->run (before);
                pads.pressed = before.pressed = Player::none;
                // The count is never moved.
                REQUIRE (std::abs (player->shown().beat - same->shown().beat) < 1e-9);
                REQUIRE (player->shown().round == same->shown().round);
                if (block < pressed)
                {
                    REQUIRE (now.count == was.count);
                    continue;
                }
                // Anything struck is a note of the riff that is due, or the deep note with one.
                const auto beat = std::fmod (player->shown().beat - beatsABlock / 2.0, 16.0);
                auto strikes = false;
                for (const auto& d : now)
                    strikes = strikes || d.what == Player::Do::What::strike;
                if (! strikes)
                    continue;
                auto isDue = beat < 0.05;   // the start of a round
                for (const auto& n : tune)
                    isDue = isDue || std::abs (beat - n.beat / 2.0) < 0.09;   // Wind takes its breath a little early
                INFO (pad << ", song " << number << ", pressed at " << pressed << ", block " << block);
                REQUIRE (isDue);
            }
        }
}

TEST_CASE ("Stopped, Dice, a scale and a voice are silent", "[capsule]")
{
    Rig rig;
    for (const auto* pad : { "roll", "mood_1", "sound_1", "sound_3", "roll", "sound_5", "mood_4" })
    {
        rig.press (pad);
        CHECK (loudest (rig.play (0.5)) < 1e-6f);
    }
    CHECK (rig.state (atRunning) < 0.5f);
}

TEST_CASE ("The voices' pads move the switch, and all five sound", "[capsule]")
{
    Rig rig;
    rig.press ("play_3");
    for (int i = 0; i < 5; ++i)
    {
        rig.press ("sound_" + std::to_string (i + 1));
        CHECK (std::lround (rig.values["sound"]) == i);
        CHECK (std::lround (rig.state (atVoice)) == i);
        CHECK (loudest (rig.play (1.0)) > 0.02f);
    }
    rig.values["sound"] = 2.0f;
    rig.play (0.1);
    CHECK (std::lround (rig.state (atVoice)) == 2);
}

TEST_CASE ("The echoes are as far apart as Delay Time says, at any tempo", "[capsule]")
{
    static_assert (capsule::echoBeats.size() == static_cast<std::size_t> (capsule::param::delayTime.count));
    for (const auto tempo : { 88.0, 120.0 })
        for (std::size_t time = 0; time < capsule::echoBeats.size(); ++time)
        {
            Rig rig;
            rig.capsule->setTempo (tempo);
            rig.values["delay"] = 100.0f;
            rig.values["reverb"] = 0.0f;
            rig.values["delay_time"] = static_cast<float> (time);
            rig.play (4.0);   // until it has got there
            rig.play (0.005, 240, 1.0f);   // a click, in
            const auto heard = rig.play (2.0);
            // The click itself has gone after 20 ms. What comes next is the first echo.
            const auto from = heard.begin() + static_cast<long> (0.02 * rate);
            const auto top = std::max_element (from, heard.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
            const auto after = static_cast<double> (top - heard.begin()) / rate;
            INFO (tempo << " BPM, " << capsule::echoBeats[time] << " beats: heard after " << after << " s");
            CHECK (std::abs (*top) > 0.01f);
            CHECK (std::abs (after - capsule::echoBeats[time] * 60.0 / tempo) < 0.01);
        }
}

TEST_CASE ("Each voice has three dials: each changes its sound, and no other voice's", "[capsule]")
{
    const std::array<std::array<const params::FloatParameter*, 3>, 5> dials { {
        { &capsule::param::gutFinger, &capsule::param::gutBody, &capsule::param::gutRing },
        { &capsule::param::steelPlace, &capsule::param::steelLean, &capsule::param::steelRing },
        { &capsule::param::windBreath, &capsule::param::windAir, &capsule::param::windVibrato },
        { &capsule::param::tineVoicing, &capsule::param::tineDistance, &capsule::param::tineBell },
        { &capsule::param::stringVoicing, &capsule::param::stringDistance, &capsule::param::stringRing },
    } };
    const auto heard = [] (std::size_t voice, const Values& turned) {
        Rig rig;
        rig.values = turned;
        rig.values["sound"] = static_cast<float> (voice);
        rig.values["delay"] = rig.values["reverb"] = 0.0f;
        rig.play (0.05);
        rig.press ("play_1");
        return rig.play (4.0);
    };
    const auto apart = [] (const std::vector<float>& a, const std::vector<float>& b) {
        auto between = 0.0, all = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            between += static_cast<double> ((a[i] - b[i]) * (a[i] - b[i]));
            all += static_cast<double> (a[i] * a[i]);
        }
        return std::sqrt (between / all);
    };
    for (std::size_t voice = 0; voice < dials.size(); ++voice)
    {
        const auto plain = heard (voice, {});
        for (std::size_t knob = 0; knob < 3; ++knob)
        {
            const auto* dial = dials[voice][knob];
            CHECK (std::string (capsule::Capsule::midiShared[knob][voice]) == dial->id);   // one CC, in the order of the voices
            for (const auto end : { dial->minimum, dial->maximum })
            {
                INFO (dial->id << " at " << end);
                const auto turned = heard (voice, { { dial->id, end } });
                CHECK (loudest (turned) > 0.02f);
                const auto far = apart (plain, turned);
                INFO (dial->id << " at " << end << ": " << far);
                CHECK (far > 0.005);   // Air and Bell start low, so their bottom ends are only a little quieter
            }
        }
        Values others;
        for (std::size_t other = 0; other < dials.size(); ++other)
            if (other != voice)
                for (const auto* dial : dials[other])
                    others[dial->id] = dial->maximum;
        CHECK (heard (voice, others) == plain);
    }
}

TEST_CASE ("A project opens with its melody, and silent", "[capsule]")
{
    Rig a (3u);
    a.press ("roll");
    a.press ("play_3");
    const auto kept = a.saved();
    Rig b (99u);
    CHECK (b.shown ("song") != a.shown ("song"));
    b.capsule->loadData (kept);
    CHECK (b.shown ("song") == a.shown ("song"));
    CHECK (b.saved() == kept);
    CHECK (loudest (b.play (1.0)) < 1e-6f);
    CHECK (b.state (atTune) == 2.0f);
    b.capsule->loadData ({});
    CHECK (b.saved() == kept);
}

TEST_CASE ("The host's buffer size changes nothing", "[capsule]")
{
    std::vector<float> first;
    for (const auto block : { 32, 128, 1024 })
    {
        Rig rig;
        rig.play (1024.0 / rate, block);
        rig.values["play_1"] = 1.0f;
        const auto heard = rig.play (3.0, block);
        if (first.empty())
            first = heard;
        auto apart = 0.0f;
        for (std::size_t i = 0; i < heard.size(); ++i)
            apart = std::max (apart, std::abs (heard[i] - first[i]));
        CHECK (apart < 1e-6f);
    }
}

TEST_CASE ("It carries on when the host prepares it again", "[capsule]")
{
    Rig a, b;
    a.press ("play_1");
    b.press ("play_1");
    b.capsule->prepare (rate, settingsFrom (b.values));
    CHECK (a.play (1.0) == b.play (1.0));
}

TEST_CASE ("What comes in goes through, and Input Mute stops it", "[capsule]")
{
    Rig rig;
    rig.values["delay"] = rig.values["reverb"] = 0.0f;
    rig.play (0.5);
    CHECK (std::abs (rig.play (0.2, 256, 0.25f).back() - 0.25f) < 0.01f);
    rig.values["input_mute"] = 1.0f;
    rig.play (0.5, 256, 0.25f);
    CHECK (std::abs (rig.play (0.1, 256, 0.25f).back()) < 1e-4f);
}

TEST_CASE ("Nothing makes it blow up", "[capsule]")
{
    for (const auto at : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        INFO (at);
        capsule::Capsule plugin (7u);
        std::mt19937 random (11);
        std::uniform_real_distribution<float> any (0.0f, 1.0f);
        Values values;
        plugin.prepare (at, settingsFrom (values));
        std::vector<float> left (256), right (256);
        for (int block = 0; block < static_cast<int> (6.0 * at / 256.0); ++block)
        {
            if (block % 20 == 0)
            {
                for (const auto* p : capsule::param::floats)
                    values[p->id] = any (random) < 0.3f ? p->maximum : p->minimum + any (random) * (p->maximum - p->minimum);
                for (const auto* p : capsule::param::stepped)
                    values[p->id] = std::floor (any (random) * static_cast<float> (p->count) * 0.999f);
                for (const auto* p : capsule::param::bools)
                    values[p->id] = any (random) < 0.3f ? 1.0f : 0.0f;
                plugin.setTempo (static_cast<double> (40.0f + 200.0f * any (random)));
            }
            for (std::size_t i = 0; i < left.size(); ++i)
                left[i] = right[i] = any (random) - 0.5f;
            plugin.process (left.data(), right.data(), 256, settingsFrom (values));
            plugin.takeMoves ([&] (const auto& p, float value) { values[p.id] = value; });
            for (std::size_t i = 0; i < left.size(); ++i)
                REQUIRE ((isFinite (left[i]) && isFinite (right[i]) && std::abs (left[i]) <= 1.0f && std::abs (right[i]) <= 1.0f));
        }
    }
}
