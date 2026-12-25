#pragma once

#include "Hooks.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// The player: what the pads do, and when each note is struck. It makes no sound. Each block it is told what is pressed and gives
// a list of what the voices have to do. Two bars of melody and two of silence, from a green pad until End. A green pad starts at
// once, not on the host's next bar, so it counts beats of its own, at the host's tempo.
//
// It is the sketch's own (handoff/sketch.html), rule for rule, and tests/MelodyMkr.cpp holds it to the sketch's notes.
namespace capsule
{
// The voices, in the order of the pads. The deep note has an instrument of its own, so that the melody never takes its string.
enum Voice : std::size_t { gut, steel, wind, tine, string, lowStrings, lowTines, voiceCount };
inline constexpr std::size_t padVoices = 5;

inline constexpr std::array<const char*, 12> keyNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

struct Scale
{
    std::array<int, 7> steps;                          // semitones from the root
    std::array<std::array<int, 4>, 2> deep;            // the deep note of each of four rounds. Which of the two goes with the key
};
// Bright to dark: Mixolydian, Dorian, Minor, Phrygian.
inline constexpr std::array<Scale, 4> scales { {
    { { 0, 2, 4, 5, 7, 9, 10 }, { { { 0, 9, 5, 10 }, { 0, 10, 5, 0 } } } },
    { { 0, 2, 3, 5, 7, 9, 10 }, { { { 0, 3, 10, 5 }, { 0, 10, 5, 0 } } } },
    { { 0, 2, 3, 5, 7, 8, 10 }, { { { 0, 8, 3, 10 }, { 0, 8, 10, 0 } } } },
    { { 0, 1, 3, 5, 7, 8, 10 }, { { { 0, 8, 3, 10 }, { 0, 8, 10, 0 } } } }
} };
inline constexpr std::size_t phrygian = 3;

// A melody in a key and a scale: which rung of its ladder each note is on.
struct Laid
{
    struct Note
    {
        double beat = 0.0;   // in eighths
        int rung = 0;
        double force = 0.0;
    };
    hooks::List<Note, hooks::mostNotes> notes {};
    int root = 0;            // MIDI
    std::size_t scale = 0;
    int number = 0;          // another one for every change

    static constexpr int home = 21, rungs = 42;   // six octaves of seven rungs. Home is the fourth octave's first, one over the root

    static Laid of (const hooks::Tune& tune, int key, std::size_t scale, int number)
    {
        Laid out;
        out.root = 48 + key > 58 ? 36 + key : 48 + key;
        out.scale = scale;
        out.number = number;
        for (const auto& n : tune)
        {
            // Phrygian is Minor but for its second, so there the riff's sixth goes up to the second over the octave.
            const auto up = scale == phrygian && hooks::detail::inOctave (n.place) == 5 ? 3 : 0;
            out.notes.add ({ n.beat, home + n.place + up, std::round (n.force * 99.0) / 99.0 });
        }
        return out;
    }
    [[nodiscard]] int midi (int rung) const
    {
        const auto at = std::clamp (rung, 0, rungs - 1);
        return root + 12 * (at / 7 - 2) + scales[scale].steps[static_cast<std::size_t> (at % 7)];
    }
};

class Player
{
public:
    static constexpr std::size_t blockSize = 128;
    static constexpr int none = -1, endPad = 10;

    struct Pads
    {
        int pressed = none;    // 0 to 2 a melody, endPad End, in this block
        bool hold = false;
        std::size_t voice = tine;
        double bpm = 88.0;
    };

    // One thing for the voices to do. They are done in order.
    struct Do
    {
        enum class What { strike, release, releaseAll, hush, gone } what = What::strike;
        std::size_t voice = 0, slot = 0;
        std::size_t as = 0;    // which pad's voice the deep note plays with
        int midi = 0;
        double force = 0.0, beats = 0.0;
        bool tongue = false;
    };
    using List = hooks::List<Do, 96>;

    struct Last   // a note of the ending: in quarters from its start
    {
        double at = 0.0;
        int midi = 0;
        double force = 0.0, beats = 0.0;
        bool isTune = false;
    };

    void prepare (double newRate) noexcept { rate = newRate; }
    void setTune (std::size_t which, const Laid& laid) noexcept { asked[which] = laid; }

    // For the page.
    struct Shown
    {
        double beat = 0.0, start = 0.0, span = 0.0;
        int round = 0, note = none, hold = 0;
        std::size_t tune = 0;
        bool running = false, playing = false, ending = false, waitsForEnd = false;
        int pulses = 0;       // how many times Hold has struck
    };
    [[nodiscard]] Shown shown() const noexcept
    {
        const auto in = running ? std::min (3, static_cast<int> (std::floor ((beat - cycle) / bar))) + 1 : 0;
        return { beat, start, span, in, held ? holdIndex : note, held ? holdMidi : 0, tune, running, playing, ending, wantEnd, pulses };
    }
    [[nodiscard]] bool isRunning() const noexcept { return running; }
    [[nodiscard]] const hooks::List<Last, 8>& endingNotes() const noexcept { return ends; }

    // One block of blockSize samples.
    const List& run (const Pads& pads) noexcept
    {
        todo = {};
        const auto step = static_cast<double> (blockSize) / rate * pads.bpm / 60.0;
        const auto band = pads.voice;
        beatsPerSecond = pads.bpm / 60.0;

        if (pads.pressed == endPad)
        {
            want = none;
            if (running)
            {
                if (ending)
                    running = false;   // Hold is taking it home already: then it only has to stay there
                else
                    wantEnd = true;
            }
        }
        else if (pads.pressed >= 0)
        {
            wantEnd = false;
            homeAt = 0.0;
            want = pads.pressed;
        }
        // A melody that is asked for starts now: the count moves on to a bar line, and what was sounding is let go.
        if (want >= 0 && asked[static_cast<std::size_t> (want)].number != 0)
        {
            const auto to = std::ceil (beat / bar - 1e-6) * bar;
            hushBass();
            for (auto& d : due)
                d.at = 0.0;
            windUntil = 0.0;
            held = false;
            beat = to;
            lastBar = -1;
            ending = wantEnd = false;
            homeAt = 0.0;
        }
        const auto nowBar = static_cast<long> (std::floor ((beat + step / 2.0) / bar));
        takeTunes (nowBar, step, band);
        if (nowBar != lastBar)
        {
            lastBar = nowBar;
            onBar (nowBar, band);
        }
        changeVoice (band);
        if (deep)
        {
            if (beat >= deepUntil)
                hushBass();
            else if (playing && ! ending && ! tunes[tune].notes.empty() && deepOf() != deepMidi)
                bass (band);   // it goes with the scale
        }
        heldPad (pads.hold);
        const auto& t = tunes[tune];
        // An answer's last note. A question's isn't home, so it is taken there.
        const auto homeAlready = held && holdIndex == static_cast<int> (t.notes.count) - 1 && (holdFrom - t.root) % 12 == 0;
        if ((wantEnd || (held && ! homeAlready)) && playing && ! ending)
            lateEnding();
        pulse (step, band);
        endNotes (step, band);
        tuneNotes (step, band);
        letGo();
        beat += step;
        return todo;
    }
    [[nodiscard]] bool isHeld() const noexcept { return held; }   // a held note is kept short, or there is no pulse in it

private:
    static constexpr double bar = 4.0, pass = 8.0, roundLength = 16.0, eighth = 0.5, pulseLength = 0.25, breath = 0.32;

    struct Due
    {
        double at = 0.0;
        std::size_t voice = 0, slot = 0;
    };
    void takeTunes (long nowBar, double step, std::size_t band) noexcept
    {
        for (std::size_t i = 0; i < tunes.size(); ++i)
        {
            const auto& next = asked[i];
            auto& t = tunes[i];
            const auto on = playing && i == tune;
            const auto isMood = on && next.root == t.root && next.notes.count == t.notes.count;
            // The scale is heard at once. Another tune in the place of the one that is playing waits for its bar.
            if (next.number == t.number || (on && (ending || (nowBar == lastBar && ! isMood))))
                continue;
            t = next;
            if (! on)
                continue;
            if (! isMood)
                nextNote = static_cast<std::size_t> (std::count_if (t.notes.begin(), t.notes.end(), [&] (const auto& n) { return start + n.beat * eighth < beat - step; }));
            else if (note >= 0)
            {
                // The note that is sounding moves too, if the new scale has another in its place.
                const auto at = static_cast<std::size_t> (note);
                const auto to = t.midi (t.notes[at].rung);
                const auto isLast = at + 1 >= t.notes.count;
                const auto left = start + (isLast ? pass : t.notes[at + 1].beat * eighth) - beat;
                if (held)
                    holdFrom = to;
                else if (to != last && left > 0.2)
                    press (band, to, 0.62, band == wind && isLast ? std::max (0.2, left - 0.5) : left * 0.95, false);
                last = to;
            }
        }
    }

    void onBar (long nowBar, std::size_t band) noexcept
    {
        const auto at = static_cast<double> (nowBar) * bar;
        if (ending)
        {
            if (at - start < span - 0.01)
                return;
            ending = playing = false;
            note = none;
        }
        if (want >= 0)   // a green pad: at once, whatever is playing
        {
            const auto pick = static_cast<std::size_t> (want);
            want = none;
            if (! tunes[pick].notes.empty())
            {
                tune = pick;
                rounds = 0;
                running = true;
                beginPass (at, band);
                return;
            }
        }
        if (playing && at - start > pass - 0.01)
        {
            playing = false;
            note = none;
        }
        // End. Asked for in bar one, bar two is the ending. In bar two, see lateEnding. In the silence, an ending of two bars comes
        // on the next bar.
        if (wantEnd && (! playing || std::abs (at - start - bar) < 1e-9))
        {
            const auto isShort = playing;
            wantEnd = running = false;
            if (! tunes[tune].notes.empty())
            {
                hushBass();
                span = isShort ? 4.0 : 8.0;
                cadence (isShort, isShort);
                ending = true;
                endAt = 0;
                start = at;
                playing = true;
                note = none;
            }
            return;
        }
        if (running && ! playing && at - cycle > roundLength - 0.01 && ! tunes[tune].notes.empty())
            beginPass (at, band);
    }

    void beginPass (double at, std::size_t band) noexcept
    {
        part = rounds++;
        start = cycle = at;
        nextNote = 0;
        note = none;
        playing = true;
        if (held)
            hushBass();
        else
            bass (band);
    }

    // Under each round one deep note, held. Over four rounds they go as chords do, under a riff that stays as it is.
    [[nodiscard]] int deepOf() const noexcept
    {
        const auto& t = tunes[tune];
        return low (t.root + scales[t.scale].deep[static_cast<std::size_t> (t.root % 2)][static_cast<std::size_t> (part % 4)]);
    }
    static int low (int midi) noexcept
    {
        while (midi > 47)
            midi -= 12;
        while (midi < 36)
            midi += 12;
        return midi;
    }
    void hushBass() noexcept
    {
        if (! deep)
            return;
        todo.add ({ Do::What::hush, deepVoice });
        dropDue (deepVoice);
        deep = false;
    }
    // The deep note, for what is left of the two bars. The one before it stops.
    void bass (std::size_t band) noexcept
    {
        hushBass();
        const auto beats = start + pass - 0.1 - beat;
        if (band == wind || beats < 0.5)   // Wind has one breath, so it plays the melody alone
            return;
        deepVoice = band < wind ? lowStrings : lowTines;
        deepMidi = deepOf();
        deepUntil = beat + beats;
        press (deepVoice, deepMidi, 0.62, beats, false, band);
        deep = true;
    }

    // The ending. The tune's own opening once more, a space, then the scale's second note, held, and down one step to home, which is
    // left to ring. Everything falls: home is never above the note the tune had got to. Asked for in bar one, it leaves out the opening.
    void cadence (bool isShort, bool wasPlaying) noexcept
    {
        const auto& t = tunes[tune];
        const auto home = isShort ? 2.0 : 4.0;
        hooks::List<Laid::Note, 3> opening;
        for (const auto& n : t.notes)
            if (n.beat < 5.0)
                opening.add (n);
        const auto from = wasPlaying && last != 0 ? last : t.midi (opening.last().rung);
        auto top = t.root;
        while (top + 12 <= from)
            top += 12;
        const auto under = low (t.root);
        const auto second = scales[t.scale].steps[1];
        ends = {};
        if (! isShort)
            for (std::size_t i = 0; i < opening.count; ++i)
                ends.add ({ opening[i].beat / 2.0, t.midi (opening[i].rung), 0.6,
                            std::min (3.0, (i + 1 < opening.count ? opening[i + 1].beat : 6.0) / 2.0) - opening[i].beat / 2.0, true });
        ends.add ({ 0.0, under + (second == 1 ? 1 : 7), 0.5, home - 0.1, false });   // the fifth, or in Phrygian the note just over home
        ends.add ({ home - 1.0, top + second, 0.62, 0.98, true });
        ends.add ({ home, under, 0.66, home, false });
        ends.add ({ home, top, 0.78, home, true });
        // In order of time, and as they were put in where that is the same. A small list, and nothing here may allocate.
        for (std::size_t i = 1; i < ends.count; ++i)
            for (auto k = i; k > 0 && ends[k].at < ends[k - 1].at; --k)
                std::swap (ends[k], ends[k - 1]);
    }

    // Asked for in bar two, there is only time for the note that leans and home. Pressed on beat one, home is beat three. Later, the
    // one that leans is beat four and home is the very next downbeat. A step whose moment has gone is left out.
    void lateEnding() noexcept
    {
        const auto into = beat - start;
        if (into < bar || tunes[tune].notes.empty())
            return;
        if (homeAt == 0.0)
            homeAt = wantEnd && into <= 5.0 ? 6.0 : 8.0;   // a held pad pulses for as long as it can
        if (into < homeAt - 1.0)
            return;
        const auto isShort = homeAt == 6.0;
        const auto from = isShort ? 1.0 : 3.0;
        start += homeAt - 1.0;
        span = isShort ? 3.0 : 5.0;
        cadence (isShort, true);
        hooks::List<Last, 8> rest;
        for (auto e : ends)
            if (e.at >= from && e.at - from >= beat - start - 0.1)
            {
                e.at -= from;
                rest.add (e);
            }
        ends = rest;
        ending = true;
        hushBass();
        for (auto& d : due)
            d.at = std::min (d.at, beat);
        if (wantEnd)
            running = false;   // from End it stops here; from a held pad it comes round again
        homeAt = 0.0;
        endAt = 0;
        wantEnd = false;
        note = none;
    }

    // Another voice is heard at once: the old one stops, and the note it was on is played again on the new one. With nothing
    // playing, one note, to hear it by.
    void changeVoice (std::size_t band) noexcept
    {
        if (wasVoice == voiceCount)
            wasVoice = band;
        if (band == wasVoice)
            return;
        const auto& t = tunes[tune];
        const auto at = playing ? note : static_cast<int> (t.notes.count) - 1;
        todo.add ({ Do::What::gone, wasVoice });
        dropDue (wasVoice);
        if (at >= 0 && ! ending && ! held && at < static_cast<int> (t.notes.count))   // not in an ending: its notes aren't the tune's
        {
            const auto i = static_cast<std::size_t> (at);
            const auto left = playing ? start + (i + 1 < t.notes.count ? t.notes[i + 1].beat * eighth : t.notes[i].beat * eighth + 2.0) - beat : 2.0;
            if (left > 0.12)
                press (band, t.midi (t.notes[i].rung), 0.7, left * 0.95, true);
        }
        if (deep || wasVoice == wind)   // and so does the deep note
        {
            hushBass();
            if (playing && running && ! ending && ! held)
                bass (band);
        }
        wasVoice = band;
    }

    // Hold: the note he is on, four times a beat. The tune goes on in silence underneath, so letting go drops back in where it has
    // got to. At the end of the two bars it steps home as End does, and then the home note pulses for as long as it is held.
    void heldPad (bool isDown) noexcept
    {
        if (! isDown)
        {
            held = false;
            if (! wantEnd)
                homeAt = 0.0;
            return;
        }
        if (ending && endAt < ends.count)   // an ending always gets home first
        {
            held = false;
            return;
        }
        if (held)
            return;
        const auto& t = tunes[tune];
        const auto from = last != 0 ? last : t.notes.empty() ? 0 : t.midi (t.notes.last().rung);
        if (from == 0)
            return;
        held = true;
        holdFrom = holdMidi = from;
        holdNext = (std::floor (beat / pulseLength + 0.02) + 1.0) * pulseLength;
        holdIndex = playing ? note : none;
    }
    void pulse (double step, std::size_t band) noexcept
    {
        if (! held || beat + step / 2.0 < holdNext)
            return;
        const auto& t = tunes[tune];
        auto near = 0;
        for (int i = 1; i < Laid::rungs; ++i)
            if (std::abs (t.midi (i) - holdFrom) < std::abs (t.midi (near) - holdFrom))
                near = i;
        holdMidi = t.midi (near);
        const auto force = std::fmod (holdNext, 1.0) == 0.0 ? 0.8 : std::fmod (holdNext, 0.5) == 0.0 ? 0.55 : 0.42;
        press (band, holdMidi, force, pulseLength * (band > wind ? 0.4 : 0.6), true);
        holdNext += pulseLength;
        ++pulses;
    }
    void endNotes (double step, std::size_t band) noexcept
    {
        while (ending && endAt < ends.count && beat + step / 2.0 >= start + ends[endAt].at)
        {
            const auto& e = ends[endAt++];
            if (e.isTune)
            {
                last = e.midi;
                note = static_cast<int> (std::count_if (ends.begin(), ends.begin() + endAt, [] (const Last& x) { return x.isTune; })) - 1;
            }
            if (e.isTune || band != wind)
                press (band, e.midi, e.force, e.beats, false);
        }
    }
    void tuneNotes (double step, std::size_t band) noexcept
    {
        const auto& t = tunes[tune];
        while (playing && ! ending && nextNote < t.notes.count
               && beat + step / 2.0 >= start + t.notes[nextNote].beat * eighth - (band == wind && nextNote > 0 ? 0.05 * beatsPerSecond : 0.0))
        {
            const auto i = nextNote++;
            const auto isLast = i + 1 >= t.notes.count;
            const auto midi = t.midi (t.notes[i].rung);
            const auto isAgain = i > 0 && ! wasHeld && t.midi (t.notes[i - 1].rung) == midi;
            if (held)
            {
                wasHeld = true;
                continue;
            }
            wasHeld = false;
            last = midi;
            const auto beats = isLast ? std::min (5.0, pass - t.notes[i].beat * eighth) : std::min (0.75, (t.notes[i + 1].beat - t.notes[i].beat) * eighth);
            press (band, midi, t.notes[i].force, band == wind && isLast ? std::max (0.5, beats - breath * beatsPerSecond) : beats * 0.98, isAgain);
            note = static_cast<int> (i);
        }
    }

    void press (std::size_t voice, int midi, double force, double beats, bool tongue, std::size_t as = voiceCount) noexcept
    {
        const auto slot = counts[voice]++ % 8;
        if (voice == tine || voice == string || voice == lowTines)
            due.add ({ beat + beats, voice, slot });
        if (voice == wind)
        {
            while (midi < 45)
                midi += 12;
            while (midi > 79)
                midi -= 12;
            windUntil = beat + beats;
            windBlows = true;
        }
        todo.add ({ Do::What::strike, voice, slot, as == voiceCount ? voice : as, midi, force, beats, tongue });
    }
    void letGo() noexcept
    {
        hooks::List<Due, 48> keep;
        for (const auto& d : due)
        {
            if (beat < d.at)
                keep.add (d);
            else
                todo.add ({ Do::What::release, d.voice, d.slot });
        }
        due = keep;
        if (windBlows && beat >= windUntil + 0.1)
        {
            windBlows = false;
            todo.add ({ Do::What::releaseAll, wind });
        }
    }
    void dropDue (std::size_t voice) noexcept
    {
        hooks::List<Due, 48> keep;
        for (const auto& d : due)
            if (d.voice != voice)
                keep.add (d);
        due = keep;
    }

    double rate = 48000.0, beatsPerSecond = 88.0 / 60.0;
    std::array<Laid, 3> asked {}, tunes {};
    List todo {};
    hooks::List<Due, 48> due {};
    hooks::List<Last, 8> ends {};
    std::array<std::size_t, voiceCount> counts {};

    double beat = 0.0, start = 0.0, cycle = 0.0, span = 0.0, homeAt = 0.0;
    long lastBar = -1;
    int want = none, rounds = 0, part = 0, note = none, last = 0;
    std::size_t tune = 0, nextNote = 0, endAt = 0, wasVoice = voiceCount;
    bool running = false, playing = false, ending = false, wantEnd = false, wasHeld = false;

    bool held = false;
    int holdFrom = 0, holdMidi = 0, holdIndex = none, pulses = 0;
    double holdNext = 0.0;

    bool deep = false;
    std::size_t deepVoice = lowTines;
    int deepMidi = 0;
    double deepUntil = 0.0;

    double windUntil = 0.0;
    bool windBlows = false;
};
}
