#pragma once

// The carrier v2.0's RGB status LED on the ESP32-S3-ETH (spec 054): writes
// the colour lib/RoofIoLogic's StatusLed chooses. Nothing on other boards.

#include <cstdint>

#include "RoofTypes.h"

namespace SQM
{
    namespace StatusLedDriver
    {
        // Main loop, each pass: the roof's state, whether a hold keeps it from
        // opening, and the brightness (ui.statusLedPercent). Written only when
        // the colour changes; nothing unless the board in effect is the
        // ESP32-S3-ETH and no roof function uses the LED's GPIO.
        void update(Roof::State state, bool held, uint8_t percent, uint32_t nowMs);
    } // namespace StatusLedDriver
} // namespace SQM
