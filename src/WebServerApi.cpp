#include "ConfigJson.h"
#include "DualStackClient.h"
#include "Logger.h"
#include "NetAddress.h"
#include "NetState.h"
#include "BuildTarget.h"
#include "PinSetup.h"
#include "PlatformGuard.h"
#include "SaveTask.h"
#include "WebServer.h"
#include "WebServerShared.h"
#include <ArduinoJson.h>
#include <AsyncJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <cstring>
#include <memory>

// The REST API: settings, status, restart, WiFi and the MQTT test.

namespace SQM
{
    using namespace WebShared;

    namespace
    {
        // Spec 029 research R13: GET /api/config under load aborted the device
        // (a std::string growing to ~16 KB and a ~10 KB String copy per request,
        // several requests at once, no C++ exceptions, so a failed allocation is
        // abort()). Here every large allocation is checked: the JSON pool, then
        // one buffer, shrunk to the text's size and held by the response until
        // it is sent. Null when either can't be had.
        // Spec 045: a save's largest single allocation is the parse of what was
        // sent (ConfigJson::parseCapacity: its size + 7 KB, spec 046) or the settings
        // document (ConfigJson::CAPACITY, 10 KB), and before them the save task's 10 KB stack; the strings
        // are sized once (they doubled to 16 KB). Was a fixed 20 KB block,
        // which the heap reported as 20,468 B (TLSF's class boundary) after an
        // hour of requests: every save refused.
        constexpr size_t SAVE_BLOCK_MARGIN_BYTES = 2048;
        constexpr size_t SAVE_MIN_FREE_BYTES = 48 * 1024;

        size_t saveBlockBytes(size_t bodyBytes)
        {
            return std::max(ConfigJson::CAPACITY, ConfigJson::parseCapacity(bodyBytes)) + SAVE_BLOCK_MARGIN_BYTES;
        }

        // Before the save task starts: its stack (10 KB) or the largest
        // document, whichever is bigger, must fit in the largest block.
        // Once it has started (its stack taken), the document is checked again.
        size_t saveStartBytes(size_t bodyBytes)
        {
            return std::max<size_t>(saveBlockBytes(bodyBytes), SaveTask::STACK_BYTES + SAVE_BLOCK_MARGIN_BYTES);
        }

        bool saveBlockFits(size_t bodyBytes)
        {
            return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= saveBlockBytes(bodyBytes);
        }

        bool saveStartFits(size_t bodyBytes)
        {
            return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= saveStartBytes(bodyBytes) &&
                   ESP.getFreeHeap() >= SAVE_MIN_FREE_BYTES;
        }

        constexpr const char *SAVE_SHORT_BODY = "{\"error\":\"The device is short of memory: nothing was saved, try again\"}";

        std::shared_ptr<char> settingsJson(const Config &cfg, size_t &length)
        {
            DynamicJsonDocument doc(ConfigJson::CAPACITY);
            if (doc.capacity() == 0)
                return nullptr;
            ConfigJson::write(cfg, doc, true);
            if (doc.overflowed())
            {
                Logger::error("Web", "Settings JSON doesn't fit its pool");
                return nullptr;
            }
            // The text is shorter than its pool (test_config_json_body checks the
            // longest settings); written into a pool-sized buffer, then shrunk.
            char *raw = static_cast<char *>(malloc(ConfigJson::CAPACITY));
            if (raw == nullptr)
                return nullptr;
            length = serializeJson(doc, raw, ConfigJson::CAPACITY);
            if (length + 1 >= ConfigJson::CAPACITY)
            {
                free(raw);
                Logger::error("Web", "Settings JSON doesn't fit its buffer");
                return nullptr;
            }
            char *exact = static_cast<char *>(realloc(raw, length + 1));
            return std::shared_ptr<char>(exact != nullptr ? exact : raw, free);
        }
    } // namespace

    void WebServer::setupAPIRoutes()
    {
        setupBackupRoutes();
        setupRoofRoutes();
        setupCrashRoutes(); // spec 029: before /api/diag's prefix
        setupDiagRoutes();
        setupSiteRoutes();
        setupPinRoutes();
        server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) { handleGetStatus(request); });
        // What's actually in effect (SQMeter spec 020).
        server.on("/api/settings/effective", HTTP_GET, [this](AsyncWebServerRequest *request) { handleSettingsEffective(request); });
        setupSettingsRoutes();
        setupNetworkRoutes();
    }

    void WebServer::setupSettingsRoutes()
    {
        server.on("/api/config", HTTP_GET, [this](AsyncWebServerRequest *request) { handleGetConfig(request); });
        AsyncCallbackJsonWebHandler *configHandler = new AsyncCallbackJsonWebHandler(
            "/api/config",
            [this](AsyncWebServerRequest *request, JsonVariant &json) { handleSetConfig(request, json); },
            CONFIG_JSON_BUFFER_SIZE);
        configHandler->setMethod(HTTP_POST | HTTP_PUT);
        server.addHandler(configHandler);

        server.on("/api/restart", HTTP_POST, [this](AsyncWebServerRequest *request) { handleRestart(request); });
    }

    void WebServer::setupNetworkRoutes()
    {
        server.on("/api/wifi/scan", HTTP_GET, [this](AsyncWebServerRequest *request) { handleWiFiScan(request); });

        server.addHandler(new AsyncCallbackJsonWebHandler(
            "/api/mqtt/test", [this](AsyncWebServerRequest *request, JsonVariant &json) { handleMQTTTest(request, json); }));
        server.addHandler(new AsyncCallbackJsonWebHandler(
            "/api/wifi/connect", [this](AsyncWebServerRequest *request, JsonVariant &json) { handleWiFiConnect(request, json); }));
    }

    void WebServer::handleSettingsEffective(AsyncWebServerRequest *request)
    {
        const Deps::Facts facts = settingsFacts();
        const std::vector<Deps::Entry> entries = Deps::evaluate(getConfigCallback(), facts);
        DynamicJsonDocument doc(Deps::reportCapacity(entries));
        Deps::writeReport(doc.to<JsonObject>(), entries, facts);
        WebReply::sendJson(request, 200, doc);
    }

    namespace
    {
        // Spec 022: the test box's deadline is the device's (ConfigSave::stampTestBox).
        bool stampTestBox(const Config &live, Config &merged, const std::string &body, std::string &reason)
        {
            const int64_t epoch = static_cast<int64_t>(time(nullptr));
            TestBoxConfig &box = merged.testBox;
            if (!ConfigSave::stampTestBox(
                    live.testBox,
                    box,
                    ConfigSave::sendsTestBoxHours(body),
                    ConfigSave::Clock{epoch >= Core::CLOCK_VALID_EPOCH, static_cast<uint32_t>(epoch)},
                    &reason))
                return false;
            if (box.any() && box.until != live.testBox.until)
                Logger::warn(
                    "WebServer",
                    "Test box bypasses saved: park %d, weather %d, daylight %d, until %s",
                    box.park,
                    box.weather,
                    box.daylight,
                    TestBox::formatUtc(box.until).c_str());
            return true;
        }
    } // namespace

    void WebServer::handleSetConfig(AsyncWebServerRequest *request, JsonVariant &json)
    {
        if (!requireAuth(request))
            return;
        // Spec 029 research R13: a save builds several settings-sized strings
        // and documents; without C++ exceptions a failed allocation aborts the
        // device. Refused while memory is short instead (nothing is saved).
        const size_t bodyBytes = measureJson(json);
        if (!saveStartFits(bodyBytes))
        {
            request->send(503, "application/json", SAVE_SHORT_BODY);
            return;
        }

        std::string body;
        body.reserve(bodyBytes); // spec 045: sized once, not doubled
        serializeJson(json, body);
        // Spec 021: checked and merged onto the live settings under the save
        // lock, so no other save lands in between; a page's stale fields refused.
        std::string reason;
        std::string held;
        ConfigSave::Check stale;
        bool memoryShort = false;
        // Spec 024: SQMeter's secrets from the last copy, for a "(from SQMeter)" field.
        const std::unique_ptr<CopiedSecrets> copiedNow = heldCopied();
        const bool saved = editAsFlashWrite(
            request,
            [&](const Config &live, Config &next)
            {
                // Spec 045: with the save task's stack taken, the documents
                // must still fit (they would fail as "invalid" otherwise).
                memoryShort = !saveBlockFits(body.size());
                if (memoryShort)
                    return false;
                stale = ConfigSave::checkSave(body, configRevision.load(), [&live]() { return live.toJson(true); });
                if (stale.stale)
                    return false;
                // Merged straight into `next` (already a copy of the live
                // settings, on the heap): a second ~2 KB Config here and
                // Config::fromJson's two more overflowed the async_tcp stack (spec 022).
                if (!Config::applyJson(body, next, true, &reason, copiedNow.get()))
                {
                    reason = reason.empty() ? "Invalid configuration" : reason;
                    return false;
                }
                // Spec 023: pins apply at the next start, checked against this chip
                // too; a change waits while the roof is busy (FR-007, FR-008).
                held = pinChangeHeld(live, next);
                // A board that has shown its LAN8720 keeps a WT32-ETH01 map (only when the pins change).
                const bool requireWt32 = next.pins != live.pins && PinSetup::wt32Evidence();
                if (!held.empty() || !next.validatePins(PinSetup::psram(), &reason, requireWt32, BuildTarget::CHIP))
                    return false;
                return stampTestBox(live, next, body, reason);
            });
        // Fix 041: the save runs on its own task (SaveTask); log the headroom both left.
        Logger::info(
            TAG,
            "Config save: stack low-water %u B on the save task, %u B on async_tcp",
            static_cast<unsigned>(SaveTask::lastStackLeft()),
            static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        if (memoryShort)
            request->send(503, "application/json", SAVE_SHORT_BODY);
        else if (!held.empty())
            request->send(409, "application/json", createErrorJson(held.c_str()).c_str());
        else if (saved || !reason.empty() || stale.stale)
            answerConfigSave(request, saved, reason, stale);
    }

    void WebServer::answerConfigSave(AsyncWebServerRequest *request, bool saved, const std::string &reason, const ConfigSave::Check &stale)
    {
        // An action's answer (contracts/action-result): `success` only when saved.
        DynamicJsonDocument doc(512 + 64 * stale.conflicts.size());
        if (saved)
            doc["success"] = true;
        doc["revision"] = configRevision.load();
        int code = 200;
        if (stale.stale)
        {
            code = 409;
            const std::string text = ConfigSave::conflictText(stale);
            Logger::warn(TAG, "Config save refused: %s", text.c_str());
            doc["error"] = text;
            JsonArray names = doc.createNestedArray("conflicts");
            for (const std::string &name : stale.conflicts)
                names.add(name);
        }
        else if (!saved)
        {
            code = 400;
            Logger::warn(TAG, "Config rejected: %s", reason.c_str());
            doc["error"] = reason;
        }
        WebReply::sendJson(request, code, doc);
    }

    void WebServer::handleWiFiConnect(AsyncWebServerRequest *request, JsonVariant &json)
    {
        // It drops the current network for up to 10 s: never while the roof
        // moves, a close waits or the close sequence needs N.I.N.A. (spec 010).
        if (!requireAuth(request) || refuseIfHeld(request, RoofIo::PlatformAction::WifiChange) || refuseIfWifiOff(request))
            return;

        JsonObject jsonObj = json.as<JsonObject>();
        if (!jsonObj.containsKey("ssid") || !jsonObj.containsKey("password"))
        {
            request->send(400, "application/json", "{\"error\":\"Missing SSID or password\"}");
            return;
        }

        // One attempt at a time: the loop reads the pending network meanwhile.
        if (wifiConnectActive.load())
        {
            request->send(409, "application/json", createErrorJson("A WiFi network is already being tried").c_str());
            return;
        }
        const char *ssid = jsonObj["ssid"];
        const char *password = jsonObj["password"];
        Logger::info(TAG, "Starting nonblocking connection to SSID: '%s'", ssid);

        // Registered under the roof's lock: a close decided from here on waits
        // until the device has joined, for at most RoofIo::NETWORK_HOLD_MAX_MS.
        const RoofIo::HoldReason held = PlatformGuard::claim(
            RoofIo::PlatformAction::WifiChange,
            [this]()
            {
                wifiChangeAtMs = millis();
                wifiChanging = true;
            });
        if (held != RoofIo::HoldReason::None)
        {
            request->send(409, "application/json", createErrorJson(RoofIo::holdText(held)).c_str());
            return;
        }
        pendingWifiSSID = ssid;
        pendingWifiPassword = password;
        wifiConnectConfigSaved = false;
        wifiConnectStartedAt = millis();
        WiFi.disconnect(false);
        WiFi.begin(pendingWifiSSID.c_str(), pendingWifiPassword.c_str());
        // Last: the loop only looks once the old network is dropped and the
        // pending one is set.
        wifiConnectActive = true;

        StaticJsonDocument<256> doc;
        doc["success"] = true;
        doc["pending"] = true;
        doc["message"] = "Connection started";
        WebReply::sendJson(request, 202, doc);
    }

    void WebServer::handleGetStatus(AsyncWebServerRequest *request)
    {
        HeapSafe::ChunkText text;
        writeStatus(text);
        WebReply::sendText(request, 200, "application/json", std::move(text));
    }

    void WebServer::handleGetConfig(AsyncWebServerRequest *request)
    {
        // Spec 021: the revision first, so a save in between only makes the
        // page's copy look older, never newer.
        const uint32_t revision = configRevision.load();
        size_t length = 0;
        const std::shared_ptr<char> body = settingsJson(getConfigCallback(), length);
        if (!body)
        {
            // Spec 029 R13: short of memory (several pages reading at once): say
            // so instead of letting a failed allocation abort the device.
            request->send(503, "application/json", "{\"error\":\"The device is short of memory: try again\"}");
            return;
        }
        AsyncWebServerResponse *response = request->beginResponse(
            "application/json",
            length,
            [body, length](uint8_t *buffer, size_t maxLen, size_t index) -> size_t
            {
                const size_t n = index < length ? std::min(maxLen, length - index) : 0;
                memcpy(buffer, body.get() + index, n);
                return n;
            });
        response->addHeader("X-Config-Revision", String(revision));
        request->send(response);
    }

    void WebServer::handleRestart(AsyncWebServerRequest *request)
    {
        if (!requireAuth(request) || refuseIfHeld(request, RoofIo::PlatformAction::Restart))
            return;
        request->send(200, "application/json", "{\"success\":true,\"message\":\"Restarting...\"}");
        scheduleRestart(500);
    }

    // Spec 023: in Ethernet only the radio stays off until the mode changes (and a restart).
    bool WebServer::refuseIfWifiOff(AsyncWebServerRequest *request)
    {
        if (!NetState::ethernetOnly())
            return false;
        request->send(409, "application/json", createErrorJson("WiFi is off: the network mode is Ethernet only").c_str());
        return true;
    }

    void WebServer::handleWiFiScan(AsyncWebServerRequest *request)
    {
        // Starting a radio scan is an action, like joining a network
        // (/api/wifi/connect): both need the password when protection is on.
        // A scan takes the radio off channel for about 2 s: a lost N.I.N.A.
        // poll during a close stops it with a fault (spec 010).
        if (!requireAuth(request) || refuseIfHeld(request, RoofIo::PlatformAction::WifiScan) || refuseIfWifiOff(request))
            return;

        int n = WiFi.scanComplete();

        if (n == WIFI_SCAN_RUNNING)
        {
            request->send(202, "application/json", "{\"success\":true,\"scanning\":true,\"networks\":[]}");
            return;
        }

        if (n < 0)
        {
            WiFi.scanDelete();
            // Registered under the roof's lock; while it runs a close waits.
            const RoofIo::HoldReason held = PlatformGuard::claim(
                RoofIo::PlatformAction::WifiScan,
                [this]()
                {
                    wifiScanAtMs = millis();
                    wifiScanStarting = true;
                });
            if (held != RoofIo::HoldReason::None)
            {
                request->send(409, "application/json", createErrorJson(RoofIo::holdText(held)).c_str());
                return;
            }
            const bool scanning = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
            wifiScanStarting = false;
            if (scanning)
            {
                request->send(202, "application/json", "{\"success\":true,\"scanning\":true,\"networks\":[]}");
            }
            else
            {
                request->send(500, "application/json", createErrorJson("Failed to start WiFi scan").c_str());
            }
            return;
        }

        StaticJsonDocument<2048> doc;
        doc["success"] = true;
        doc["scanning"] = false;
        JsonArray networks = doc.createNestedArray("networks");

        for (int i = 0; i < n; i++)
        {
            JsonObject net = networks.createNestedObject();
            net["ssid"] = WiFi.SSID(i);
            net["rssi"] = WiFi.RSSI(i);
            net["encryption"] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) ? "open" : "secured";
        }

        WebReply::sendJson(request, 200, doc);
        WiFi.scanDelete();
    }

    void WebServer::pollWiFiConnect()
    {
        // The hold on a close is over: drop the flag, so a millis() wrap can't revive it.
        if (wifiChanging.load() && !RoofIo::networkHoldsClose(true, millis() - wifiChangeAtMs.load()))
            wifiChanging = false;
        if (!wifiConnectActive)
        {
            return;
        }

        const wl_status_t status = WiFi.status();
        // Joined the network being tried (not the old one still reported).
        if (status == WL_CONNECTED && pendingWifiSSID == WiFi.SSID().c_str())
        {
            // Joined: the network is back, a waiting close may go (it must
            // not wait for the save below, which waits for it).
            wifiChanging = false;
            if (!wifiConnectConfigSaved)
            {
                // The save writes the flash: never while the roof moves or a
                // close waits (try again next pass; spec 010).
                const PlatformGuard::FlashWrite write;
                if (write.refused() != RoofIo::HoldReason::None)
                    return;
                // Spec 021: onto the live settings under the save lock, so a
                // settings save meanwhile is neither undone nor undoes this.
                wifiConnectConfigSaved = updateConfigCallback(
                    [this](const Config &, Config &next)
                    {
                        next.wifi.ssid = pendingWifiSSID;
                        next.wifi.password = pendingWifiPassword;
                        return true;
                    });
                if (!wifiConnectConfigSaved)
                {
                    Logger::error(TAG, "Connected to WiFi but failed to save config");
                }
            }

            Logger::info(TAG, "WiFi connected. IP: %s", WiFi.localIP().toString().c_str());
            // Restart onto the new network once the setup screen has had time
            // to show the new address.
            if (wifiConnectConfigSaved)
                scheduleRestart(15000);
            // The strings first: the web task may start a new attempt as soon
            // as the flag is clear.
            pendingWifiSSID.clear();
            pendingWifiPassword.clear();
            wifiConnectActive = false;
            return;
        }

        if (millis() - wifiConnectStartedAt >= WIFI_CONNECT_TIMEOUT_MS)
        {
            Logger::error(TAG, "WiFi connection timed out. Status: %d", status);
            WiFi.disconnect(false);
            // wifiChanging stays: the saved network is rejoined later; the
            // hold on a close ends at RoofIo::NETWORK_HOLD_MAX_MS anyway.
            pendingWifiSSID.clear();
            pendingWifiPassword.clear();
            wifiConnectActive = false;
        }
    }

    namespace
    {
        // PubSubClient's state() after a failed connect.
        const char *mqttStateText(int state)
        {
            switch (state)
            {
            case -4:
                return "Connection timeout";
            case -3:
                return "Connection lost";
            case -2:
                return "Connect failed";
            case -1:
                return "Disconnected";
            case 1:
                return "Bad protocol";
            case 2:
                return "Bad client ID";
            case 3:
                return "Unavailable";
            case 4:
                return "Bad credentials - check username/password";
            case 5:
                return "Unauthorized";
            default:
                return "Unknown error";
            }
        }
    } // namespace

    void WebServer::handleMQTTTest(AsyncWebServerRequest *request, JsonVariant &json)
    {
        if (!requireAuth(request))
            return;

        JsonObject jsonObj = json.as<JsonObject>();

        if (!jsonObj.containsKey("broker") || !jsonObj.containsKey("port"))
        {
            request->send(400, "application/json", "{\"error\":\"Missing broker or port\"}");
            return;
        }

        const char *broker = jsonObj["broker"];
        uint16_t port = jsonObj["port"];
        const char *username = jsonObj["username"] | "";
        const char *clientId = jsonObj["clientId"] | "RoofRoof-Test";
        // The form shows a saved password as the mask: test with the saved one, but only for the
        // saved broker, port and user.
        const auto passwordToTry =
            Config::mqttTestPassword(getConfigCallback().mqtt, {broker != nullptr ? broker : "", port, username, jsonObj["password"] | ""});
        if (!passwordToTry)
        {
            request->send(
                400, "application/json", createErrorJson("Type the MQTT password to test a broker other than the saved one").c_str());
            return;
        }
        const char *password = passwordToTry->c_str();

        // "[fd00::10]:1883" and bare IPv6 work as in the saved settings (SQMeter spec 015).
        Net::Host host;
        const Net::HostError hostError = Net::parseHost(broker, host);
        if (hostError != Net::HostError::None)
        {
            StaticJsonDocument<192> reply;
            reply["success"] = false;
            reply["error"] = std::string("MQTT broker: ") + Net::hostErrorText(hostError);
            WebReply::sendJson(request, 400, reply);
            return;
        }
        if (host.port != 0)
            port = host.port;
        Logger::info(TAG, "Testing MQTT connection to %s port %d", host.name.c_str(), port);

        DualStackClient testWifiClient;
        PubSubClient testMqtt(host.name.c_str(), port, testWifiClient);

        // Try to connect with or without auth
        const bool connected = strlen(username) > 0 ? testMqtt.connect(clientId, username, password) : testMqtt.connect(clientId);

        StaticJsonDocument<256> response;

        if (connected)
        {
            Logger::info(TAG, "MQTT test connection successful");
            response["success"] = true;
            response["message"] = "Connection successful";
            testMqtt.disconnect();
        }
        else
        {
            int state = testMqtt.state();
            Logger::error(TAG, "MQTT test connection failed with state: %d", state);

            response["error"] = mqttStateText(state);
            response["state"] = state;
        }

        WebReply::sendJson(request, connected ? 200 : 502, response);
    }

} // namespace SQM
