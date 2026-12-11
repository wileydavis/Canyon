#pragma once
// What SF-000's stage asks of an engine, for a stage that has Canyon's behind it. In SF-000 a knob's lights can
// follow one of the engine's controls by themselves (Parts::Knob::ctl); Canyon's desk says what every light is each
// time it gives the stage its parts, so nothing follows anything here and ctl stays -1. The one thing that is
// read live is how loud the kick is, for the glow under the case when it is set to beat with it.
#include <atomic>

namespace sf0
{
namespace cx { constexpr int kCount = 0; }
enum class Kind { Knob, Bipolar, List, Toggle, Hold };
class Engine
{
public:
    float handShown (int) const { return 0.0f; }
    bool teachHolds (int) const { return false; }
    bool isGliding (int) const { return false; }
    float target (int) const { return -1.0f; }
    std::atomic<float> laneDb[1] { { -100.0f } };      // the kick's level, dB (falling 30 dB a second after a hit)
};
} // namespace sf0
