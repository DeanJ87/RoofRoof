#pragma once

// The carrier v2.0's RGB status LED on the ESP32-S3-ETH (spec 054): writes
// the colour lib/RoofIoLogic's StatusLed chooses. Nothing on other boards.

#include <cstdint>

#include "StatusLed.h"

namespace SQM
{
    namespace StatusLedDriver
    {
        // Main loop, each pass: written only when the colour changes. Does
        // nothing unless the board in effect is the ESP32-S3-ETH and no roof
        // function uses the LED's GPIO.
        void update(const StatusLed::Inputs &in, uint32_t nowMs);
    } // namespace StatusLedDriver
} // namespace SQM
