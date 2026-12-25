#pragma once

#include "../../params/Params.h"

// Every control on the page (ui/index.html), with the sketch's ids, ranges and defaults (handoff/sketch.html). A percentage is 0
// to 100 here and 0 to 1 on the page, which the plugin doesn't see: they exchange positions.
//
// The pads are buttons. The Launchpad's layout (rig-ctl, layouts/launchpad-mini-mk3/undersong.json) sends their CCs on channel 8.
// Which melody is on isn't a control: it is saved as the capsule's own data (Capsule.h).
namespace capsule::param
{
inline constexpr params::FloatParameter level { "level", "Level", -24.0f, 12.0f, 0.0f, 1.0f, "dB", 1 };
inline constexpr params::FloatParameter delay { "delay", "Delay", 0.0f, 100.0f, 35.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter reverb { "reverb", "Reverb", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter size { "size", "Size", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter inputLevel { "input_level", "Input", -24.0f, 12.0f, 0.0f, 1.0f, "dB", 1 };

// Dark at the bottom of the slider, bright at the top. The scales in Player.h go the other way.
inline constexpr params::SteppedParameter mood { "mood", "Mood", { "Phrygian", "Minor", "Dorian", "Mixolydian" }, 4, 1, 1 };
inline constexpr params::SteppedParameter sound { "sound", "Instrument", { "Gut", "Steel", "Wind", "Tine", "String" }, 5, 3, 1 };

inline constexpr params::BoolParameter inputMute { "input_mute", "Input Mute", false, 1 };
inline constexpr params::BoolParameter play1 { "play_1", "Question", false, 1 };
inline constexpr params::BoolParameter play2 { "play_2", "Answer", false, 1 };
inline constexpr params::BoolParameter play3 { "play_3", "Both", false, 1 };
inline constexpr params::BoolParameter roll { "roll", "Dice", false, 1 };
inline constexpr params::BoolParameter quiet { "quiet", "End", false, 1 };
inline constexpr params::BoolParameter hold { "hold", "Hold", false, 1 };
inline constexpr params::BoolParameter mood1 { "mood_1", "Mixolydian", false, 1 };
inline constexpr params::BoolParameter mood2 { "mood_2", "Dorian", false, 1 };
inline constexpr params::BoolParameter mood3 { "mood_3", "Minor", false, 1 };
inline constexpr params::BoolParameter mood4 { "mood_4", "Phrygian", false, 1 };
inline constexpr params::BoolParameter sound1 { "sound_1", "Gut", false, 1 };
inline constexpr params::BoolParameter sound2 { "sound_2", "Steel", false, 1 };
inline constexpr params::BoolParameter sound3 { "sound_3", "Wind", false, 1 };
inline constexpr params::BoolParameter sound4 { "sound_4", "Tine", false, 1 };
inline constexpr params::BoolParameter sound5 { "sound_5", "String", false, 1 };
inline constexpr params::BoolParameter fine { "fine", "Fine", false, 1 };

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &level, &delay, &reverb, &size, &inputLevel };
inline constexpr std::array stepped { &mood, &sound };
inline constexpr std::array bools { &inputMute, &play1, &play2, &play3, &roll, &quiet, &hold, &mood1, &mood2, &mood3, &mood4,
                                    &sound1, &sound2, &sound3, &sound4, &sound5, &fine };
}
