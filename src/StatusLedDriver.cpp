#include "StatusLedDriver.h"

#include <Arduino.h>

#include "BuildTarget.h"
#include "PinSetup.h"

namespace SQM
{
    namespace StatusLedDriver
    {
        namespace
        {
            bool ledPinFree()
            {
                const Board::PinMap &pins = PinSetup::running();
                for (size_t i = 0; i < Board::FUNCTION_COUNT; ++i)
                    if (pins.pin(static_cast<Board::Function>(i)) == Board::S3_STATUS_LED)
                        return false;
                return true;
            }
        } // namespace

        void update(const StatusLed::Inputs &in, uint32_t nowMs)
        {
            if (!BuildTarget::S3ETH || PinSetup::board() != Board::BoardId::Esp32S3Eth)
                return;
            static const bool usable = ledPinFree(); // the pins in effect don't change until a restart
            if (!usable)
                return;
            static bool written = false;
            static StatusLed::Colour last;
            const StatusLed::Colour now = StatusLed::colourFor(StatusLed::codeFor(in), in.percent, nowMs);
            if (written && now == last)
                return;
            rgbLedWrite(Board::S3_STATUS_LED, now.r, now.g, now.b); // one WS2812 (GRB order handled by the core)
            last = now;
            written = true;
        }
    } // namespace StatusLedDriver
} // namespace SQM
