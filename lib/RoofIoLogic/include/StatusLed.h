#pragma once

// The RoofRoof carrier v2.0's RGB status LED (spec 054): one WS2812 on the
// ESP32-S3-ETH's GPIO42, through a 74HCT125 gate. What it shows, from the
// roof's state; the firmware only writes the colour (src/StatusLedDriver.cpp).

#include <cstdint>

#include "RoofTypes.h"

namespace SQM
{
    namespace StatusLed
    {
        enum class Code : uint8_t
        {
            Off,      // switched off (brightness 0)
            Green,    // closed
            Blue,     // opening or open
            Amber,    // closing, stopped part-way, position unknown, or a hold in force
            Red,      // no usable pin set: nothing is driven
            RedBlink, // a latched fault: a person must clear it
        };

        struct Inputs
        {
            bool pinsValid = false;
            Roof::State state = Roof::State::Unknown;
            bool faultLatched = false;
            bool held = false; // a stand-down or weather hold is counting
            uint8_t percent = 10;
        };

        struct Colour
        {
            uint8_t r = 0;
            uint8_t g = 0;
            uint8_t b = 0;
            bool operator==(const Colour &o) const { return r == o.r && g == o.g && b == o.b; }
            bool operator!=(const Colour &o) const { return !(*this == o); }
        };

        constexpr uint8_t MAX_PERCENT = 15;
        constexpr uint32_t BLINK_HALF_PERIOD_MS = 500;

        Code codeFor(const Inputs &in);
        // The colour now: scaled to `percent` (capped at MAX_PERCENT; a lit
        // channel never rounds down to 0), dark in the off half of a blink.
        Colour colourFor(Code code, uint8_t percent, uint32_t nowMs);
        const char *codeName(Code code);
    } // namespace StatusLed
} // namespace SQM
