#include "WebServer.h"
#include "JsonStream.h"
#include "Logger.h"
#include "NetState.h"
#include "PlatformGuard.h"
#include "WebServerShared.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ctime>
#include <esp_attr.h>
#include <esp_timer.h>

// Alerts (engine, schedule, dispatch) and the /api/alerts routes.

namespace SQM
{
    using namespace WebShared;

    namespace
    {
        // The roof conditions already announced (spec 007 FR-012): kept in
        // RTC memory, which survives a reset or a crash but not a power cut,
        // so a board that keeps resetting doesn't repeat the same alert.
        struct KeptAnnounced
        {
            uint32_t magic;
            uint32_t bits;
            uint32_t check;
        };
        constexpr uint32_t KEPT_ANNOUNCED_MAGIC = 0x5EC00701u;
        RTC_NOINIT_ATTR KeptAnnounced keptAnnounced;
    } // namespace

    void WebServer::keepRoofAnnounced()
    {
        if (!roofAnnouncedRestored)
        {
            // Before the engine's first pass after a start.
            roofAnnouncedRestored = true;
            if (keptAnnounced.magic == KEPT_ANNOUNCED_MAGIC && Alerts::announcedValid(keptAnnounced.bits, keptAnnounced.check))
                alertEngine.restoreAnnouncedRoof(static_cast<uint8_t>(keptAnnounced.bits));
            return;
        }
        const uint32_t bits = alertEngine.announcedRoof();
        if (keptAnnounced.magic == KEPT_ANNOUNCED_MAGIC && keptAnnounced.bits == bits &&
            keptAnnounced.check == Alerts::announcedCheck(bits))
            return;
        keptAnnounced.magic = 0;
        keptAnnounced.bits = bits;
        keptAnnounced.check = Alerts::announcedCheck(bits);
        keptAnnounced.magic = KEPT_ANNOUNCED_MAGIC;
    }

    void WebServer::localClock(std::string &timeText, std::string &dateText)
    {
        char clock[8] = "--:--";
        char date[12] = "--";
        const time_t now = time(nullptr);
        if (now >= Core::CLOCK_VALID_EPOCH)
        {
            struct tm local;
            localtime_r(&now, &local);
            strftime(clock, sizeof(clock), "%H:%M", &local);
            strftime(date, sizeof(date), "%Y-%m-%d", &local);
        }
        timeText = clock;
        dateText = date;
    }

    void WebServer::processAlerts()
    {
        const Config &cfg = getConfigCallback();
        Alerts::AlertInputs in;
        // 64-bit microseconds: seconds that don't wrap after 49.7 days.
        in.nowSeconds = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
        Core::LocalClock clock;
        localClock(clock.time, clock.date);
        watchClients(in, cfg, clock.time);
        if (roofConditions)
            in.roof = roofConditions();
        keepRoofAnnounced(); // restores before the first pass
        watchAlertSwitches(cfg.alerts);

        // Always run the engine so its state tracks reality while alerts are
        // off. Each alert gets its configured level, sound and wording;
        // everything raised in the same pass goes out as one notification.
        const time_t wallClock = time(nullptr);
        const uint32_t epoch = wallClock >= Core::CLOCK_VALID_EPOCH ? static_cast<uint32_t>(wallClock) : 0;
        const Core::AlertStep step = Core::runAlerts(alertEngine, in, Core::alertRules(cfg), Core::AlertSources{cfg}, clock);
        keepRoofAnnounced();
        sendAlerts(step, cfg);
        sendQueuedAlerts(); // spec 030: everything waiting, the roof's critical alerts included

        // Only after this pass's alerts went out: a clean disconnect's
        // "imaging app disconnected" is sent before it pauses alerts.
        const bool wasSending = alertSchedule.state().sending;
        if (alertSchedule.update(Core::effectiveSendMode(cfg), alpacaRouter.anyConnected(), millis(), epoch))
            scheduleChanged(wasSending);
        portENTER_CRITICAL(&scheduleLock);
        clientWatchShared = clientWatch;
        portEXIT_CRITICAL(&scheduleLock);
    }

    // The imaging app: is each Alpaca device still being checked?
    void WebServer::watchClients(Alerts::AlertInputs &in, const Config &cfg, const std::string &localTime)
    {
        Alpaca::DeviceActivity activity[Alpaca::MAX_DEVICES];
        for (size_t i = 0; i < Alpaca::MAX_DEVICES; ++i)
            activity[i] = alpacaRouter.activity(i);
        uint32_t silenceMs[Alpaca::MAX_DEVICES];
        Core::clientSilenceMs(cfg, silenceMs);
        clientWatch.update(activity, silenceMs, cfg.alpaca.enabled, millis());
        const std::vector<Alpaca::DeviceInfo> devices = alpacaBackend.devices();
        Core::addClientInputs(in, {clientWatch, devices, millis()}, cfg, localTime);
    }

    // Push channels need the master switch. Paused: state is still tracked,
    // nothing goes out.
    void WebServer::sendAlerts(const Core::AlertStep &step, const Config &cfg)
    {
        if (step.outgoing.empty())
            return;
        for (const Alerts::Alert &alert : Core::alertsToSend(step.outgoing, cfg.alerts, alertSchedule.state().sending))
            alertOutbox.push(alert, false); // spec 030: sent again until a channel takes it
    }

    namespace
    {
        // A queued alert that no longer goes out (alerts paused or switched off since).
        constexpr uint32_t HELD_BACK_ID = UINT32_MAX;

        CloseSeq::Delivery deliveryOf(AlertDispatcher::Outcome outcome)
        {
            switch (outcome)
            {
            case AlertDispatcher::Outcome::Delivered:
                return CloseSeq::Delivery::Delivered;
            case AlertDispatcher::Outcome::Pending:
                return CloseSeq::Delivery::Pending;
            case AlertDispatcher::Outcome::NoChannel:
                return CloseSeq::Delivery::NoChannel;
            default:
                return CloseSeq::Delivery::Failed;
            }
        }
    } // namespace

    // Spec 030: the outbox sends what is due; a critical alert gets its
    // settings each time (raiseRoofAlert), the rest go out as they were raised
    // unless alerts were paused or switched off meanwhile.
    void WebServer::sendQueuedAlerts()
    {
        if (!alertDispatcher)
            return;
        const auto send = [this](const CloseSeq::QueuedAlert &queued) -> uint32_t
        {
            if (queued.critical)
                return raiseRoofAlert(queued.alert);
            const Config &cfg = getConfigCallback();
            if (!Core::alertGoesOut(queued.alert.type, cfg.alerts, alertSchedule.state().sending))
                return HELD_BACK_ID;
            return alertDispatcher->dispatch(queued.alert, cfg.alerts, cfg.deviceName, ALERT_CHANNELS_ALL, channelBlocks());
        };
        const auto probe = [this](uint32_t id)
        { return id == HELD_BACK_ID ? CloseSeq::Delivery::NoChannel : deliveryOf(alertDispatcher->outcome(id)); };
        alertOutbox.handle(NetState::online(), send, probe);
    }

    uint32_t WebServer::raiseRoofAlert(const Alerts::Alert &alert)
    {
        const Config &cfg = getConfigCallback();
        if (!alertDispatcher)
            return 0;
        // Not held by the pause, the send mode or the grace: a roof left open
        // in the rain is not a notice the owner chose to hold back. The master
        // switch and the event's level do hold it: alerts off means off (owner
        // decision 2026-12-31). Only the channels switched on are used. The
        // settings set the level, sound and wording (spec 007).
        Core::LocalClock clock;
        localClock(clock.time, clock.date);
        // Owner decision 2026-11-24: a test box's critical alerts never wake anyone.
        const bool testBox = TestBox::quietsCriticals(testBoxState());
        const Alerts::Alert finished = Core::finishCriticalAlert(alert, Core::AlertSources{cfg}, clock, testBox);
        if (!Core::criticalGoesOut(finished, cfg.alerts, alertSchedule.state().sending))
        {
            // Raised, logged and on the status; sent to no channel. The outbox
            // drops it (no channel), so switching alerts back on doesn't send a
            // backlog; a lasting condition's reminder still comes.
            Logger::info(TAG, "Not sent (alerts off, or the event's level is off): %s", finished.title.c_str());
            return HELD_BACK_ID;
        }
        return alertDispatcher->dispatch(finished, cfg.alerts, cfg.deviceName, ALERT_CHANNELS_ALL, channelBlocks());
    }

    void WebServer::applyPendingArm()
    {
        const int8_t requested = pendingArm.exchange(-1);
        if (requested < 0)
            return;
        const bool wasSending = alertSchedule.state().sending;
        const time_t wallClock = time(nullptr);
        const int64_t epoch = wallClock >= Core::CLOCK_VALID_EPOCH ? static_cast<int64_t>(wallClock) : 0;
        if (alertSchedule.command((requested & 1) != 0, static_cast<Alerts::ScheduleReason>(requested / 2), millis(), epoch))
            scheduleChanged(wasSending);
    }

    void WebServer::shareSchedule()
    {
        portENTER_CRITICAL(&scheduleLock);
        scheduleShared = alertSchedule.state();
        portEXIT_CRITICAL(&scheduleLock);
    }

    Alerts::ScheduleState WebServer::sharedSchedule() const
    {
        portENTER_CRITICAL(&scheduleLock);
        Alerts::ScheduleState state = scheduleShared;
        portEXIT_CRITICAL(&scheduleLock);
        // A pause/resume the loop hasn't applied yet already counts.
        const int8_t pending = pendingArm.load();
        if (pending >= 0)
        {
            state.sending = (pending & 1) != 0;
            state.reason = static_cast<Alerts::ScheduleReason>(pending / 2);
        }
        return state;
    }

    Alpaca::ClientWatch WebServer::sharedClientWatch() const
    {
        portENTER_CRITICAL(&scheduleLock);
        const Alpaca::ClientWatch copy = clientWatchShared;
        portEXIT_CRITICAL(&scheduleLock);
        return copy;
    }

    void WebServer::saveArmedState()
    {
        // A flash write (spec 010): while the roof moves or a close waits it stays pending.
        const PlatformGuard::FlashWrite write;
        if (write.refused() != RoofIo::HoldReason::None)
            return;
        const Alerts::ScheduleState &state = alertSchedule.state();
        Preferences prefs;
        if (prefs.begin(ARMED_NVS_NAMESPACE, false))
        {
            prefs.putBool("armed", state.sending);
            prefs.putUChar("reason", static_cast<uint8_t>(state.reason));
            prefs.putUInt("since", static_cast<uint32_t>(state.sinceEpoch > 0 ? state.sinceEpoch : 0));
            prefs.end();
        }
        armedSavePending = false;
    }

    void WebServer::scheduleChanged(bool wasSending)
    {
        const Alerts::ScheduleState &state = alertSchedule.state();
        shareSchedule();
        // An NVS write stalls the roof's control task: saved once it stops.
        armedSavePending = true;
        if (!roofMoving())
            saveArmedState();
        if (state.sending == wasSending)
            return;
        Logger::info(TAG, "Alerts %s (%s)", state.sending ? "resumed" : "paused", Alerts::scheduleReasonName(state.reason));
        publishArmedState();

        const Config &cfg = getConfigCallback();
        if (state.sending && cfg.alerts.enabled)
        {
            // One quiet line so you know alerts are going out again. Spec 004
            // adds where things stand (the roof and the weather).
            Alerts::Alert on;
            on.type = Alerts::AlertType::AlertsOn;
            on.level = Alerts::AlertLevel::Quiet;
            on.title = "Alerts resumed";
            on.message = "Alerts from this device are going out again.";
            alertDispatcher->dispatch(on, cfg.alerts, cfg.deviceName, ALERT_CHANNELS_ALL, channelBlocks());
        }
    }

    void WebServer::publishArmedState()
    {
        if (mqttClient == nullptr || !mqttClient->isConnected())
            return;
        if (mqttClient->publishSubtopic("alerts/armed", alertSchedule.state().sending ? "1" : "0", true))
            mqttArmedConnection = mqttClient->connectionCount();
    }

    namespace
    {
        // ?channel= of a test send: the channel bits, false if unknown.
        bool testChannelMask(const String &channel, uint8_t &mask)
        {
            if (channel == "all")
                mask = ALERT_CHANNELS_ALL;
            else if (channel == "mqtt")
                mask = alertChannelBit(AlertChannel::Mqtt);
            else if (channel == "pushover")
                mask = alertChannelBit(AlertChannel::Pushover);
            else if (channel == "ntfy")
                mask = alertChannelBit(AlertChannel::Ntfy);
            else if (channel == "webhook")
                mask = alertChannelBit(AlertChannel::Webhook);
            else
                return false;
            return true;
        }

        uint8_t enabledChannelMask(const AlertsConfig &alerts)
        {
            return (alerts.mqttEnabled ? alertChannelBit(AlertChannel::Mqtt) : 0) |
                   (alerts.pushoverEnabled ? alertChannelBit(AlertChannel::Pushover) : 0) |
                   (alerts.ntfyEnabled ? alertChannelBit(AlertChannel::Ntfy) : 0) |
                   (alerts.webhookEnabled ? alertChannelBit(AlertChannel::Webhook) : 0);
        }

        // The channels that may send now: none with the master switch off.
        uint8_t liveChannelMask(const AlertsConfig &alerts)
        {
            return alerts.enabled ? enabledChannelMask(alerts) : 0;
        }

        String paramOr(AsyncWebServerRequest *request, const char *name, const String &fallback)
        {
            return request->hasParam(name) ? request->getParam(name)->value() : fallback;
        }

        // ?event=client_lost&level=4&sound=siren&title=..&message=..: a
        // sample of that event at the given level and wording, so unsaved
        // choices can be tried out.
        struct TestSample
        {
            const Core::SampleAlert *sample = nullptr; // nullptr: the generic test
            uint8_t level = 2;
            String sound;
            String title;
            String message;
        };

        // nullptr when the request is valid, else the error to send.
        const char *readTestSample(AsyncWebServerRequest *request, TestSample &out)
        {
            if (!request->hasParam("event"))
                return nullptr;
            out.sample = Core::sampleAlert(request->getParam("event")->value().c_str());
            if (out.sample == nullptr)
                return "Unknown event";
            out.level = request->hasParam("level") ? static_cast<uint8_t>(request->getParam("level")->value().toInt()) : 2;
            if (out.level < 1 || out.level > 4)
                return "Level must be 1-4";
            out.sound = paramOr(request, "sound", String());
            if (out.sound.length() > 32)
                return "Sound name too long";
            out.title = paramOr(request, "title", String());
            out.message = paramOr(request, "message", String());
            if (!AlertsConfig::templateFits(out.title.c_str(), out.message.c_str()))
                return "Title is up to 80 characters and message up to 240";
            return nullptr;
        }
    } // namespace

    // Alerts off means off: deliveries waiting for a channel that went off are
    // skipped, and when Pushover goes off (the master switch or the channel)
    // it is asked to stop repeating the emergencies this device sent.
    void WebServer::watchAlertSwitches(const AlertsConfig &alerts)
    {
        if (!alertDispatcher)
            return;
        const uint8_t live = liveChannelMask(alerts);
        alertDispatcher->setLiveChannels(live);
        const bool pushoverLive = (live & alertChannelBit(AlertChannel::Pushover)) != 0;
        if (pushoverWasLive && !pushoverLive)
            alertDispatcher->cancelPushoverEmergencies(pushoverCancelToken);
        pushoverWasLive = pushoverLive;
        // The token the emergencies were sent with, kept if the save cleared it.
        if (!alerts.pushoverAppToken.empty() && alerts.pushoverAppToken != pushoverCancelToken)
            pushoverCancelToken = alerts.pushoverAppToken;
    }

    void WebServer::setupAlertRoutes()
    {
        server.on("/api/alerts/test", HTTP_POST, [this](AsyncWebServerRequest *request) { handleAlertTest(request); });
        server.on("/api/alerts/clear", HTTP_POST, [this](AsyncWebServerRequest *request) { handleAlertsClear(request); });

        // Resume ("arm") and pause ("disarm") for automations (Home Assistant
        // rest_command, N.I.N.A. sequence scripts) and the web UI, which adds
        // ?source=ui so the status line can say who paused.
        server.on("/api/alerts/arm", HTTP_POST, [this](AsyncWebServerRequest *request) { handleArm(request, true); });
        server.on("/api/alerts/disarm", HTTP_POST, [this](AsyncWebServerRequest *request) { handleArm(request, false); });
        server.on("/api/alerts/armed", HTTP_GET, [this](AsyncWebServerRequest *request) { handleAlertsArmed(request); });
        server.on("/api/alerts/recent", HTTP_GET, [this](AsyncWebServerRequest *request) { handleAlertsRecent(request); });
    }

    void WebServer::handleAlertTest(AsyncWebServerRequest *request)
    {
        if (!requireAuth(request))
            return;
        uint8_t mask = 0;
        if (!testChannelMask(paramOr(request, "channel", String("all")), mask))
        {
            request->send(
                400, "application/json", createErrorJson("Unknown channel (expected mqtt, pushover, ntfy, webhook or all)").c_str());
            return;
        }
        TestSample test;
        if (const char *error = readTestSample(request, test))
        {
            request->send(400, "application/json", createErrorJson(error).c_str());
            return;
        }

        const uint8_t sendMask = mask & enabledChannelMask(getConfigCallback().alerts);
        if (sendMask == 0)
        {
            request->send(
                400, "application/json", createErrorJson("That channel isn't enabled - enable it and save settings first").c_str());
            return;
        }

        portENTER_CRITICAL(&pendingAlertTestLock);
        pendingAlertTest.mask |= sendMask;
        pendingAlertTest.sample = test.sample;
        pendingAlertTest.level = test.level;
        strlcpy(pendingAlertTest.sound, test.sound.c_str(), sizeof(pendingAlertTest.sound));
        strlcpy(pendingAlertTest.title, test.title.c_str(), sizeof(pendingAlertTest.title));
        strlcpy(pendingAlertTest.message, test.message.c_str(), sizeof(pendingAlertTest.message));
        portEXIT_CRITICAL(&pendingAlertTestLock);
        request->send(202, "application/json", "{\"success\":true,\"message\":\"Test notification queued\"}");
    }

    void WebServer::handleAlertsClear(AsyncWebServerRequest *request)
    {
        if (!requireAuth(request))
            return;
        alertDispatcher->clearRecent();
        request->send(200, "application/json", "{\"success\":true}");
    }

    void WebServer::handleArm(AsyncWebServerRequest *request, bool armed)
    {
        if (!requireAuth(request))
            return;
        const AsyncWebParameter *source = request->getParam("source");
        const bool fromUi = source != nullptr && source->value() == "ui";
        pendingArm = encodeArm(armed, fromUi ? Alerts::ScheduleReason::UserUi : Alerts::ScheduleReason::UserRest);
        request->send(202, "application/json", armed ? "{\"success\":true,\"armed\":true}" : "{\"success\":true,\"armed\":false}");
    }

    void WebServer::handleAlertsArmed(AsyncWebServerRequest *request)
    {
        StaticJsonDocument<384> doc;
        Core::writeAlertSchedule(doc.to<JsonObject>(), sharedSchedule(), getConfigCallback(), millis());
        WebReply::sendJson(request, 200, doc);
    }

    namespace
    {
        // One record's pool: the title, the message and every channel's detail are copied in.
        constexpr size_t RECENT_ALERT_DOC_BYTES = 1536;

        // One record of /api/alerts/recent.
        void writeRecentAlert(JsonObject item, const AlertRecord &record, uint32_t nowSeconds)
        {
            item["id"] = record.id;
            item["event"] = Alerts::alertTypeName(record.type);
            item["title"] = static_cast<const char *>(record.title); // referenced: the record outlives the section
            item["message"] = static_cast<const char *>(record.message);
            item["level"] = Alerts::alertLevelName(record.level);
            item["ageSeconds"] = nowSeconds - record.uptimeSeconds;
            if (record.epochSeconds != 0)
                item["timestamp"] = record.epochSeconds;
            JsonObject channels = item.createNestedObject("channels");
            for (size_t i = 0; i < ALERT_CHANNEL_COUNT; ++i)
            {
                if (record.status[i] == DeliveryStatus::NotSent)
                    continue;
                JsonObject ch = channels.createNestedObject(alertChannelName(static_cast<AlertChannel>(i)));
                ch["status"] = deliveryStatusName(record.status[i]);
                ch["detail"] = static_cast<const char *>(record.detail[i]);
            }
        }
    } // namespace

    // Spec 031: one record at a time from a small pool (it was one 8 KB pool).
    void WebServer::handleAlertsRecent(AsyncWebServerRequest *request)
    {
        DynamicJsonDocument doc(RECENT_ALERT_DOC_BYTES);
        HeapSafe::ChunkText text;
        HeapSafe::JsonStream json(text);
        json.beginObject();
        doc["enabled"] = getConfigCallback().alerts.enabled;
        doc["armed"] = sharedSchedule().sending;
        json.members(doc);
        json.beginArray("alerts");
        const uint32_t nowSeconds = millis() / 1000;
        // Spec 045: one record at a time straight from the dispatcher's ring
        // (the whole list was copied onto the heap), newest first.
        struct Visit
        {
            JsonDocument &doc;
            HeapSafe::JsonStream &json;
            uint32_t nowSeconds;
        } visit{doc, json, nowSeconds};
        alertDispatcher->visitRecent(
            [](const AlertRecord &record, void *context)
            {
                Visit &v = *static_cast<Visit *>(context);
                v.doc.clear();
                writeRecentAlert(v.doc.to<JsonObject>(), record, v.nowSeconds);
                v.json.element(v.doc);
            },
            &visit);
        json.endArray();
        json.endObject();
        WebReply::sendText(request, 200, "application/json", std::move(text));
    }

} // namespace SQM
