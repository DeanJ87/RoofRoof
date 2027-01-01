#pragma once

// The watchdog's rule (spec 003 FR-007, research R3): the driver may run only
// while the control task keeps stepping. The firmware's timer asks this every
// WATCHDOG_CHECK_MS and drops EN when it says so.

#include <cstdint>
#include <string>

#include "RoofReadings.h"

namespace SQM
{
    namespace RoofIo
    {
        // Milliseconds since the last step, right across the 32-bit wrap. A
        // step stamped after `nowMs` (the other task stepped between the two
        // reads) is a gap of 0, never a huge one.
        inline uint32_t stepGapMs(uint32_t nowMs, uint32_t lastStepMs)
        {
            const int32_t gap = static_cast<int32_t>(nowMs - lastStepMs);
            return gap < 0 ? 0u : static_cast<uint32_t>(gap);
        }

        // The gap is over the limit (at the limit is still fine, as in spec 002's late-step check).
        inline bool watchdogExpired(uint32_t nowMs, uint32_t lastStepMs, uint32_t limitMs = WATCHDOG_LIMIT_MS)
        {
            return stepGapMs(nowMs, lastStepMs) > limitMs;
        }

        // Fix 054: a step this late with the driver on is logged, well before
        // the watchdog's limit, so a slow drift towards it shows in the log.
        constexpr uint32_t LATE_STEP_LOG_MS = 3 * CONTROL_PERIOD_MS;
        inline bool lateStepWorthLogging(bool driverOn, uint32_t gapMs)
        {
            return driverOn && gapMs >= LATE_STEP_LOG_MS;
        }
        // "Control step 85 ms after the last with the motor on (watchdog at 200 ms)".
        inline std::string lateStepText(uint32_t gapMs)
        {
            return "Control step " + std::to_string(gapMs) + " ms after the last with the motor on (watchdog at " +
                   std::to_string(WATCHDOG_LIMIT_MS) + " ms)";
        }
    } // namespace RoofIo
} // namespace SQM
