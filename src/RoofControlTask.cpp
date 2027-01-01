#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <esp_task_wdt.h>

#include "Logger.h"
#include "MotionGuards.h"
#include "MotorDriver.h"
#include "RoofControl.h"
#include "RoofLocked.h"
#include "RoofReadings.h"
#include "RoofText.h"
#include "SafetyPoller.h"
#include "StepWatchdog.h"

// The roof's control task (every RoofIo::CONTROL_PERIOD_MS) and its watchdog
// timer (spec 003 FR-005 to FR-009, research R1, R3).

namespace SQM
{
    namespace
    {
        uint16_t hallCounts(uint8_t pin)
        {
            uint16_t samples[RoofIo::HALL_SAMPLES];
            for (uint16_t &sample : samples)
                sample = static_cast<uint16_t>(analogRead(pin));
            return RoofIo::medianCounts(samples, RoofIo::HALL_SAMPLES);
        }

        float pinMillivolts(uint8_t pin, uint8_t count = RoofIo::ANALOG_SAMPLES)
        {
            uint32_t samples[RoofIo::MAX_SAMPLES];
            for (uint8_t i = 0; i < count; ++i)
                samples[i] = analogReadMilliVolts(pin);
            return RoofIo::averageMillivolts(samples, count);
        }

        bool levelLow(uint8_t pin)
        {
            return digitalRead(pin) == LOW;
        }
    } // namespace

    void RoofControl::setupPins()
    {
        analogReadResolution(12);
        // The pins in effect (spec 023), checked by the pin rules at boot.
        for (uint8_t pin : {pins.hall, pins.supply, pins.currentR, pins.currentL})
            analogSetPinAttenuation(pin, ADC_11db);
        // Contacts to ground; the rules keep them off GPIO34-39 (no pull-ups).
        // A board-fitted pull-up (spec 023 Advanced) leaves the chip's off.
        pinMode(pins.parkA, pins.parkAExternalPullup ? INPUT : INPUT_PULLUP);
        pinMode(pins.parkB, pins.parkBExternalPullup ? INPUT : INPUT_PULLUP);
    }

    bool RoofControl::startTask()
    {
        lastStepMs.store(millis());
        if (xTaskCreatePinnedToCore(taskEntry, "roof_motion", TASK_STACK_BYTES, this, TASK_PRIORITY, &task, TASK_CORE) != pdPASS)
        {
            task = nullptr;
            Logger::error(TAG, "Couldn't start the roof's control task; the motor stays off");
            return false;
        }
        const esp_timer_create_args_t timerArgs = {
            .callback = watchdogEntry,
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "roof_watchdog",
            .skip_unhandled_events = true,
        };
        if (esp_timer_create(&timerArgs, &watchdogTimer) != ESP_OK ||
            esp_timer_start_periodic(watchdogTimer, RoofIo::WATCHDOG_CHECK_MS * 1000ULL) != ESP_OK)
        {
            // Without the watchdog nothing may move (constitution I).
            raiseFault(RoofIo::FaultCause::Watchdog, 0.0f, static_cast<float>(RoofIo::WATCHDOG_LIMIT_MS));
            Logger::error(TAG, "Couldn't start the roof's watchdog; motion locked out");
            return false;
        }
        started.store(true);
        MotorDriver::arm();
        Logger::info(
            TAG,
            "Roof control task started (%u ms steps, watchdog %u ms)",
            static_cast<unsigned>(RoofIo::CONTROL_PERIOD_MS),
            static_cast<unsigned>(RoofIo::WATCHDOG_LIMIT_MS));
        return true;
    }

    void RoofControl::watchdogEntry(void *self)
    {
        RoofControl &roof = *static_cast<RoofControl *>(self);
        MotorDriver::watchdogBeat();
        // The step time first, then the clock: a step stamped in between reads
        // as no gap, never as a huge one.
        const uint32_t last = roof.lastStepMs.load();
        const uint32_t now = millis();
        if (MotorDriver::enabled() && RoofIo::watchdogExpired(now, last))
            MotorDriver::trip();
    }

    void RoofControl::taskEntry(void *self)
    {
        static_cast<RoofControl *>(self)->run();
    }

    void RoofControl::run()
    {
        // A task that hangs outright restarts the device (the EN pull-down holds the driver off).
        esp_task_wdt_add(nullptr);
        TickType_t wake = xTaskGetTickCount();
        const TickType_t period = pdMS_TO_TICKS(RoofIo::CONTROL_PERIOD_MS);
        for (;;)
        {
            // Spec 017: timed only while a diagnostics log is attached.
            const bool timed = diagTimed.load(std::memory_order_relaxed);
            const int64_t startedUs = timed ? esp_timer_get_time() : 0;
            step();
            if (timed)
                noteStepTime(esp_timer_get_time() - startedUs);
            esp_task_wdt_reset();
            persistFault();
            persistWatch();
            // Fix 054: no logging here. The main loop logs the changes
            // (logChanges): a log line can wait tens of milliseconds for the console.
            // A step that ran long starts the next one at once rather than
            // trying to catch up on missed ones.
            if (xTaskDelayUntil(&wake, period) == pdFALSE)
                wake = xTaskGetTickCount();
        }
    }

    RoofControl::StepInputs RoofControl::readInputs(uint32_t nowMs)
    {
        HardwareSettings now;
        {
            RoofLocked held(lock);
            now = settings;
        }
        StepInputs in;
        in.readings.nowMs = nowMs;
        in.readings.hallCounts = hallCounts(pins.hall);
        // Spec 023: scaled by the configured dividers and trims.
        in.readings.supplyVolts = Board::scaledSupplyVolts(pinMillivolts(pins.supply), now.analog);
        in.readings.motorAmps = NAN; // "no reading" while current sense is off (spec 002 contract)
        if (now.roof.currentSenseEnabled)
        {
            const float rightMv = senseMillivolts(pins.currentR, RoofIo::CURRENT_SAMPLES);
            const float leftMv = senseMillivolts(pins.currentL, RoofIo::CURRENT_SAMPLES);
            // Spec 054: a side ADC2 can't read now makes the current unreadable, not the other side's.
            if (!std::isnan(rightMv) && !std::isnan(leftMv))
                in.readings.motorAmps = RoofIo::largerAmps(
                    Board::scaledSenseAmps(rightMv, now.analog.currentR, now.analog.currentRTrim, now.roof.currentAmpsPerVolt),
                    Board::scaledSenseAmps(leftMv, now.analog.currentL, now.analog.currentLTrim, now.roof.currentAmpsPerVolt));
        }
        park1Reading.store(static_cast<uint8_t>(park1.update(levelLow(pins.parkA), nowMs)));
        park2Reading.store(static_cast<uint8_t>(park2.update(levelLow(pins.parkB), nowMs)));
        return in;
    }

    void RoofControl::step()
    {
        const uint32_t now = millis();
        const uint32_t previous = lastStepMs.exchange(now);
        StepInputs in = readInputs(now);
        in.gapMs = RoofIo::stepGapMs(now, previous);
        RoofLocked held(lock);
#if ROOFROOF_BENCH
        benchStep(in); // spec 011: the simulated roof's readings replace the ADC's
#endif
        stepLocked(in);
    }

    void RoofControl::stepLocked(const StepInputs &in)
    {
        if (in.gapMs > maxStepGapMs)
            maxStepGapMs = in.gapMs;
        // Fix 054: a late step with the driver on is logged (by the main loop),
        // so the next one can be matched with what else was going on.
        if (RoofIo::lateStepWorthLogging(MotorDriver::enabled(), in.gapMs))
            addNotice(RoofIo::lateStepText(in.gapMs));
        // Only once the watchdog timer runs (it starts just after the task).
        const uint32_t beatAge = started.load() ? RoofIo::stepGapMs(in.readings.nowMs, MotorDriver::watchdogBeatMs()) : 0;
        if (beatAge > maxBeatAgeMs)
            maxBeatAgeMs = beatAge;
        supplyVolts = in.readings.supplyVolts;
        // Spec 054: nothing is switched on from off while the supply reads below its minimum.
        MotorDriver::supplyReading(Driver::supplyAllowsDrive(supplyVolts, settings.roof.minSupplyVolts));
        // Read under the output applied since the last step: scaled back by its duty.
        Roof::Readings readings = in.readings;
        readings.motorAmps =
            RoofIo::runningAmps(in.readings.motorAmps, controller.status(), controller.output(), settings.roof.minRunningAmps);
        motorAmps = readings.motorAmps;
        if (MotorDriver::tripped())
        {
            // The watchdog dropped EN: latch it (output off), then let EN be used again.
            ++watchdogTrips;
            latchExternal(
                RoofIo::externalRecord(
                    RoofIo::FaultCause::Watchdog, static_cast<float>(in.gapMs), static_cast<float>(RoofIo::WATCHDOG_LIMIT_MS)));
            MotorDriver::clearTrip();
        }
        takePendingSettings();
        gates.switch1 = static_cast<RoofIo::Contact>(park1Reading.load());
        gates.switch2 = static_cast<RoofIo::Contact>(park2Reading.load());
        watchSwitches();
        checkGates();
        runPendingClose();
        controller.tick(readings);
        applyOutput();
        syncFault(RoofIo::FaultCause::Logic);
        stepCalibration(readings);                            // spec 016: after the tick, under the same lock
        teach.step(controller.status(), readings.hallCounts); // spec 019: the reading window
        refreshSnapshot();
        // Spec 017: after the output is applied, so recording can't delay it.
        if (diagLog != nullptr)
            recordDiag(in);
    }

    RoofIo::GateInputs RoofControl::currentGates() const
    {
        RoofIo::GateInputs now = RoofIo::currentGates(gates, safetyHandedOver, millis() - safetyAtMs);
        // Spec 021: the clock N.I.N.A.'s readings are stamped with, so the
        // control step bounds the reading's freshness itself.
        now.nowMs = SafetyPoller::nowMs();
        return now;
    }

    void RoofControl::checkGates()
    {
        const Roof::Status &status = controller.status();
        const RoofIo::GateInputs now = currentGates();
        stepGuard(now); // spec 027: the wait for the park, the overrides in effect
        // Spec 047 (constitution 12.0.0, II): a move that started with the park
        // confirmed goes on when N.I.N.A. merely stops answering; logged when
        // it begins, logged and alerted when it reaches its end that way.
        stepStaleRide(status, now);
        // Constitution II: a close (spec 027: or an open) stops as a motion
        // fault when the park is lost; not a person's confirmed close or open.
        // Spec 030: N.I.N.A. lost; spec 039: a person's confirmed open past the park.
        if (RoofIo::interlockLost(status, now, guard.closeParkOverride(), guard.closeNinaLost(), guard.openParkOverride()))
        {
            latchExternal(
                RoofIo::externalRecord(
                    RoofIo::FaultCause::ParkInterlock, static_cast<float>(RoofIo::interlockRecordBits(status, now)), 0.0f));
            return;
        }
        // Constitution III: no opening while the weather isn't safe; spec 013:
        // nor while daylight wants the roof closed.
        if (RoofIo::openMustStop(status, now, guard.openOverride()))
        {
            controller.command(Roof::Command::Stop, Roof::Origin::Automatic);
            applyOutput();
            addNotice("Opening stopped: " + RoofIo::describeGate(RoofIo::openRefusal(now, guard.openOverride()), now));
        }
    }

    // Under the lock, every control step (spec 047).
    void RoofControl::stepStaleRide(const Roof::Status &status, const RoofIo::GateInputs &now)
    {
        const bool onStale = RoofIo::movesOnStale(status, now, guard.closeParkOverride(), guard.closeNinaLost(), guard.openParkOverride());
        const RoofIo::StaleStep ride = staleRide.step(status, onStale);
        if (ride == RoofIo::StaleStep::None)
            return;
        const std::string text = RoofIo::staleRideText(ride, staleRide.target());
        addNotice(text);
        if (ride != RoofIo::StaleStep::Finished)
            return;
        staleText = text;
        staleAlertWanted.store(true);
    }

    // The raw Hall readings up to the fault, oldest first: a burst of noise
    // shows as one or two odd values among steady ones.
    void RoofControl::logFaultHall()
    {
        Roof::HallTrail trail;
        {
            RoofLocked held(lock);
            trail = controller.faultHall();
        }
        char text[8 * Roof::HALL_TRAIL_READINGS + 1] = "";
        size_t used = 0;
        for (uint8_t i = 0; i < trail.count && used < sizeof(text); ++i)
            used += static_cast<size_t>(snprintf(text + used, sizeof(text) - used, " %u", static_cast<unsigned>(trail.counts[i])));
        if (trail.count > 0)
            Logger::warn(TAG, "Hall readings before the fault:%s", text);
    }

    // Spec 036: how the last end magnet was judged; one from an unknown
    // position isn't checked against an estimate, and says so.
    void RoofControl::logEnd(const Roof::EndCheckReport &end)
    {
        loggedEnd = end.ended;
        if (end.result == Roof::EndCheck::Plausible)
            Logger::info(
                TAG,
                "Reached the %s magnet at %.0f%% of the travel (estimate)",
                Roof::endName(end.target),
                static_cast<double>(end.progressPercent));
        else if (end.result == Roof::EndCheck::Unchecked)
            Logger::warn(
                TAG,
                "Reached the %s magnet from an unknown position: not checked against an estimate (%u counts)",
                Roof::endName(end.target),
                static_cast<unsigned>(end.counts));
        else
            Logger::warn(
                TAG,
                "The %s magnet read early at %.0f%% of the travel (%u counts), %s after %u ms at the slow duty",
                Roof::endName(end.target),
                static_cast<double>(end.progressPercent),
                static_cast<unsigned>(end.counts),
                end.result == Roof::EndCheck::Late ? "accepted" : "not confirmed",
                static_cast<unsigned>(end.heldMs));
    }

    // Under the lock. The main loop may be a while between passes (an MQTT
    // connect runs to its end): notices queue rather than replace each other,
    // up to NOTICE_MAX_CHARS, past which the newest are dropped.
    void RoofControl::addNotice(const std::string &text)
    {
        static constexpr size_t NOTICE_MAX_CHARS = 1024;
        if (text.empty())
            return;
        if (notice.empty())
            notice = text;
        else if (notice.size() + 1 + text.size() <= NOTICE_MAX_CHARS)
            notice += '\n' + text;
    }

    // The main loop, every pass (fix 054: never the control task).
    void RoofControl::logChanges()
    {
        std::string text;
        Roof::BlindReport blind;
        Roof::EndCheckReport end;
        {
            RoofLocked held(lock);
            text.swap(notice);
            blind = controller.blindReport();
            end = controller.endCheckReport();
        }
        // One line per notice queued since the last pass (addNotice).
        size_t from = 0;
        while (from < text.size())
        {
            const size_t end = std::min(text.find('\n', from), text.size());
            if (end > from)
                Logger::warn(TAG, "%.*s", static_cast<int>(end - from), text.c_str() + from);
            from = end + 1;
        }
        if (blind.ended != loggedBlind)
        {
            // Spec 030: what the bench measurement of roof.blindSagVolts needs.
            loggedBlind = blind.ended;
            Logger::warn(
                TAG,
                "Blind close ended (%s) after %u ms; supply at rest %.2f V, deepest sag %.2f V",
                Roof::blindEndName(blind.why),
                static_cast<unsigned>(blind.drivenMs),
                static_cast<double>(blind.restVolts),
                static_cast<double>(blind.deepestSag));
        }
        if (end.ended != loggedEnd)
            logEnd(end);
        RoofIo::Snapshot now = snapshot();
        if (now.status.fault.kind != loggedFault && now.status.fault.kind != Roof::FaultKind::None)
        {
            Logger::error(TAG, "Fault: %s", RoofIo::describeFault(now.fault).c_str());
            logFaultHall();
        }
        if (now.status.state != loggedState)
            Logger::info(TAG, "State %s -> %s", Roof::stateName(loggedState), Roof::stateName(now.status.state));
        loggedFault = now.status.fault.kind;
        loggedState = now.status.state;
    }
} // namespace SQM
