#include "CommandCheck.h"

#include "RoofText.h"

namespace SQM
{
    namespace RoofIo
    {
        namespace
        {
            bool isStop(Roof::Command command)
            {
                return command == Roof::Command::Stop || command == Roof::Command::Abort;
            }

            // Who a refusal says can't do it.
            const char *remoteName(Roof::Origin origin)
            {
                return origin == Roof::Origin::Mqtt ? "an MQTT command" : "an imaging app";
            }

            // The roof is closing, about to, or was stopped part-way while closing.
            bool closeUnderWay(const Roof::Status &status, const CommandContext &context)
            {
                return status.state == Roof::State::Closing || context.closePending ||
                       (status.state == Roof::State::Stopped && status.target == Roof::End::Closed);
            }

            // A client's stop of a close while the weather isn't safe, or (spec
            // 013) while daylight wants the roof closed: refused, a person's isn't.
            // Spec 014: with the owner's remoteStopsClose it is accepted and
            // counts as a person's stop (the stand-down's critical alert follows).
            CommandCheck checkClientStop(
                Roof::Command command,
                Roof::Origin origin,
                const GateInputs &gates,
                const Roof::Status &status,
                const CommandContext &context)
            {
                const bool closing = status.state == Roof::State::Closing || context.closePending;
                const bool wanted = gates.weather != Safety::Verdict::Safe || gates.daylightCloses;
                // Only a Stop (it keeps the position estimate): an abort would make
                // the position unknown, and the automatic close couldn't move again.
                if (closing && wanted && context.remoteStopsClose && command == Roof::Command::Stop)
                {
                    CommandCheck honoured;
                    honoured.standsDown = true;
                    return honoured;
                }
                if (closing && gates.weather != Safety::Verdict::Safe)
                    return CommandCheck{
                        false,
                        "unsafeClose",
                        "The roof is closing and the weather isn't safe (" +
                            (gates.weatherText.empty() ? std::string("no verdict yet") : gates.weatherText) + "): " + remoteName(origin) +
                            " can't stop it (Stop in the web UI can)"};
                if (closing && gates.daylightCloses)
                    return CommandCheck{
                        false,
                        "unsafeClose",
                        "The roof is closing in daylight (" +
                            (gates.daylightText.empty() ? std::string("the sun is up") : gates.daylightText) + "): " + remoteName(origin) +
                            " can't stop it (Stop in the web UI can)"};
                return CommandCheck{};
            }

            // A calibration run or a jog under way refuses open and close for
            // everyone but the automatic close (specs 016 and 019).
            CommandCheck busyRefusal(Roof::Origin origin, const Roof::Status &status, const CommandContext &context)
            {
                if (origin == Roof::Origin::Automatic)
                    return CommandCheck{};
                if (context.calibrating)
                    return CommandCheck{false, CALIBRATING_REASON, "A calibration run is under way: stop it first"};
                if (status.jogging)
                    return CommandCheck{false, JOGGING_REASON, "A person is jogging the roof: release the button or press Stop first"};
                return CommandCheck{};
            }
            // A remote client never reverses a close.
            CommandCheck reverseRefusal(
                Roof::Command command, Roof::Origin origin, const Roof::Status &status, const CommandContext &context)
            {
                if (!remoteOrigin(origin) || command != Roof::Command::Open || !closeUnderWay(status, context))
                    return CommandCheck{};
                return CommandCheck{
                    false,
                    "closing",
                    std::string("The roof is closing or was stopped while closing: ") + remoteName(origin) + " can't reverse a close"};
            }

            // Spec 052 (finding F39): an Open the armed close would undo at once
            // is refused, not accepted and reversed. Fix 054 (F39b, the owner's
            // decision): a person's too, as a web Open after a restart was
            // accepted and closed again at once. With the weather unsafe the
            // gate says so instead (and a person's confirmed open past it
            // empties the hold, so nothing closes it behind them).
            CommandCheck closeArmedRefusal(
                Roof::Command command, Roof::Origin origin, const GateInputs &gates, const CommandContext &context)
            {
                if (origin == Roof::Origin::Automatic || command != Roof::Command::Open || !context.closeArmed.armed ||
                    gates.weather != Safety::Verdict::Safe)
                    return CommandCheck{};
                return CommandCheck{false, CLOSE_ARMED_REASON, closeArmedText(origin, context.closeArmed)};
            }
        } // namespace

        uint8_t allowedOverrides(Roof::Command command, Roof::Origin origin, uint8_t requested)
        {
            // Spec 030: the automatic close's N.I.N.A.-lost close, its Close only.
            if (origin == Roof::Origin::Automatic)
                return command == Roof::Command::Close ? static_cast<uint8_t>(requested & OverrideNinaLost) : 0;
            if (origin != Roof::Origin::Person)
                return 0;
            // Spec 039 (constitution 10.0.0): a person's Open may set the park aside too.
            if (command == Roof::Command::Open)
                return static_cast<uint8_t>(requested & (OverrideWeather | OverrideDaylight | OverridePark));
            return command == Roof::Command::Close ? static_cast<uint8_t>(requested & OverridePark) : 0;
        }

        std::string closeArmedText(Roof::Origin origin, const CloseArmed &armed)
        {
            const uint32_t holdS = (armed.holdMs + 999) / 1000;
            const uint32_t leftS = (armed.leftMs + 999) / 1000;
            const std::string who = remoteOrigin(origin) ? std::string(remoteName(origin)) + " can't open it" : "the roof can't open";
            return "Weather hold: " + std::to_string(leftS) +
                   " s left. The automatic close is still armed after unsafe weather and would close the roof again at once: " + who +
                   " until the weather has been safe for " + std::to_string(holdS) + " s";
        }

        bool remoteOrigin(Roof::Origin origin)
        {
            return origin == Roof::Origin::Client || origin == Roof::Origin::Mqtt;
        }

        CommandCheck checkCommand(
            Roof::Command command,
            Roof::Origin origin,
            const GateInputs &gates,
            const Roof::Controller &controller,
            const CommandContext &context)
        {
            const Roof::Status &status = controller.status();
            const bool client = remoteOrigin(origin);
            if (isStop(command))
                return client ? checkClientStop(command, origin, gates, status, context) : CommandCheck{};
            if (command != Roof::Command::Open && command != Roof::Command::Close)
                return CommandCheck{};
            CommandCheck busy = busyRefusal(origin, status, context);
            if (!busy.accepted)
                return busy;
            // Spec 027: already there, nothing to do (not while a close waits:
            // an Open must not replace it).
            if (controller.atEnd(command) && !(command == Roof::Command::Open && context.closePending))
                return CommandCheck{};
            CommandCheck armed = closeArmedRefusal(command, origin, gates, context);
            if (!armed.accepted)
                return armed;
            const uint8_t overrides = allowedOverrides(command, origin, context.overrides) | (context.parkAside ? OverridePark : 0);
            const GateRefusal gate = gateCommand(command, gates, static_cast<uint8_t>(overrides));
            if (gate != GateRefusal::None)
                return CommandCheck{false, gateRefusalName(gate), describeGate(gate, gates)};
            CommandCheck reverse = reverseRefusal(command, origin, status, context);
            if (!reverse.accepted)
                return reverse;
            const Roof::CommandResult result = controller.check(command, origin);
            if (!result.accepted)
                return CommandCheck{false, Roof::refusalName(result.reason), describeRefusal(result)};
            return CommandCheck{};
        }
    } // namespace RoofIo
} // namespace SQM
