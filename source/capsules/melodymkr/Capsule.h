#pragma once

#include "../../library/rumination-lab/sound/Input.h"
#include "../../library/rumination-lab/sound/Seed.h"
#include "Parameters.h"
#include "Sound.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// MelodyMKR: a melody maker played from pads, with its own voices, delay and room. What comes in goes through it, so a voice and
// the riff share the delay and the room. Hooks.h makes the melodies, Player.h plays them, Plucked.h, Wind.h and Tine.h sound them and Sound.h mixes.
// The page is ui/index.html, the sketch it came from handoff/sketch.html (Undersong, sketch 30).
//
// Everything is done here, so the pads work from a controller with the window closed.
//
// Sound.h works in blocks of 128 samples, whatever the host sends, so the host's buffer size doesn't change the sound.
namespace capsule
{
// The window's opening size: the page's panel, which scales itself to fit (Lab.fit).
inline constexpr int editorWidth = 1120;
inline constexpr int editorHeight = 736;

inline constexpr std::size_t melodyCount = 3;
inline constexpr std::array<const params::BoolParameter*, melodyCount> melodyPads { &param::play1, &param::play2, &param::play3 };
inline constexpr std::array<const params::BoolParameter*, 4> scalePads { &param::mood1, &param::mood2, &param::mood3, &param::mood4 };
inline constexpr std::array<const params::BoolParameter*, padVoices> voicePads { &param::sound1, &param::sound2, &param::sound3, &param::sound4, &param::sound5 };

struct Settings
{
    Mix mix;
    double inputDb = 0.0;
    bool inputMuted = false;
    std::size_t scale = 2, voice = tine;
    std::array<bool, melodyCount> melody {};
    std::array<bool, scalePads.size()> scales {};
    std::array<bool, padVoices> voices {};
    bool dice = false, end = false, hold = false;
};

class Capsule
{
public:
    // Each copy of the plugin has its own seed, so a new one opens with a melody of its own.
    Capsule() : Capsule (rumination::freshSeed()) {}
    explicit Capsule (std::uint32_t seed) : thrower (seed), sound (std::make_unique<Sound>()) { throwDice (false); }

    static constexpr int latencySamples = static_cast<int> (Sound::blockSize);
    // The melody goes on by itself, so the host mustn't stop asking for it. An hour, not infinity: release builds use fast maths.
    static constexpr double tailSeconds = 3600.0;
    // Only presses, and Fine, aren't saved.
    static constexpr std::array notSaved {
        param::play1.id, param::play2.id, param::play3.id, param::roll.id, param::quiet.id, param::hold.id, param::mood1.id, param::mood2.id,
        param::mood3.id, param::mood4.id, param::sound1.id, param::sound2.id, param::sound3.id, param::sound4.id, param::sound5.id, param::fine.id
    };
    static constexpr const params::BoolParameter* midiFine = &param::fine;
    // Three knobs on the controller, for the dials of the voice that is on: in the order of the voices.
    static constexpr const params::SteppedParameter* midiSelector = &param::sound;
    static constexpr std::array midiShared {
        std::array { param::gutFinger.id, param::steelPlace.id, param::windBreath.id, param::tineVoicing.id, param::stringVoicing.id },
        std::array { param::gutBody.id, param::steelLean.id, param::windAir.id, param::tineDistance.id, param::stringDistance.id },
        std::array { param::gutRing.id, param::steelRing.id, param::windVibrato.id, param::tineBell.id, param::stringRing.id }
    };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto isOn = [&] (const auto& button) { return get (button) >= 0.5f; };
        const auto index = [&] (const params::SteppedParameter& choice) { return static_cast<std::size_t> (std::clamp (static_cast<int> (std::lround (get (choice))), 0, choice.count - 1)); };
        const auto part = [&] (const params::FloatParameter& p) { return static_cast<double> (get (p)) / 100.0; };

        Settings s;
        s.mix.levelDb = static_cast<double> (get (param::level));
        s.mix.delay = part (param::delay);
        s.mix.echoBeats = echoBeats[index (param::delayTime)];
        s.mix.reverb = part (param::reverb);
        s.mix.size = part (param::size);
        const auto seconds = [&] (const params::FloatParameter& p) { return static_cast<double> (get (p)); };
        s.mix.strings = { part (param::gutFinger), part (param::gutBody), seconds (param::gutRing), part (param::steelPlace), part (param::steelLean), seconds (param::steelRing) };
        s.mix.wind = { part (param::windBreath), part (param::windAir), part (param::windVibrato) };
        s.mix.tine = { part (param::tineVoicing), part (param::tineDistance), part (param::tineBell), 1.0 };
        s.mix.string = { part (param::stringVoicing), part (param::stringDistance), 0.0, seconds (param::stringRing) };
        s.inputDb = static_cast<double> (get (param::inputLevel));
        s.inputMuted = isOn (param::inputMute);
        s.scale = scales.size() - 1 - index (param::mood);
        s.voice = index (param::sound);
        for (std::size_t i = 0; i < melodyCount; ++i)
            s.melody[i] = isOn (*melodyPads[i]);
        for (std::size_t i = 0; i < scalePads.size(); ++i)
            s.scales[i] = isOn (*scalePads[i]);
        for (std::size_t i = 0; i < padVoices; ++i)
            s.voices[i] = isOn (*voicePads[i]);
        s.dice = isOn (param::roll);
        s.end = isOn (param::quiet);
        s.hold = isOn (param::hold);
        return s;
    }

    void prepare (double newRate, const Settings& settings)
    {
        input.prepare (newRate, settings.inputDb, settings.inputMuted);
        // Prepared again at the same rate (the host's buffer size changed, or it restarted the audio), it plays on.
        if (! prepared || std::abs (newRate - rate) > 0.5)
        {
            rate = newRate;
            sound = std::make_unique<Sound>();
            sound->prepare (rate);
            for (auto* block : { &inLeft, &inRight, &outLeft, &outRight })
                block->fill (0.0);
            filled = 0;
            prepared = true;
        }
        // A pad held down now isn't a press, so opening a project starts nothing.
        was = settings;
        scale = settings.scale;
        voice = settings.voice;
        pressed = Player::none;
        settling = 0;
        moveScale = moveVoice = false;
        lay();
    }

    void setTempo (double beatsPerMinute) noexcept { tempo = std::clamp (beatsPerMinute, 40.0, 240.0); }

    // In place, stereo.
    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        input.set (settings.inputDb, settings.inputMuted);
        press (settings, samples);
        auto peakLeft = 0.0f, peakRight = 0.0f;
        for (int i = 0; i < samples; ++i)
        {
            const auto in = input.tick ({ left[i], right[i] });
            inLeft[filled] = static_cast<double> (in.left);
            inRight[filled] = static_cast<double> (in.right);
            left[i] = static_cast<float> (outLeft[filled]);
            right[i] = static_cast<float> (outRight[filled]);
            peakLeft = std::max (peakLeft, std::abs (left[i]));
            peakRight = std::max (peakRight, std::abs (right[i]));
            if (++filled == Sound::blockSize)
            {
                filled = 0;
                sound->process (inLeft, inRight, outLeft, outRight, { pressed, settings.hold, voice, tempo }, settings.mix);
                pressed = Player::none;
                show();
            }
        }
        input.publish();
        raise (shownPeaks[0], peakLeft);
        raise (shownPeaks[1], peakRight);
    }

    // A scale's pad and a voice's pad move the slider and the switch.
    template <typename Out>
    void takeMoves (Out&& out) noexcept
    {
        if (moveScale)
            out (param::mood, static_cast<float> (scales.size() - 1 - scale));
        if (moveVoice)
            out (param::sound, static_cast<float> (voice));
        moveScale = moveVoice = false;
    }

    // The melody that is on, so that a project opens with it: which song, in which key, and which of the three.
    void saveData (std::vector<std::uint8_t>& out) const
    {
        const auto now = saved.load (std::memory_order_relaxed);
        out = { 1, static_cast<std::uint8_t> (now), static_cast<std::uint8_t> (now >> 8), static_cast<std::uint8_t> (now >> 16), static_cast<std::uint8_t> (now >> 24) };
    }
    void loadData (std::span<const std::uint8_t> data)
    {
        if (data.size() < 5 || data[0] != 1)
            return;
        const auto now = static_cast<std::uint32_t> (data[1]) | static_cast<std::uint32_t> (data[2]) << 8 | static_cast<std::uint32_t> (data[3]) << 16 | static_cast<std::uint32_t> (data[4]) << 24;
        number = now & (hooks::Thrower::numbers - 1);
        key = static_cast<int> (std::min<std::uint32_t> (now >> 20 & 15u, 11));
        chosen = std::min<std::size_t> (now >> 24 & 3u, melodyCount - 1);
        song = hooks::songOf (number);
        keep();
        lay();
    }

    // For the page, from the message thread.
    template <typename Out>
    void live (Out&& out)
    {
        const std::array peaks { shownPeaks[0].exchange (0.0f, std::memory_order_relaxed), shownPeaks[1].exchange (0.0f, std::memory_order_relaxed) };
        out ("out", peaks);
        out ("in", input.takePeaks());
        const auto send = [&out] (const char* name, const auto& shown) {
            std::array<float, std::tuple_size_v<std::remove_cvref_t<decltype (shown)>>> values {};
            for (std::size_t i = 0; i < values.size(); ++i)
                values[i] = shown[i].load (std::memory_order_relaxed);
            out (name, std::span<const float> (values));
        };
        send ("song", shownSong);
        send ("ends", shownEnds);
        send ("state", shownState);
    }

private:
    template <std::size_t count>
    using Shown = std::array<std::atomic<float>, count>;

    void throwDice (bool isClose) noexcept
    {
        number = thrower.next();
        key = thrower.nextKey (key, isClose);
        song = hooks::songOf (number);
        keep();
    }
    void keep() noexcept { saved.store (number | static_cast<std::uint32_t> (key) << 20 | static_cast<std::uint32_t> (chosen) << 24, std::memory_order_relaxed); }

    // The three melodies, in the key and scale there are now, for the player and the page.
    void lay() noexcept
    {
        ++laid;
        std::size_t at = 0;
        const auto put = [&] (double v) { shownSong[at++].store (static_cast<float> (v), std::memory_order_relaxed); };
        put (static_cast<double> (song.kind));
        put (key);
        put (static_cast<double> (scale));
        for (std::size_t i = 0; i < melodyCount; ++i)
        {
            const auto tune = Laid::of (song.tunes[i], key, scale, laid);
            sound->player.setTune (i, tune);
            put (static_cast<double> (tune.notes.count));
            for (std::size_t n = 0; n < hooks::mostNotes; ++n)
            {
                const auto isThere = n < tune.notes.count;
                put (isThere ? tune.notes[n].beat : 0.0);
                put (isThere ? tune.midi (tune.notes[n].rung) : 0.0);
            }
        }
    }

    void press (const Settings& now, int samples) noexcept
    {
        const auto isPressed = [] (bool is, bool before) { return is && ! before; };
        // The slider and the switch, by hand or by the host.
        // A fader slides through the scales on its way, so only where it stops counts.
        auto newScale = scale;
        if (now.scale != was.scale)
            settling = static_cast<int> (settleSeconds * rate);
        else if (settling > 0 && (settling -= samples) <= 0)
            newScale = now.scale;
        if (now.voice != was.voice)
            voice = now.voice;
        for (std::size_t i = 0; i < scalePads.size(); ++i)
            if (isPressed (now.scales[i], was.scales[i]))
            {
                newScale = i;
                moveScale = true;
                settling = 0;
            }
        for (std::size_t i = 0; i < padVoices; ++i)
            if (isPressed (now.voices[i], was.voices[i]))
            {
                voice = i;
                moveVoice = true;
            }
        const auto isDice = isPressed (now.dice, was.dice);
        if (isDice)
            throwDice (sound->player.isRunning());   // it goes on in time: only the green pads start one
        if (isDice || newScale != scale)
        {
            scale = newScale;
            lay();
        }
        for (std::size_t i = 0; i < melodyCount; ++i)
            if (isPressed (now.melody[i], was.melody[i]))
            {
                chosen = i;
                pressed = static_cast<int> (i);
                keep();
            }
        if (isPressed (now.end, was.end))
            pressed = Player::endPad;
        was = now;
    }

    void show() noexcept
    {
        const auto now = sound->player.shown();
        const std::array<double, states> values {
            std::fmod (now.beat, 4.0), static_cast<double> (now.running ? now.tune : chosen), now.running ? 1.0 : 0.0, static_cast<double> (now.round), now.playing ? 1.0 : 0.0,
            now.ending ? 1.0 : 0.0, now.waitsForEnd ? 1.0 : 0.0, static_cast<double> (now.note), static_cast<double> (now.hold), static_cast<double> (now.pulses % 1000),
            now.beat - now.start, std::fmod (now.start, 4.0), now.span, static_cast<double> (voice), tempo
        };
        for (std::size_t i = 0; i < states; ++i)
            shownState[i].store (static_cast<float> (values[i]), std::memory_order_relaxed);
        const auto& ends = sound->player.endingNotes();
        for (std::size_t i = 0; i < shownEnds.size() / 2; ++i)
        {
            const auto isThere = now.ending && i < ends.count && ends[i].isTune;
            shownEnds[2 * i].store (isThere ? static_cast<float> (ends[i].at) : -1.0f, std::memory_order_relaxed);
            shownEnds[2 * i + 1].store (isThere ? static_cast<float> (ends[i].midi) : 0.0f, std::memory_order_relaxed);
        }
    }

    static void raise (std::atomic<float>& peak, float value) noexcept
    {
        auto now = peak.load (std::memory_order_relaxed);
        while (value > now && ! peak.compare_exchange_weak (now, value, std::memory_order_relaxed)) {}
    }

    hooks::Thrower thrower;
    std::uint32_t number = 0;
    static constexpr double settleSeconds = 0.13;
    int settling = 0, key = 9, laid = 0, pressed = Player::none;
    std::size_t chosen = 0, scale = 2, voice = tine;
    hooks::Song song {};
    std::atomic<std::uint32_t> saved { 0 };

    double rate = 48000.0, tempo = 88.0;
    bool prepared = false, moveScale = false, moveVoice = false;
    Settings was {};
    rumination::Input input;
    std::unique_ptr<Sound> sound;
    Sound::Block inLeft {}, inRight {}, outLeft {}, outRight {};
    std::size_t filled = 0;

    static constexpr std::size_t states = 15;
    std::array<std::atomic<float>, 2> shownPeaks {};
    Shown<3 + melodyCount * (1 + 2 * hooks::mostNotes)> shownSong {};
    Shown<16> shownEnds {};
    Shown<states> shownState {};
};
}
