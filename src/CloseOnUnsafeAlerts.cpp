#include "CloseOnUnsafe.h"

#include "Logger.h"
#include "SafetyPoller.h"

#include <esp_attr.h>

// Spec 030: the close sequence's alerts through the alert outbox, and the
// needs-a-person watcher (never silent: a restart, a fault, a Hall sensor
// failure). Main loop, after each step of the sequence.

namespace SQM
{
    namespace
    {
        // The last needs-a-person alert, kept in RTC memory: a crash or a reset
        // doesn't clear it (a power cut does), so a device that keeps
        // restarting doesn't raise the same restart alert at every start.
        struct KeptNeedsPerson
        {
            uint32_t magic;
            uint32_t cause;
            uint32_t ageMs;
            uint32_t check;
        };
        constexpr uint32_t KEPT_NEEDS_PERSON_MAGIC = 0x5EC03002u;
        RTC_NOINIT_ATTR KeptNeedsPerson keptNeedsPerson;
    } // namespace

    // Every pass: hands the kept alert to the watcher before its first step,
    // then keeps what it last raised (RTC memory, no flash write).
    void CloseOnUnsafe::keepNeedsPerson(uint64_t nowMs)
    {
        if (!needsPersonRestored)
        {
            needsPersonRestored = true;
            const CloseSeq::KeptNeedsPerson kept{static_cast<uint8_t>(keptNeedsPerson.cause), keptNeedsPerson.ageMs};
            if (keptNeedsPerson.magic == KEPT_NEEDS_PERSON_MAGIC && keptNeedsPerson.cause <= 0xFF &&
                keptNeedsPerson.check == CloseSeq::keptNeedsPersonCheck(kept))
                needsPerson.restore(kept);
            return;
        }
        const CloseSeq::KeptNeedsPerson now = needsPerson.kept(nowMs);
        keptNeedsPerson.magic = 0;
        keptNeedsPerson.cause = now.cause;
        keptNeedsPerson.ageMs = now.ageMs;
        keptNeedsPerson.check = CloseSeq::keptNeedsPersonCheck(now);
        keptNeedsPerson.magic = KEPT_NEEDS_PERSON_MAGIC;
    }

    void CloseOnUnsafe::settleAlerts(const RoofIo::Snapshot &snap, bool roofStarted)
    {
        const CloseSeq::Phase phase = sequence.phase();
        // The sequence is idle: the park and close alerts have nothing left to say.
        if (phase == CloseSeq::Phase::Idle && alertOut.resolve)
        {
            alertOut.resolve(Alerts::AlertType::MountNotParked);
            alertOut.resolve(Alerts::AlertType::RoofNotClosed);
        }
        CloseSeq::NeedsPersonInputs in;
        in.nowMs = SafetyPoller::nowMs();
        in.roof = &snap;
        in.roofStarted = roofStarted;
        in.phase = phase;
        {
            std::lock_guard<std::mutex> held(daylightLock);
            in.remindMs = policy.remindMs;
        }
        keepNeedsPerson(in.nowMs); // restores before the first step
        Alerts::Alert alert;
        if (needsPerson.step(in, alert))
        {
            Logger::error(TAG, "%s: %s", alert.title.c_str(), alert.message.c_str());
            send(alert, needsPerson.conditionHolds());
        }
        keepNeedsPerson(in.nowMs);
        const bool holds = needsPerson.active();
        if (needsPersonHeld && !holds && alertOut.resolve)
            alertOut.resolve(Alerts::AlertType::NeedsPerson);
        if (needsPersonHeld != holds)
            Logger::info(TAG, "Roof needs a person: %s", holds ? needsPerson.text().c_str() : "no longer");
        needsPersonHeld = holds;
        RoofIo::NeedsPersonStatus shown{holds, needsPerson.text()};
        std::lock_guard<std::mutex> held(needsPersonLock);
        needsPersonShown = std::move(shown);
    }

    RoofIo::NeedsPersonStatus CloseOnUnsafe::needsPersonStatus() const
    {
        std::lock_guard<std::mutex> held(needsPersonLock);
        return needsPersonShown;
    }
} // namespace SQM
