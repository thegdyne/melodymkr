# MelodyMKR

A melody maker you play from pads, by Rumination Lab. It makes a question and its answer, plays them for two bars, leaves two bars
of silence, and goes round until you end it. It has its own voices, delay and room, and a voice coming in shares them.

Five voices: Gut, Steel, Wind, Tine and String. Not released yet.

## Build it on a Mac

Quit your DAW, paste this into Terminal, then open the DAW again:

```bash
git clone --recursive https://github.com/thegdyne/melodymkr.git ~/src/melodymkr && cd ~/src/melodymkr && scripts/build-local.sh
```

It installs the AU and the VST3 for you only. The first build takes a while.

## Set it up

**In Logic,** make a new software instrument track. In its Instrument slot, choose **AU MIDI-controlled Effects**, **Rumination
Lab**, **MelodyMKR**. To put a voice through it, pick the voice's track in **Side Chain** in the plugin window's header.

**In Bitwig,** put it on an instrument track, after whatever it should share its delay and room with.

It takes its tempo from the project, and plays whether or not the project is playing.

## Play it

1. Press **Question**. It starts at once.
2. Press **Answer** or **Both** while it goes, and it changes to that one.
3. Press **Dice** for a new one. While one is going it carries on in time, and the new one takes over from its next note.
4. Slide **Mood**: the same melody in a brighter or a darker scale.
5. Hold **Hold** to pulse the note it is on.
6. Press **End** to take it home. Press it again to stop at once.
7. Pick an **Instrument**, and turn its three dials. Each voice has its own three and keeps them. Double-click one to put it back.

With another of these plugins beside it, give each its own MIDI channel: right-click the panel, **MIDI Channel** (docs/MIDI.md).

With the plugin's window in front: 1, 2, 3, D, H, E, and up and down for Mood. Every control has a MIDI CC
([docs/CONTROLS.md](docs/CONTROLS.md)), on any channel.

## More

- [What it does, exactly](docs/SPEC.md)
- [How the code works](docs/ARCHITECTURE.md)

Made with [open-starter](https://github.com/thegdyne/open-starter). Licensed AGPL-3.0-or-later. Tine's sound follows NACHTEULE by
Errorkit, GPL-3.0-or-later: see `source/capsules/melodymkr/Tine.h`.
