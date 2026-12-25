# SPEC

What the plugin does. Human-owned: agents propose changes in a PR description, and a human
edits this file (CONTRIBUTING.md).

## What it is

A melody maker played live from pads, beside somebody reading. It makes its own melodies, plays them on its own voices, and shares its
delay and room with what comes in.

## Targets

Bitwig on Linux for playing live (VST3), after ForeHead Looper on the voice's track. Logic Pro on a Mac for trying it (AU). Played
from a Novation Launchpad Mini MK3.

## Fixed identifiers

Name MelodyMKR, bundle `com.ruminationlab.melodymkr`, codes `Mmkr` and `Rmlb`. Fixed once released.

## Parameters

`Parameters.h`, listed in [CONTROLS.md](CONTROLS.md). The pads and Fine aren't saved. The melody is, as the capsule's own data: one
number for the song, its key, and which of the three was on.

## The melodies

- One 20-bit number is one song: a question, its answer, and both in two bars. The same number is always the same song (`Hooks.h`).
- The answer has the question's rhythm, and comes home. Three times in five it starts one step of the scale lower
  (two semitones as a rule), once in five well below, as a lower voice, and once in five on the question's own note.
- A press starts at once: two bars of melody, two of silence, round and round until End. The riff never changes; the deep note under
  it does, over four rounds.
- Dice throws a new song in another key. While one is going, the new one is in a key close to the last.
- **Only the green pads start a melody.** Dice, a scale and a voice make no sound of their own: the count goes on, and they are heard from
  the next note that is due. The deep note changes with that note. Stopped, they are silent.
- Hold pulses the note it is on, four times a beat, and the tune goes on unheard underneath.
- End takes it home: the ending always falls to the home note. Pressed again, at any time after, it stops at once: every note is let go and
  only the delay and the room are left.
- Mood changes the scale and keeps the melody. Of the slider, only where it stops counts.
- The tempo is the host's, 88 if it gives none. It doesn't follow the host's play and stop, or its bar lines.

## Signal path

1. Input and Input Mute. What comes in goes straight through.
2. The melody and its deep note, on the voice chosen; then Level.
3. A delay of a dotted eighth, for the melody and a little of the input, never the deep note. Then the room, for all of it.
4. The delay and the room step back a little while there is somebody speaking. A ceiling just under 0 dB.

It is 128 samples late, and works in blocks of 128 whatever the host's are.

## Not in yet

The Launchpad's lights.

## MIDI control

As the code does it today (`engine/MidiLearn.h`, `params/MidiMap.h`, `midi/MidiMap.cmake`,
`PluginProcessor.cpp`, `ui/midi.js`).

**Messages.** Only Control Change messages (status `0xBn`) are read, on all 16 channels.
Notes and every other message are ignored. The AU is a MIDI-controlled effect (`aumf`) so
that it receives MIDI at all.

**Thread.** A CC changes its parameter on the audio thread, inside `processBlock` (and
`processBlockBypassed`, so MIDI works while bypassed), as each CC arrives. The change is a
plain `setValueNotifyingHost` with no change gesture, made only when the value differs, so
a VST3 host hears about it through that process call's output parameter changes. The message
thread never moves a parameter for MIDI: on a 10 ms timer it installs a mapping that MIDI
learn has caught, and it answers the UI (arm, cancel, forget, list). The audio-thread side
is lock-free and does not allocate.

**Default map.** The capsule's `midi-map.json` (`source/capsules/<name>/midi-map.json`) gives
every host parameter one default CC, which works on any channel, or none (`"cc": null`). The configure step stops if the file is malformed: `channel` must be `all`,
`message` must be `cc`, each kind must be one of `continuous`, `toggle`, `trigger` or
`choice`, each CC must be 0 to 127, no id or CC may appear twice, a choice needs at least two
`options`, `values: "pedal"` is allowed only on a choice, and `reaction` may only be
`continuous` on a choice or `momentary` on a toggle or trigger. The build then stops if the
map and the parameter table disagree: every parameter needs an entry of a matching kind
(a float knob `continuous`, a stepped knob a `choice` with the same number of options, an
on/off control a `toggle` or `trigger`), and there must be no entry left over. At most 512
controls.

**How a CC moves each kind of control.**

| Kind | Reaction |
|---|---|
| continuous | Value 0 to 127 maps linearly across the range; the control jumps to it (no pickup). While a capsule's fine button (`midiFine`) is held, it moves from where it is, 12 times less; after that it goes on from there at full speed until the knob reaches either end |
| choice | 0 to 127 split evenly between the positions |
| choice, `values: "pedal"` | 0 to 1, 2, above 2 pick the three positions; a press (0 then 127) steps to the next and wraps; the release (127 then 0) is ignored |
| toggle | Flips on each press: the value crossing from below 64 to 64 or above. The release is ignored |
| trigger | Set on at 64 or above; the release is ignored, so turning it off again is up to the code that acts on it |
| `reaction: "continuous"` on a choice | As continuous; the plugin rounds |
| `reaction: "momentary"` on a toggle or trigger | On while held: 64 or above on, below 64 off |

**MIDI learn.** Right-click (or Ctrl-click) a control and choose MIDI Learn. The first CC to
arrive, by channel and number, is mapped to it; that CC, and more on the same CC until the
mapping is installed, does not move the control. Arming another control disarms the first.
Choosing Cancel MIDI Learn, right-clicking the armed control again, or pressing Escape
cancels. Learning a control again replaces its learned mapping. One CC may drive several
controls. The menu also forgets one control's mapping, or all of them.

**Learned and default together.** A learned CC (that channel and number) moves only the
controls learned on it. A control with a learned mapping no longer follows its default CC on
any channel. A default CC still moves its control on every channel where nothing is learned
on that CC. Forgetting gives the default back.

**Saved with the project.** Learned mappings are saved in the plugin state beside the
parameters (`<MIDI_MAP><MAP param channel cc/></MIDI_MAP>`, channel 1 to 16). On load, entries
naming an unknown parameter or an out-of-range channel or CC are skipped; a state with no
mappings loads with none.

## State

## UI

## Out of scope
