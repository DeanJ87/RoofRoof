#pragma once

#include "AlertDispatcher.h"
#include "AlertEngine.h"
#include "AlertOutbox.h"
#include "AlpacaProtocol.h"
#include "AlpacaRouter.h"
#include "Config.h"
#include "ConfigBackup.h"
#include "ConfigSave.h"
#include "DeviceCore.h"
#include "DiagDocuments.h"
#include "DiagSchedule.h"
#include "HaDiscovery.h"
#include "InputsReport.h"
#include "MQTTClient.h"
#include "PlatformHold.h"
#include "RoofStatus.h"
#include "RoofTypes.h"
#include "SettingsDeps.h"
#include "SqmeterSecrets.h"
#include "Telemetry.h"
#include "TimeManager.h"
#include "WebReply.h"
#include <ArduinoJson.h>
#include <AsyncUDP.h>
#include <AsyncWebSocket.h>
#include <ESPAsyncWebServer.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace SQM
{
    class RoofControl;
    class Diagnostics;

    // The device's HTTP server: the REST API, the live-update WebSocket, the
    // web UI, Alpaca, alerts and the MQTT documents (SQMeter's WebServer
    // with the sensors, safety monitor and display removed). RoofRoof spec 002
    // onwards adds the roof.
    class WebServer
    {
    public:
        using GetConfigCallback = std::function<const Config &()>;
        // Spec 021: builds the settings to save from the live ones (`next`
        // starts as a copy); false saves nothing.
        using EditConfig = std::function<bool(const Config &live, Config &next)>;
        // Runs `edit`, saves and applies under the one settings save lock, and
        // counts the revision there. False when the edit declined or the save failed.
        using UpdateConfigCallback = std::function<bool(const EditConfig &edit)>;

        WebServer(TimeManager *timeMgr, MQTTClient *mqtt, GetConfigCallback getConfig, UpdateConfigCallback updateConfig);
        ~WebServer();

        WebServer(const WebServer &) = delete;
        WebServer &operator=(const WebServer &) = delete;

        // The roof (spec 003); before begin(). Without it the roof routes refuse.
        void setRoof(RoofControl *control);
        // Spec 017: advanced diagnostics (its routes, stream and MQTT); before begin().
        void setDiagnostics(Diagnostics *source) { diagnostics = source; }
        // A restart is due (the roof refuses to open meanwhile); a close cancels
        // it unless it can't be cancelled (after a filesystem upload stopped
        // part-way, the filesystem is half erased: it runs once the roof stops).
        // The timer runs it only through PlatformGuard (spec 010): never while
        // the roof moves or a close waits, an ordinary one never while the
        // close sequence is busy; once committed, open and close are refused.
        static bool restartScheduled();
        static bool restartCancellable();
        static bool restartCommitted();
        static void cancelRestart();
        static bool scheduleMandatoryRestart(uint32_t delayMs) { return scheduleRestart(delayMs, true); }
        void begin();
        void handle();
        // No alert queued or being delivered.
        bool alertsIdle() const;
        // Main loop: a critical roof event from the close sequence (spec 005),
        // with its settings applied (spec 007: level never below urgent, sound,
        // wording keeping the reason), to every channel that is on, past the
        // alert pause, the send mode, the start-up grace and the master switch.
        // Returns the record id for roofAlertOutcome() (0: not stored).
        uint32_t raiseRoofAlert(const Alerts::Alert &alert);
        // Spec 030, main loop: an alert waits in the outbox until a channel takes
        // it (critical ones raw, finished each time they are sent, and kept in
        // NVS meanwhile). `resolvable`: dropped when its condition ends.
        void queueRoofAlert(const Alerts::Alert &alert, bool resolvable) { alertOutbox.push(alert, resolvable); }
        void resolveRoofAlert(Alerts::AlertType type) { alertOutbox.resolve(type); }
        // The longest gap between two sends of a waiting alert (the reminder interval).
        void setAlertMaxGap(uint64_t ms) { alertOutbox.setMaxGap(ms); }
        // Main loop, before begin(): where the alert pass reads the roof's
        // conditions for the non-critical roof events (spec 007).
        using RoofConditions = std::function<Alerts::RoofInputs()>;
        void setRoofConditions(RoofConditions source) { roofConditions = std::move(source); }
        // Before begin(): the automatic close's phase name (spec 008: the status
        // and the MQTT document). Called from any task, so it must be.
        using ClosePhase = std::function<const char *()>;
        void setClosePhase(ClosePhase source) { closePhase = std::move(source); }
        // Spec 026 (any task): the stand-down's seconds left (-1: not counting),
        // and a person's release of it (nullptr: accepted, else why not).
        // Spec 044: with whether those seconds count down to a person's stop lapsing.
        using StandDownSeconds = std::function<RoofIo::CloseRearm()>;
        using ReleaseHold = std::function<const char *()>;
        void setCloseHold(StandDownSeconds seconds, ReleaseHold release)
        {
            standDownSeconds = std::move(seconds);
            releaseHold = std::move(release);
        }
        // Spec 030 (any task): the automatic close's weather hold.
        using WeatherHoldSource = std::function<RoofIo::WeatherHoldStatus()>;
        void setWeatherHold(WeatherHoldSource source) { weatherHoldSource = std::move(source); }
        // Spec 030 (any task): the roof needs a person (status, MQTT, the banner).
        using NeedsPersonSource = std::function<RoofIo::NeedsPersonStatus()>;
        void setNeedsPerson(NeedsPersonSource source) { needsPersonSource = std::move(source); }
        // Spec 013: the daylight state for the status document (any task).
        using DaylightSource = std::function<RoofIo::DaylightStatus()>;
        void setDaylight(DaylightSource source) { daylightSource = std::move(source); }
        // Spec 020: the status document's "location" section (any task; it
        // only copies), and whether the roof is busy (the copy is refused then).
        // It writes "location" and "sync" into the status document.
        using SiteStatus = std::function<void(JsonDocument &)>;
        void setSiteStatus(SiteStatus source) { siteStatus = std::move(source); }
        using BusyProbe = std::function<bool()>;
        void setRoofBusy(BusyProbe probe) { roofBusy = std::move(probe); }
        // Every settings save, under the settings save lock (spec 020's own
        // saves too): open pages see the new revision, and spec 021's stale
        // check compares against it.
        void noteConfigSaved() { ++configRevision; }
        // Spec 015: the weather sources, the park and N.I.N.A.'s reading as
        // last evaluated, for GET /api/roof/inputs (any task; it only copies).
        using InputsSource = std::function<std::optional<Safety::InputsReport>()>;
        void setInputs(InputsSource source) { inputsSource = std::move(source); }
        // Any task: whether a channel took that alert.
        AlertDispatcher::Outcome roofAlertOutcome(uint32_t id) const
        {
            return alertDispatcher ? alertDispatcher->outcome(id) : AlertDispatcher::Outcome::Failed;
        }

        // The least stack the alert task has had left (0: it hasn't run), for
        // the crash snapshot. Any task.
        uint32_t alertStackLeast() const { return alertDispatcher ? alertDispatcher->stackLeastBytes() : 0; }

        // Broadcast status data to /ws/status clients.
        void broadcastStatusData();
        void broadcastStatusIfDue(uint32_t now);

        // The setup screen is trying new WiFi credentials (POST /api/wifi/connect).
        bool isWifiConnectPending() const { return wifiConnectActive.load(); }
        // `mandatory`: a close may not cancel it (RoofIo::RestartPlan).
        static bool scheduleRestart(uint32_t delayMs, bool mandatory = false);

    private:
        static constexpr const char *TAG = "WebServer";
        static constexpr uint16_t PORT = 80;
        // Spec 045: /assets/ files carry their content's hash in their names.
        static constexpr const char *ASSET_CACHE_CONTROL = "public, max-age=31536000, immutable";
        static constexpr uint32_t ALERT_PASS_INTERVAL_MS = 1000;
        static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;

        AsyncWebServer server;
        AsyncWebSocket wsStatus;           // /ws/status
        AsyncWebSocket wsDiag{"/ws/diag"}; // spec 017: the live diagnostics stream
        std::map<uint32_t, uint32_t> wsDiagClients;
        // Live-update clients closed since boot (SQMeter spec 011 FR-008): new
        // ones past the per-endpoint limit (spec 037), and ones that stopped reading.
        uint32_t wsRefused = 0;
        uint32_t wsStalled = 0;
        // Live-update clients by id, with when each one's queue was first seen
        // full (0 = not full), or WS_REFUSE / WS_REFUSED for one past the limit
        // (spec 037). Events arrive on the network task, the sweep runs on the
        // loop task.
        std::map<uint32_t, uint32_t> wsStatusClients;
        std::mutex wsClientsLock;
        static constexpr uint32_t WS_REFUSED = UINT32_MAX - 1; // closed with TOO_MANY_PAGES
        static constexpr uint32_t WS_REFUSE = UINT32_MAX;      // to be closed by the loop task
        // Imaging-app connections restored after a restart the device caused.
        bool alpacaConnectionsRestored = false;

        TimeManager *timeManager;
        MQTTClient *mqttClient;
        RoofControl *roof = nullptr;
        Diagnostics *diagnostics = nullptr;
        // Spec 017 (src/WebServerDiag.cpp).
        uint32_t lastDiagBroadcast = 0;
        uint32_t lastDiagMqttCheck = 0;
        Diag::MqttSchedule diagMqtt;
        bool diagMqttStarted = false;
        uint32_t diagMqttRevision = 0;
        bool diagSummaryPending = false;
        void setupDiagRoutes();
        void handleDiagLive(AsyncWebServerRequest *request);
        void handleDiagMoves(AsyncWebServerRequest *request);
        void sendMoveList(AsyncWebServerRequest *request, const Diag::Clock &clock);
        void handleDiagClear(AsyncWebServerRequest *request);
        void onDiagWebSocketEvent(AsyncWebSocketClient *client, AwsEventType type);
        void broadcastDiag(uint32_t now);
        void publishDiag(uint32_t now);
        bool diagOn() const;
        void writeDiagLive(HeapSafe::ChunkText &out) const; // spec 031
        Diag::SystemLive diagSystem() const;
        // Spec 029 (src/WebServerCrash.cpp).
        void setupCrashRoutes();
        void handleCrashDocument(AsyncWebServerRequest *request);
        void handleHeapCensus(AsyncWebServerRequest *request); // spec 038
        uint32_t lastRoofRevision = 0;
        uint32_t lastRoofBroadcast = 0;
        ClosePhase closePhase;
        StandDownSeconds standDownSeconds;
        WeatherHoldSource weatherHoldSource;
        NeedsPersonSource needsPersonSource;
        ReleaseHold releaseHold;
        DaylightSource daylightSource;
        InputsSource inputsSource;
        const char *lastClosePhase = nullptr; // as last broadcast on /ws/status
        GetConfigCallback getConfigCallback;
        UpdateConfigCallback updateConfigCallback;

        uint32_t lastStatusBroadcast = 0;
        uint32_t lastAlertPass = 0;
        uint32_t lastAlertsRevision = 0;
        std::atomic<uint32_t> configRevision{0};
        uint32_t lastConfigRevision = 0;
        // Read by the roof's command blockers (any task): a WiFi change or a
        // scan being started makes a close wait (spec 010).
        std::atomic<bool> wifiChanging{false}; // from the claim until joined (the hold is bounded in time)
        std::atomic<uint32_t> wifiChangeAtMs{0};
        std::atomic<bool> wifiScanStarting{false};
        std::atomic<uint32_t> wifiScanAtMs{0};
        std::atomic<bool> wifiConnectActive{false};
        bool wifiConnectConfigSaved = false;
        uint32_t wifiConnectStartedAt = 0;
        std::string pendingWifiSSID;
        std::string pendingWifiPassword;
        // A firmware or web UI upload is being written (the alert sender waits).
        static inline std::atomic<bool> uploadActive{false};

        AsyncUDP alpacaDiscoveryUdp; // answers in the network task, not the main loop
        // IPv6 discovery (ff12::a1:2345) needs an IPv6 address first; retried from handle().
        bool alpacaIpv6Pending = false;
        uint32_t lastAlpacaIpv6Attempt = 0;
        void retryAlpacaIpv6Discovery(uint32_t now);
        // begin(), step by step.
        void restoreAlertSchedule();
        void subscribeArmCommands();
        // The roof over MQTT (spec 008, src/WebServerRoof.cpp), all on the main loop.
        void subscribeRoofCommands();
        void onRoofCommand(const std::string &payload, RoofIo::Mqtt::Delivery delivery);
        void publishRoofResults();
        void publishRoofState();
        RoofIo::Mqtt::StateSchedule roofStateSchedule;
        bool roofBusyForMqtt() const;
        static constexpr uint32_t ROOF_STATE_CHECK_MS = 100;
        uint32_t lastRoofStateCheck = 0;
        std::vector<RoofIo::Mqtt::Result> pendingRoofResults; // published on the next pass, outside PubSubClient's callback
        // Spec 046 (src/WebServerTelemetry.cpp): <base>/telemetry and <base>/move,
        // from the state check's snapshot, into fixed stack buffers.
        void publishTelemetry(const RoofIo::Snapshot &snapshot);
        void publishMoveRecord(const RoofIo::Snapshot &snapshot, uint32_t now);
        Telemetry::Schedule telemetrySchedule;
        Telemetry::MoveCue telemetryMoveCue;
        bool telemetryMovePending = false;
        uint32_t telemetryMoveConnection = 0; // the MQTT connection the pending record finished on
        uint32_t lastTelemetryMoveCheck = 0;
        static constexpr uint32_t TELEMETRY_MOVE_CHECK_MS = 1000;
        void sendPendingAlertTest();
        void startAlpacaDiscovery();
        static void handleNotFound(AsyncWebServerRequest *request);
        // The Alpaca HTTP API lives in lib/AlpacaLogic (Alpaca::Router) so the
        // CI simulator runs the same code; this feeds it the device's state.
        class AlpacaBackend : public Alpaca::Backend
        {
        public:
            explicit AlpacaBackend(WebServer &owner)
                : owner(owner)
            {
            }
            bool alpacaEnabled() const override;
            std::vector<Alpaca::DeviceInfo> devices() const override;
            std::string serverName() const override;
            std::string location() const override;
            std::string timestampUtc() const override;
            // The roof as the Dome (spec 006), through RoofControl with the client origin.
            Alpaca::DomeStatus domeStatus() const override;
            Alpaca::DomeAnswer domeCommand(Alpaca::DomeAction action) override;
            // Spec 043: the roof's position for the telescope as read-only switches.
            std::vector<Alpaca::SwitchReading> switches() const override;

        private:
            WebServer &owner;
        };
        static Alpaca::ServerIdentity alpacaIdentity();
        AlpacaBackend alpacaBackend{*this};
        Alpaca::Router alpacaRouter{alpacaBackend, alpacaIdentity()};
        TaskHandle_t loopTaskHandle = nullptr;

        // Alerts
        Alerts::AlertEngine alertEngine;
        RoofConditions roofConditions;
        bool roofAnnouncedRestored = false;
        // Alerts off means off: whether Pushover could send at the last pass,
        // and the app token it would cancel the emergencies with.
        bool pushoverWasLive = false;
        std::string pushoverCancelToken;
        void keepRoofAnnounced();

        // When alerts go out (SQMeter spec 021): the send mode and the pause
        // state ("armed"), with why and since when. Saved in NVS. Pause/resume
        // requests come from HTTP (AsyncTCP task) and MQTT; the loop task
        // applies them, and Alpaca connects in the alert pass.
        Alerts::AlertSchedule alertSchedule;
        // -1 none, else source * 2 + (resume ? 1 : 0), source an Alerts::ScheduleReason.
        std::atomic<int8_t> pendingArm{-1};
        static int8_t encodeArm(bool resume, Alerts::ScheduleReason source)
        {
            return static_cast<int8_t>(static_cast<int>(source) * 2 + (resume ? 1 : 0));
        }
        // Whether the imaging app is still checking each Alpaca device.
        Alpaca::ClientWatch clientWatch;
        // Copies for the HTTP handlers, which run on the AsyncTCP task.
        Alerts::ScheduleState scheduleShared;
        Alpaca::ClientWatch clientWatchShared;
        mutable portMUX_TYPE scheduleLock = portMUX_INITIALIZER_UNLOCKED;
        void shareSchedule();
        Alerts::ScheduleState sharedSchedule() const; // with any pending pause/resume applied
        Alpaca::ClientWatch sharedClientWatch() const;
        uint32_t mqttArmedConnection = 0xFFFFFFFF;
        void applyPendingArm();
        void scheduleChanged(bool wasSending);
        void publishArmedState();
        std::unique_ptr<AlertDispatcher> alertDispatcher;
        AlertOutbox alertOutbox; // spec 030
        // Set by the HTTP handler, sent from the loop task.
        struct PendingAlertTest
        {
            uint8_t mask = 0;
            const Core::SampleAlert *sample = nullptr; // nullptr: the generic test
            uint8_t level = 2;
            char sound[33] = {};
            char title[AlertsConfig::MAX_TEMPLATE_TITLE + 1] = {};
            char message[AlertsConfig::MAX_TEMPLATE_MESSAGE + 1] = {};
        };
        PendingAlertTest pendingAlertTest;
        portMUX_TYPE pendingAlertTestLock = portMUX_INITIALIZER_UNLOCKED;
        std::string discoveryKey;
        uint32_t discoveryConnection = 0xFFFFFFFF;
        uint32_t discoveryRevision = 0;
        HaDiscovery::Device discoveryDevice;
        HaDiscovery::Groups discoveryGroupsNow;
        bool discoveryWasOn = false;
        // Spec 048: one config at a time; the marker of this set, and of the
        // set this boot last sent whole (0: none).
        HaDiscovery::Pacer discoveryPacer;
        uint32_t discoveryMarker = 0;
        uint32_t discoveryPublished = 0;
        void publishDiscovery();
        void restartDiscovery(uint32_t connection, uint32_t revision);
        void stepDiscovery();
        void subscribeDiscoveryMarker();
        void processAlerts();
        void watchClients(Alerts::AlertInputs &inputs, const Config &cfg, const std::string &localTime);
        void sendAlerts(const Core::AlertStep &step, const Config &cfg);
        void sendQueuedAlerts();
        void watchAlertSwitches(const AlertsConfig &alerts);

        // What the settings dependencies need to know (lib/SettingsDeps).
        Deps::Facts settingsFacts() const;
        Deps::Facts networkFacts() const;
        // Alert channels switched on but inactive, with the reason. Alerts
        // being off doesn't block: tests work while alerts are off.
        ChannelBlocks channelBlocks() const;
        // "HH:MM" and "YYYY-MM-DD" in the device's time zone, or "--:--"/"--" before the clock is set.
        static void localClock(std::string &timeText, std::string &dateText);
        void setupAlertRoutes();
        void handleAlertTest(AsyncWebServerRequest *request);
        void handleAlertsClear(AsyncWebServerRequest *request);
        void handleArm(AsyncWebServerRequest *request, bool armed);
        void handleAlertsArmed(AsyncWebServerRequest *request);
        void handleAlertsRecent(AsyncWebServerRequest *request);

        // Setup route handlers
        void setupStaticRoutes();
        void setupAPIRoutes();
        void setupWebSocket();
        void setupOTA();
        void handleFsUploadDone(AsyncWebServerRequest *request);
        void handleFirmwareUploadDone(AsyncWebServerRequest *request);
        void setupAlpacaRoutes();
        void handleAlpacaRequest(AsyncWebServerRequest *request);

        // API endpoint handlers
        void handleGetStatus(AsyncWebServerRequest *request);
        void handleGetConfig(AsyncWebServerRequest *request);
        void handleRestart(AsyncWebServerRequest *request);
        void handleWiFiScan(AsyncWebServerRequest *request);
        void handleMQTTTest(AsyncWebServerRequest *request, JsonVariant &json);
        void pollWiFiConnect();
        // setupAPIRoutes(), by group (registration order matters: more
        // specific paths first).
        void setupSettingsRoutes();
        void setupNetworkRoutes();
        void handleSettingsEffective(AsyncWebServerRequest *request);
        void handleSetConfig(AsyncWebServerRequest *request, JsonVariant &json);
        // Saves the settings `edit` builds from the live ones under the save lock
        // (spec 021) and applies what takes effect at once (src/main.cpp),
        // counted as a flash write (spec 010); answers 409 when it must wait for
        // the roof (or, with `restarts`, while a restart would be held) and 500
        // when the save failed. True when saved. When the edit declines, nothing
        // is answered: the caller says why.
        bool editAsFlashWrite(AsyncWebServerRequest *request, const EditConfig &edit, bool restarts = false);
        // Spec 021: the save's answer, 409 for a save from an older page.
        void answerConfigSave(AsyncWebServerRequest *request, bool saved, const std::string &reason, const ConfigSave::Check &stale);

        // The roof (src/WebServerRoof.cpp).
        void setupRoofRoutes();
        void handleRoofCommand(AsyncWebServerRequest *request, Roof::Command command);
        void handleRoofInputs(AsyncWebServerRequest *request);
        void handleRoofClearFault(AsyncWebServerRequest *request);
        void handleReleaseHold(AsyncWebServerRequest *request, JsonVariant &json);
        // Spec 016: the calibration run.
        void handleCalibrationStart(AsyncWebServerRequest *request, JsonVariant &json);
        void handleCalibrationAbort(AsyncWebServerRequest *request);
        void handleCalibrationConfirm(AsyncWebServerRequest *request, JsonVariant &json);
        void handleCalibrationStatus(AsyncWebServerRequest *request);
        // Spec 019: jog and teach the ends (src/WebServerTeach.cpp).
        void setupTeachRoutes();
        void handleJog(AsyncWebServerRequest *request, JsonVariant &json);
        void handleTeachMark(AsyncWebServerRequest *request, JsonVariant &json);
        void handleTeachConfirm(AsyncWebServerRequest *request, JsonVariant &json);
        void handleTeachDiscard(AsyncWebServerRequest *request);
        void handleTeachStatus(AsyncWebServerRequest *request);
        // Answers 409 with the reason and returns true while `action` must wait
        // (spec 010, RoofIo::platformHold): the roof moves, a close waits, or
        // for restarts, firmware and Wi-Fi changes the close sequence is busy.
        bool refuseIfHeld(AsyncWebServerRequest *request, RoofIo::PlatformAction action);
        // Roof commands need the X-RoofRoof: 1 header (answers 403 without it).
        bool requireCommandHeader(AsyncWebServerRequest *request);
        bool roofMoving() const;
        // Uploads and the roof (src/WebServerUpdates.cpp): per-request state in _tempObject.
        bool uploadMayWrite(AsyncWebServerRequest *request, size_t index, bool firmware);
        bool answerStoppedUpload(AsyncWebServerRequest *request);
        // The alerts pause state waits for the roof to stop before it is saved.
        bool armedSavePending = false;
        void saveArmedState();
        void appendRoof(JsonDocument &doc) const;
        // The roof's snapshot with the close phase filled in (not started: the default).
        RoofIo::Snapshot roofSnapshot() const;
        // Spec 022: the test box's bypasses in effect now, from the settings and the clock.
        TestBox::State testBoxState() const;

        // Spec 027: POST /api/nina/test (src/WebServerSite.cpp).
        void handleNinaTest(AsyncWebServerRequest *request);
        // Spec 020: POST /api/sqmeter/site and /api/sqmeter/test (src/WebServerSite.cpp).
        struct SiteJob;
        bool siteJobAllowed(AsyncWebServerRequest *request);
        void launchSiteJob(SiteJob *job);
        static inline std::atomic<bool> siteJobRunning{false};
        SiteStatus siteStatus;
        BusyProbe roofBusy;
        void setupSiteRoutes();
        // Spec 023 (src/WebServerPins.cpp): the pin setup and the wiring check.
        void setupPinRoutes();
        void handleGetPins(AsyncWebServerRequest *request);
        void handleValidatePins(AsyncWebServerRequest *request, JsonVariant &json);
        void handleStartWiringCheck(AsyncWebServerRequest *request);
        void appendPinsStatus(JsonDocument &doc) const;
        // A save that changes the pins or the network mode while the roof is busy: why not ("" when fine).
        std::string pinChangeHeld(const Config &live, const Config &next) const;
        bool refuseIfWifiOff(AsyncWebServerRequest *request);
        void handleSqmeterSite(AsyncWebServerRequest *request, bool test);
        static void runSiteJob(void *arg);
        void appendSite(JsonDocument &doc) const;
        // Spec 024: SQMeter's secrets from the last copy, held for the save
        // (Site::SECRETS_HELD_MS), never sent to a browser.
        std::mutex copiedLock;
        std::unique_ptr<CopiedSecrets> copied;
        uint32_t copiedAtMs = 0;
        int fetchSite(SiteJob &job, HeapSafe::ChunkText &body);
        void holdCopied(const Site::SiteConfig &site, const Site::SecretsRead &read, Site::SecretStates &states);
        std::unique_ptr<CopiedSecrets> heldCopied();

        // Settings backup and restore (SQMeter spec 033, src/WebServerBackup.cpp).
        struct BackupJob;
        struct StagedRestore
        {
            explicit StagedRestore(const Config &current)
                : preview(current)
            {
            }
            std::string token;
            Backup::Preview preview; // preview.candidate is what apply saves
            uint32_t revision = 0;
            uint32_t stagedAtMs = 0;
        };
        static inline std::atomic<bool> backupJobRunning{false};
        std::unique_ptr<StagedRestore> stagedRestore; // the previewed restore, until applied
        std::mutex stagedRestoreLock;
        void setupBackupRoutes();
        void handleBackupStart(AsyncWebServerRequest *request, bool preview);
        void handleBackupApply(AsyncWebServerRequest *request);
        std::unique_ptr<StagedRestore> takeStaged(const std::string &token);
        static void runBackupJob(void *arg);
        static std::string makeBackupFile(BackupJob &job, int &status);
        std::string previewRestore(BackupJob &job, int &status);
        static Backup::DeviceInfo backupDevice();
        void handleWiFiConnect(AsyncWebServerRequest *request, JsonVariant &json);

        // WebSocket handlers
        // False: the client is past the limit and will be refused (spec 037).
        bool prepareWebSocketClient(AsyncWebSocket &socket, std::map<uint32_t, uint32_t> &clients, AsyncWebSocketClient *client);
        void capWebSocketClients(AsyncWebSocket &socket, std::map<uint32_t, uint32_t> &clients);
        void noteWebSocketClosed(std::map<uint32_t, uint32_t> &clients, AsyncWebSocketClient *client);
        void closeStalledClients(AsyncWebSocket &socket, std::map<uint32_t, uint32_t> &clients, uint32_t now);
        void appendConnections(JsonDocument &doc) const;
        void restoreAlpacaConnections();
        void rememberAlpacaConnections();
        void onStatusWebSocketEvent(AsyncWebSocketClient *client, AwsEventType type);
        void sendFirstStatus(AsyncWebSocketClient *client) const;

        // Helper functions
        bool requireAuth(AsyncWebServerRequest *request) const;
        // The request carries the password when protection is on (no reply sent).
        bool requestAuthorised(AsyncWebServerRequest *request) const;
        // Spec 031: /api/status and the live frame, in sections (src/WebServerStatus.cpp).
        void writeStatus(HeapSafe::ChunkText &out) const;
        // Spec 045: with the caller's section pool (the live frame's, kept).
        void writeStatus(HeapSafe::ChunkText &out, JsonDocument &doc) const;
        // writeStatus() sections, in document order.
        void appendFirmware(JsonDocument &doc) const;
        void appendRuntime(JsonDocument &doc) const;
        void appendTime(JsonDocument &doc) const;
        void appendWifi(JsonDocument &doc) const;
        void appendMqttStatus(JsonDocument &doc) const;
        static WebReply::ErrorText createErrorJson(const char *error);
    };

} // namespace SQM
