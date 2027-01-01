#pragma once

// Spec 030 (FR-007): "the roof needs a person", never silent. Watches the
// roof's snapshot and the close sequence on the main loop and raises the
// critical needs_person alert for: a restart with the position unknown, a
// fault latched or the roof controller not started (reminded until the
// condition ends); a restart with the roof not reading closed (once); a Hall
// sensor at a rail, or (spec 036) an end magnet read too early, at any time
// (at once, reminded while it stays). The close
// sequence unable to move raises its own CannotClose (also needs_person, with
// its own reminders), so this watcher only counts it as "active" for the
// status. Pure: time and the snapshot come in, at most one alert goes out.

#include <cstdint>
#include <string>

#include "AlertEngine.h"
#include "CloseSequence.h"
#include "RoofStatus.h"

namespace SQM
{
    namespace CloseSeq
    {
        // The Hall reading settles within a few readings of a start; the restart
        // is judged once it has, or after this long at the latest.
        constexpr uint64_t NEEDS_PERSON_BOOT_MS = 5000;

        struct NeedsPersonInputs
        {
            uint64_t nowMs = 0; // since start
            const RoofIo::Snapshot *roof = nullptr;
            bool roofStarted = true; // the roof's control task runs
            Phase phase = Phase::Idle;
            uint64_t remindMs = REMIND_MS; // autoClose.remindMinutes
        };

        // What a needs-person alert was about: 0 nothing; 1 the controller
        // didn't start; 2 the position unknown; 3 the roof not closed after a
        // restart; 0x40 | the fault kind for a latched fault. The same cause
        // again within the reminder interval is not a new alert.
        uint8_t needsPersonCause(const RoofIo::Snapshot &roof, bool roofStarted);

        // The last needs-person alert, kept across a restart (the firmware
        // keeps it in RTC memory, which a crash or a reset doesn't clear): a
        // device that keeps restarting raises the restart alert for a cause
        // once per reminder interval, not at every start. Monotonic time only:
        // the clock is rarely set when the restart is judged.
        struct KeptNeedsPerson
        {
            uint8_t cause = 0;  // needsPersonCause() of the last alert; 0: none kept
            uint32_t ageMs = 0; // how long ago it was raised (time running only)
        };
        // A check word so memory left random by a power cut isn't taken for a record.
        uint32_t keptNeedsPersonCheck(const KeptNeedsPerson &kept);

        class NeedsPerson
        {
        public:
            // Before the first step(): the alert kept from before the restart.
            void restore(const KeptNeedsPerson &kept) { restored = kept; }
            // What to keep now (any time; before the restart is judged, what
            // was restored, older by `nowMs`).
            KeptNeedsPerson kept(uint64_t nowMs) const;
            // One step: true with `out` set when an alert must be raised now.
            bool step(const NeedsPersonInputs &in, Alerts::Alert &out);
            // A condition that needs a person holds (the close sequence unable to
            // move included), and what for, in a line (the status and the banner).
            bool active() const { return condition != Condition::None || cannotMove; }
            // The watcher's own condition holds (its alert is dropped once it ends;
            // the one about a restart with the roof open is kept until sent).
            bool conditionHolds() const { return condition != Condition::None; }
            const std::string &text() const { return line; }

        private:
            enum class Condition : uint8_t
            {
                None,
                Restart,  // a restart with the position unknown, a fault or the controller not started
                HallRail, // spec 036: or an end magnet read too early
            };
            bool judgeRestart(const NeedsPersonInputs &in, Alerts::Alert &out);
            bool remind(const NeedsPersonInputs &in, Alerts::Alert &out);

            bool judged = false;
            Condition condition = Condition::None;
            bool cannotMove = false;
            bool hallRailSeen = false; // the previous step's fault was a Hall rail (spec 036: or an early end)
            uint64_t alertedAtMs = 0;
            std::string line;
            KeptNeedsPerson restored;
            uint8_t alertedCause = 0; // the cause of the last alert (0: none, or resolved)
            uint32_t carriedMs = 0;   // the last alert's age at the restart, when it was raised before it

            // Whether a restart alert for `cause` was raised before the restart,
            // within the reminder interval (not raised again).
            bool raisedBeforeRestart(uint8_t cause, uint64_t remindMs) const;
            void noteAlert(uint8_t cause, uint64_t nowMs);
        };

        // Whether the roof needs a person now: the controller didn't start, a
        // fault is latched, or the position is unknown.
        bool roofStuck(const RoofIo::Snapshot &roof, bool roofStarted);
        // What is wrong, with the measured value (constitution III), and what a
        // person must do. "" when nothing is.
        std::string stuckText(const RoofIo::Snapshot &roof, bool roofStarted);
    } // namespace CloseSeq
} // namespace SQM
