# Controls reference

**Generated from the plugin. Do not edit by hand.** It is regenerated when someone runs this, not on every build, so it can be behind the code:

```bash
scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"
```

How the signal path works: [ARCHITECTURE.md](ARCHITECTURE.md). Default MIDI CCs: the capsule's `midi-map.json` (`source/capsules/<name>/midi-map.json`).

## Every parameter

| Control | Id | Type | Range | Default |
|---|---|---|---|---|
| Level | `level` | Knob | -24 to 12 dB | 0 dB |
| Delay | `delay` | Knob | 0 to 100 % | 35 % |
| Reverb | `reverb` | Knob | 0 to 100 % | 50 % |
| Size | `size` | Knob | 0 to 100 % | 50 % |
| Input | `input_level` | Knob | -24 to 12 dB | 0 dB |
| Mood | `mood` | Steps | Phrygian, Minor, Dorian, Mixolydian | Minor |
| Instrument | `sound` | Steps | Gut, Steel, Wind, Tine, String | Tine |
| Input Mute | `input_mute` | Switch | Off, On | Off |
| Question | `play_1` | Switch | Off, On | Off |
| Answer | `play_2` | Switch | Off, On | Off |
| Both | `play_3` | Switch | Off, On | Off |
| Dice | `roll` | Switch | Off, On | Off |
| End | `quiet` | Switch | Off, On | Off |
| Hold | `hold` | Switch | Off, On | Off |
| Mixolydian | `mood_1` | Switch | Off, On | Off |
| Dorian | `mood_2` | Switch | Off, On | Off |
| Minor | `mood_3` | Switch | Off, On | Off |
| Phrygian | `mood_4` | Switch | Off, On | Off |
| Gut | `sound_1` | Switch | Off, On | Off |
| Steel | `sound_2` | Switch | Off, On | Off |
| Wind | `sound_3` | Switch | Off, On | Off |
| Tine | `sound_4` | Switch | Off, On | Off |
| String | `sound_5` | Switch | Off, On | Off |
| Fine | `fine` | Switch | Off, On | Off |
