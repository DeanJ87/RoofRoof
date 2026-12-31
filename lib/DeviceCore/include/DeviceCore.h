#pragma once

// What the device decides from its state and settings, independent of the
// hardware: alert decisions and wording, the imaging-app watch and the send
// schedule documents. The firmware (src/WebServer*.cpp), the native tests and
// the browser demo all run this. Spec 002 onwards adds the roof.

#include <ArduinoJson.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "AlertEngine.h"
#include "AlertSchedule.h"
#include "AlpacaRouter.h"
#include "ClientWatch.h"
#include "Config.h"

namespace SQM
{
    namespace Core
    {
        // A clock reading before this (2024-01-01) means "not set yet".
        constexpr int64_t CLOCK_VALID_EPOCH = 1704067200;
        // ArduinoJson pool for one section of /api/status (src/WebServerStatus.cpp
        // writeStatus, spec 031): the sections are written one after another
        // from this pool, so no reply needs one pool for the whole document
        // (7168 bytes until spec 031). Each section group is pinned by
        // test/test_device_core (test_status_document_fits).
        constexpr size_t STATUS_SECTION_CAPACITY = 3072;

        // ISO 8601 UTC, or "" before the clock is set.
        std::string isoUtc(int64_t epoch);
        // "2 min", "45 s", "1 h 5 min".
        std::string formatDuration(uint32_t seconds);

        // Alerts.
        // The device state an alert pass reads.
        struct AlertSources
        {
            const Config &cfg;
        };
        // The device's local time ("HH:MM") and date for {time} and {date}.
        struct LocalClock
        {
            std::string time;
            std::string date;
        };
        Alerts::AlertRules alertRules(const Config &cfg);
        const AlertsConfig::EventSetting *eventSettingFor(const AlertsConfig &alerts, Alerts::AlertType type);
        // Template variables for an alert: the device's, then the event's own.
        std::vector<std::pair<std::string, std::string>> alertVars(
            const AlertSources &sources, const Alerts::Alert &alert, const LocalClock &clock);
        void applyAlertTemplate(
            Alerts::Alert &alert, const AlertsConfig::EventSetting &setting, const std::vector<std::pair<std::string, std::string>> &vars);
        // A roof critical event's custom wording (spec 007): rendered like any
        // other, but a message using neither {reason} nor {details} gets the
        // built-in message added, and a reminder's title keeps "Still: ".
        void applyCriticalTemplate(
            Alerts::Alert &alert, const AlertsConfig::EventSetting &setting, const std::vector<std::pair<std::string, std::string>> &vars);
        // A critical roof alert from the close sequence, finished for sending:
        // the event's level (any, off included: criticalGoesOut), sound and
        // wording. The pause and the grace don't apply (spec 005 FR-014, spec
        // 007 FR-004); the master switch does (owner decision 2026-12-31).
        // `testBox` (TestBox::quietsCriticals): at most urgent, never wake me (a
        // Pushover emergency that repeats for an hour); owner decision 2026-11-24.
        Alerts::Alert finishCriticalAlert(Alerts::Alert alert, const AlertSources &sources, const LocalClock &clock, bool testBox = false);
        // Pushover's limit on a message; a longer critical one uses the built-in text.
        constexpr size_t MAX_CRITICAL_MESSAGE_BYTES = 1024;
        // ...and its titles; a longer critical title uses the built-in one.
        constexpr size_t MAX_CRITICAL_TITLE_BYTES = 200;
        // Whether an alert of `type` goes out at all now. Nothing with the
        // master switch off: alerts off means off, the critical roof alerts
        // included (owner decision 2026-12-31). With it on, the critical roof
        // alerts always; the rest while sending (not paused, the send mode
        // allows it). Used by the firmware's alert pass and its critical sink.
        // The test box alert is one of the rest (a reversal of spec 022's first
        // rule): the persistent banner and status keep a bypass visible.
        bool alertGoesOut(Alerts::AlertType type, const AlertsConfig &alerts, bool sending);
        // A finished critical alert (finishCriticalAlert): goes out when its
        // level isn't off and alertGoesOut() says so.
        bool criticalGoesOut(const Alerts::Alert &finished, const AlertsConfig &alerts, bool sending);
        // What one alert pass sends: the events that may go out, stacked into
        // one notification (empty when none may).
        std::vector<Alerts::Alert> alertsToSend(const std::vector<Alerts::Alert> &outgoing, const AlertsConfig &alerts, bool sending);

        // Spec 011 FR-026: an alert from bench firmware says so in its title
        // ("Bench: " first, once). Unchanged when `bench` is false.
        constexpr const char *BENCH_ALERT_PREFIX = "Bench: ";
        Alerts::Alert benchLabelled(Alerts::Alert alert, bool bench);

        // The imaging app (SQMeter spec 021): silence time per Alpaca device,
        // the client state as alert inputs, and the documents that report it.
        // `devices` is the Alpaca device list (Alpaca::Backend::devices).
        void clientSilenceMs(const Config &cfg, uint32_t (&out)[Alpaca::MAX_DEVICES]);
        // What the imaging-app watch saw at `nowMs`, for each of `devices`.
        struct ClientSnapshot
        {
            const Alpaca::ClientWatch &watch;
            const std::vector<Alpaca::DeviceInfo> &devices;
            uint32_t nowMs;
        };
        // `localTime` is "HH:MM" when the clock is set (else anything else).
        void addClientInputs(Alerts::AlertInputs &inputs, const ClientSnapshot &clients, const Config &cfg, const std::string &localTime);
        // /api/status "alpaca": {enabled, clients: {<typeKey>: {...}}}.
        void writeClientWatch(
            JsonObject alpaca,
            const Alpaca::ClientWatch &watch,
            const std::vector<Alpaca::DeviceInfo> &devices,
            const Config &cfg,
            uint32_t nowMs);

        // When alerts go out: the setting, and the /api/alerts/armed document
        // (also /api/status "alerts").
        Alerts::SendMode sendMode(const Config &cfg);
        // The mode the schedule acts on: the saved one, or "any time" while Alpaca
        // is off (SQMeter spec 020 D-12).
        Alerts::SendMode effectiveSendMode(const Config &cfg);
        void writeAlertSchedule(JsonObject target, const Alerts::ScheduleState &state, const Config &cfg, uint32_t nowMs);

        // One alert pass: the engine's raw alerts given their configured
        // level, sound and wording; Off events dropped.
        struct AlertStep
        {
            std::vector<Alerts::Alert> outgoing;
        };
        AlertStep runAlerts(
            Alerts::AlertEngine &engine,
            const Alerts::AlertInputs &inputs,
            const Alerts::AlertRules &rules,
            const AlertSources &sources,
            const LocalClock &clock);

        // "Test" on an event row of the Alerts settings: a sample of each event.
        struct SampleAlert
        {
            const char *key; // event key, e.g. "client_lost"
            Alerts::AlertType type;
            const char *title; // built-in title
            const char *label; // "The imaging app stops checking"
        };
        const SampleAlert *sampleAlert(const std::string &key); // nullptr if unknown
        // The level, sound and wording chosen for a test of an event.
        struct TestWording
        {
            uint8_t level = 0;
            std::string sound;
            std::string title;
            std::string message;
        };
        // The test notification: the generic one (sample == nullptr) or a
        // sample of an event in the given level, sound and wording.
        Alerts::Alert buildTestAlert(
            const SampleAlert *sample, const TestWording &wording, const AlertSources &sources, const LocalClock &clock);
    } // namespace Core
} // namespace SQM
