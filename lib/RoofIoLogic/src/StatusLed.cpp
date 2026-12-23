#include "StatusLed.h"

namespace SQM
{
    namespace StatusLed
    {
        namespace
        {
            Colour full(Code code)
            {
                switch (code)
                {
                case Code::Green:
                    return Colour{0, 255, 0};
                case Code::Blue:
                    return Colour{0, 0, 255};
                case Code::Amber:
                    return Colour{255, 110, 0};
                case Code::Red:
                case Code::RedBlink:
                    return Colour{255, 0, 0};
                default:
                    return Colour{};
                }
            }

            uint8_t scaled(uint8_t channel, uint8_t percent)
            {
                if (channel == 0 || percent == 0)
                    return 0;
                const uint32_t value = (static_cast<uint32_t>(channel) * percent + 50) / 100;
                return static_cast<uint8_t>(value == 0 ? 1 : value);
            }
        } // namespace

        Code codeFor(const Inputs &in)
        {
            if (in.percent == 0)
                return Code::Off;
            if (!in.pinsValid)
                return Code::Red;
            if (in.faultLatched || in.state == Roof::State::Error)
                return Code::RedBlink;
            if (in.state == Roof::State::Opening)
                return Code::Blue;
            if (in.held)
                return Code::Amber;
            if (in.state == Roof::State::Open)
                return Code::Blue;
            if (in.state == Roof::State::Closed)
                return Code::Green;
            return Code::Amber; // closing, stopped part-way, unknown
        }

        Colour colourFor(Code code, uint8_t percent, uint32_t nowMs)
        {
            if (code == Code::RedBlink && (nowMs / BLINK_HALF_PERIOD_MS) % 2 == 1)
                return Colour{};
            const uint8_t capped = percent > MAX_PERCENT ? MAX_PERCENT : percent;
            const Colour c = full(code);
            return Colour{scaled(c.r, capped), scaled(c.g, capped), scaled(c.b, capped)};
        }

        const char *codeName(Code code)
        {
            static const char *const NAMES[] = {"off", "green", "blue", "amber", "red", "redBlink"};
            const auto index = static_cast<unsigned>(code);
            return index < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[index] : "";
        }
    } // namespace StatusLed
} // namespace SQM
