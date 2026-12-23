#include "Config.h"
#include "ConfigInternal.h"
#include "ConfigJson.h"
#include "ConfigPins.h"
#include "NetAddress.h"
#include "RoofMeasured.h"
#include <ArduinoJson.h>
#include <cctype>
#include <cstring>

// Settings as JSON, in: applyJson(). One function per section; a key that's
// missing leaves the setting as it was, and a value of the wrong type is
// never swapped for a default (JsonReader in ConfigInternal.h).

namespace SQM
{
    using namespace ConfigDetail;

    namespace
    {
        bool isPlaceholderSecret(const char *value)
        {
            return value == nullptr || value[0] == '\0' || std::strcmp(value, SECRET_MASK) == 0 || std::strcmp(value, "***") == 0;
        }

        // A secret: null clears it; from the UI/API the mask (or "") keeps it.
        void assignSecret(const Section &obj, const char *key, std::string &target, bool preservePlaceholders)
        {
            if (!obj.has(key))
                return;
            JsonVariant value = obj[key];
            if (value.isNull())
            {
                target.clear();
                return;
            }
            if (!obj.check<std::string>(key))
                return;
            const char *secret = value.as<const char *>();
            if (preservePlaceholders && isPlaceholderSecret(secret))
                return;
            target = secret;
        }

        bool isBlank(const std::string &value)
        {
            return value.find_first_not_of(" \t\r\n") == std::string::npos;
        }

        void trimInPlace(std::string &value)
        {
            const size_t start = value.find_first_not_of(" \t\r\n");
            if (start == std::string::npos)
            {
                value.clear();
                return;
            }
            value = value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
        }

        // Settings stored as unsigned integers. ArduinoJson turns -1 or 1.5 into the default
        // instead of failing, so reject them up front, as the web UI does (config-ranges.json).
        bool checkWholeNumbers(const JsonDocument &doc, std::string *error)
        {
            static const char *const FIELDS[][2] = {
                {"wifi", "reconnectDelayMs"},
                {"wifi", "maxReconnectDelayMs"},
                {"mqtt", "port"},
                {"mqtt", "publishIntervalMs"},
                {"ntp", "syncIntervalMs"},
                {"alerts", "cooldownSeconds"},
                {"alerts", "clientSilentSeconds"},
                {"safety", "staleSeconds"},
                {"park", "timeoutSeconds"},
                {"roof", "travelMm"},
                {"roof", "timeoutMarginSeconds"},
                {"roof", "leaveMagnetSeconds"},
                {"roof", "calibrationLimitSeconds"},
                {"roof", "rampUpMs"},
                {"roof", "rampDownMs"},
                {"roof", "topDutyPercent"},
                {"roof", "slowDutyPercent"},
                {"roof", "slowSpeedDutyPercent"},
                {"roof", "hallHighCounts"},
                {"roof", "hallLowCounts"},
                {"mqtt", "changeMinSeconds"},
                {"autoClose", "rearmMinutes"},
                {"autoClose", "parkRequestSeconds"},
                {"autoClose", "parkHoldSeconds"},
                {"autoClose", "retryMinutes"},
                {"autoClose", "closeStartSeconds"},
                {"autoClose", "closeGuardSeconds"},
                {"autoClose", "remindMinutes"},
                {"autoClose", "unsafeHoldSeconds"},
                {"autoClose", "ninaLostMinutes"},
                {"autoClose", "stopHoldMinutes"},
            };
            for (const auto &field : FIELDS)
            {
                JsonVariantConst value = doc[field[0]][field[1]];
                if (value.isNull())
                    continue;
                const bool port = std::strcmp(field[1], "port") == 0;
                if (port ? value.is<uint16_t>() : value.is<uint32_t>())
                    continue;
                return setError(error, std::string(field[0]) + "." + field[1] + " must be a whole number in range");
            }
            return true;
        }

        bool typeError(const JsonReader &reader, std::string *error)
        {
            const std::string &field = reader.field();
            switch (reader.expected())
            {
            case Expected::String:
                return setError(error, "Settings: " + field + " must be a string");
            case Expected::Boolean:
                return setError(error, "Settings: " + field + " must be true or false");
            case Expected::Number:
                return setError(error, "Settings: " + field + " must be a number");
            case Expected::WholeNumber:
                return setError(error, "Settings: " + field + " must be a whole number in range");
            case Expected::Object:
                break;
            }
            return setError(error, "Settings: " + field + " must be an object");
        }

        void applyRoot(const Section &doc, Config &cfg)
        {
            doc.take("deviceName", cfg.deviceName);
        }

        void applyWifi(const Section &wifi, WiFiConfig &w, bool keepSecrets)
        {
            wifi.take("ssid", w.ssid);
            assignSecret(wifi, "password", w.password, keepSecrets);
            wifi.take("hostname", w.hostname);
            wifi.take("mdns", w.mdns);
            wifi.take("ipv6", w.ipv6);
            wifi.take("autoReconnect", w.autoReconnect);
            wifi.take("reconnectDelayMs", w.reconnectDelayMs);
            wifi.take("maxReconnectDelayMs", w.maxReconnectDelayMs);
        }

        void applyMqtt(const Section &mqtt, MQTTConfig &m, bool keepSecrets)
        {
            mqtt.take("enabled", m.enabled);
            mqtt.take("broker", m.broker);
            mqtt.take("port", m.port);
            mqtt.take("username", m.username);
            assignSecret(mqtt, "password", m.password, keepSecrets);
            mqtt.take("topic", m.topic);
            const Section homeAssistant = mqtt.child("homeAssistant");
            homeAssistant.take("enabled", m.homeAssistant);
            homeAssistant.take("discoveryPrefix", m.discoveryPrefix);
            mqtt.take("publishIntervalMs", m.publishIntervalMs);
            mqtt.take("roofCommands", m.roofCommands);
            mqtt.take("changeMinSeconds", m.changeMinSeconds);
            const Section telemetry = mqtt.child("telemetry"); // spec 046
            telemetry.take("enabled", m.telemetry.enabled);
            telemetry.take("restVoltsSeconds", m.telemetry.restVoltsSeconds);
        }

        void applyAccess(const Section &doc, Config &cfg, bool keepSecrets)
        {
            const Section ota = doc.child("ota");
            ota.take("enabled", cfg.ota.enabled);
            assignSecret(ota, "password", cfg.ota.password, keepSecrets);

            const Section auth = doc.child("auth");
            auth.take("enabled", cfg.auth.enabled);
            auth.take("username", cfg.auth.username);
            assignSecret(auth, "password", cfg.auth.password, keepSecrets);
        }

        void applyTime(const Section &doc, Config &cfg)
        {
            const Section ntp = doc.child("ntp");
            ntp.take("enabled", cfg.ntp.enabled);
            ntp.take("server1", cfg.ntp.server1);
            ntp.take("server2", cfg.ntp.server2);
            ntp.take("timezone", cfg.ntp.timezone);
            ntp.take("syncIntervalMs", cfg.ntp.syncIntervalMs);
        }

        // Applies an "events" object ({"client_lost": {"level": 3, ...}, ...}).
        void applyEvents(const Section &events, AlertsConfig &a)
        {
            for (const auto &entry : eventSettings(a))
            {
                const Section event = events.child(entry.first);
                AlertsConfig::EventSetting &target = *entry.second;
                event.take("level", target.level);
                event.take("sound", target.sound);
                event.take("title", target.title);
                event.take("message", target.message);
            }
        }

        bool applySendMode(const Section &obj, AlertsConfig &a, std::string *error)
        {
            if (!obj.has("sendMode"))
                return true;
            const std::string mode = obj["sendMode"].is<const char *>() ? obj["sendMode"].as<const char *>() : "";
            if (mode == "any")
                a.sendMode = AlertsConfig::SendMode::Any;
            else if (mode == "whileConnected")
                a.sendMode = AlertsConfig::SendMode::WhileConnected;
            else
                return setError(error, "Alerts: when to send must be any or whileConnected");
            return true;
        }

        void applyClientSilence(const Section &obj, AlertsConfig &a)
        {
            obj.take("clientSilentSeconds", a.clientSilentSeconds);
        }

        void applyAlertChannels(const Section &alerts, AlertsConfig &a, bool keepSecrets)
        {
            const Section pushover = alerts.child("pushover");
            if (!pushover.isNull())
            {
                pushover.take("enabled", a.pushoverEnabled);
                assignSecret(pushover, "userKey", a.pushoverUserKey, keepSecrets);
                assignSecret(pushover, "appToken", a.pushoverAppToken, keepSecrets);
                // Pasted keys often carry a stray space or newline, which
                // Pushover rejects as "not a valid user".
                trimInPlace(a.pushoverUserKey);
                trimInPlace(a.pushoverAppToken);
                pushover.take("sound", a.pushoverSound);
            }

            const Section ntfy = alerts.child("ntfy");
            ntfy.take("enabled", a.ntfyEnabled);
            ntfy.take("server", a.ntfyServer);
            ntfy.take("topic", a.ntfyTopic);
            assignSecret(ntfy, "token", a.ntfyToken, keepSecrets);

            const Section webhook = alerts.child("webhook");
            webhook.take("enabled", a.webhookEnabled);
            webhook.take("url", a.webhookUrl);
            assignSecret(webhook, "authHeader", a.webhookAuthHeader, keepSecrets);
            webhook.take("insecureTls", a.webhookInsecureTls);

            alerts.child("mqtt").take("enabled", a.mqttEnabled);
        }

        bool applyAlerts(const Section &alerts, AlertsConfig &a, bool keepSecrets, std::string *error)
        {
            if (alerts.isNull())
                return true;
            alerts.take("enabled", a.enabled);
            const Section events = alerts.child("events");
            if (!events.isNull())
                applyEvents(events, a);
            if (!applySendMode(alerts, a, error))
                return false;
            applyClientSilence(alerts, a);
            alerts.take("cooldownSeconds", a.cooldownSeconds);
            applyAlertChannels(alerts, a, keepSecrets);
            return true;
        }

        bool applyRoofEnums(const Section &roof, RoofConfig &r, std::string *error)
        {
            if (roof.has("openDirection"))
            {
                const std::string value = roof["openDirection"].is<const char *>() ? roof["openDirection"].as<const char *>() : "";
                if (value == "forward")
                    r.openDirection = RoofConfig::Direction::Forward;
                else if (value == "reverse")
                    r.openDirection = RoofConfig::Direction::Reverse;
                else
                    return setError(error, "Roof: open direction must be forward or reverse");
            }
            if (roof.has("hallHighEnd"))
            {
                const std::string value = roof["hallHighEnd"].is<const char *>() ? roof["hallHighEnd"].as<const char *>() : "";
                if (value == "open")
                    r.hallHighEnd = RoofConfig::HallEnd::Open;
                else if (value == "closed")
                    r.hallHighEnd = RoofConfig::HallEnd::Closed;
                else
                    return setError(error, "Roof: Hall high end must be open or closed");
            }
            return true;
        }

        bool applyRoof(const Section &roof, RoofConfig &r, std::string *error)
        {
            if (roof.isNull())
                return true;
            roof.take("travelMm", r.travelMm);
            roof.take("speedMmPerSecond", r.speedMmPerSecond);
            roof.take("slowSpeedMmPerSecond", r.slowSpeedMmPerSecond);
            roof.take("slowSpeedDutyPercent", r.slowSpeedDutyPercent);
            roof.take("timeoutMarginSeconds", r.timeoutMarginSeconds);
            roof.take("leaveMagnetSeconds", r.leaveMagnetSeconds);
            roof.take("calibrationLimitSeconds", r.calibrationLimitSeconds);
            roof.take("measured", r.measured);
            r.measured &= Measured::ALL; // spec 026: unknown bits are dropped
            roof.take("rampUpMs", r.rampUpMs);
            roof.take("rampDownMs", r.rampDownMs);
            roof.take("topDutyPercent", r.topDutyPercent);
            roof.take("slowDutyPercent", r.slowDutyPercent);
            roof.take("hallHighCounts", r.hallHighCounts);
            roof.take("hallLowCounts", r.hallLowCounts);
            roof.take("currentSenseEnabled", r.currentSenseEnabled);
            roof.take("maxCurrentAmps", r.maxCurrentAmps);
            roof.take("currentAmpsPerVolt", r.currentAmpsPerVolt);
            roof.take("minRunningAmps", r.minRunningAmps);
            roof.take("minSupplyVolts", r.minSupplyVolts);
            roof.take("blindClose", r.blindClose); // spec 030: absent (an upgrade) keeps the default, on
            roof.take("blindSagVolts", r.blindSagVolts);
            roof.take("endPlausiblePercent", r.endPlausiblePercent); // spec 036: absent (an upgrade) keeps 80
            roof.take("endOverrunPercent", r.endOverrunPercent);
            roof.take("motionSagVolts", r.motionSagVolts);
            roof.take("motionCheckSeconds", r.motionCheckSeconds);
            return applyRoofEnums(roof, r, error);
        }

        // The imaging-app alert settings as stored under their own NVS key ("alertsClient").
        bool applyAlertsClient(const Section &client, AlertsConfig &a, std::string *error)
        {
            if (client.isNull())
                return true;
            const Section events = client.child("events");
            if (!events.isNull())
                applyEvents(events, a);
            if (!applySendMode(client, a, error))
                return false;
            applyClientSilence(client, a);
            return true;
        }

        // Spec 020: SQMeter's host and port ("" when not an http(s) URL).
        std::string sqmeterHost(const std::string &url)
        {
            Net::HttpUrl parsed;
            if (Net::parseHttpUrl(url, parsed) != Net::UrlError::None)
                return "";
            // Scheme, host and port: http and https to one host are two places.
            return std::string(parsed.https ? "https://" : "http://") + Net::hostForUrl(parsed.host) + ":" + std::to_string(parsed.port);
        }

        void applySafety(const Section &safety, SafetyConfig &s, bool keepSecrets)
        {
            const Section http = safety.child("http");
            http.take("enabled", s.httpEnabled);
            const std::string hostBefore = sqmeterHost(s.httpUrl);
            http.take("url", s.httpUrl);
            // Spec 020 FR-036: the address only; stored settings drop any path.
            s.httpUrl = Config::sqmeterAddress(s.httpUrl, !safety.reader().strict());
            http.take("username", s.httpUsername);
            assignSecret(http, "password", s.httpPassword, keepSecrets);
            // Spec 020: SQMeter's saved password is never sent to another host:
            // a new scheme, host or port clears it unless a password comes with it.
            const bool typed = http["password"].is<const char *>() && !isPlaceholderSecret(http["password"].as<const char *>());
            if (keepSecrets && sqmeterHost(s.httpUrl) != hostBefore && !typed)
                s.httpPassword.clear();
            const Section mqtt = safety.child("mqtt");
            mqtt.take("enabled", s.mqttEnabled);
            mqtt.take("topic", s.mqttTopic);
            safety.take("staleSeconds", s.staleSeconds);
            // "rainContact" (removed by spec 023) is ignored: a saved value is dropped.
        }

        // A mode that isn't one of the three names is refused, never read as a
        // default (a typo must not turn the daylight close on or off).
        bool applyDaylight(const Section &root, Config &cfg, std::string *error)
        {
            const Section daylight = root.child("daylight");
            daylight.take("sunAltitudeDeg", cfg.daylight.sunAltitudeDeg);
            daylight.take("bandDeg", cfg.daylight.bandDeg);
            if (!applyLocation(root.child("location"), cfg.location, error))
                return false;
            if (!daylight.has("mode"))
                return true;
            const std::string mode = daylight["mode"].is<const char *>() ? daylight["mode"].as<const char *>() : "";
            for (DaylightConfig::Mode choice : {DaylightConfig::Mode::Off, DaylightConfig::Mode::Alert, DaylightConfig::Mode::Close})
            {
                if (mode == daylightModeName(choice))
                {
                    cfg.daylight.mode = choice;
                    return true;
                }
            }
            return setError(error, "Daylight: mode must be off, alert or close");
        }

        // Spec 015. From the UI/API an unknown state or a step out of range is
        // refused; a stored one keeps the current value (the setup state moves
        // nothing, so it never stops the settings loading).
        bool applySetup(const Section &setup, SetupConfig &s, std::string *error)
        {
            const bool strict = setup.reader().strict();
            uint32_t step = s.step;
            setup.take("step", step);
            if (step < SetupConfig::STEP_COUNT)
                s.step = static_cast<uint8_t>(step);
            else if (strict)
                return setError(error, "Setup: step must be between 0 and 11");
            if (!setup.has("state"))
                return true;
            const std::string state = setup["state"].is<const char *>() ? setup["state"].as<const char *>() : "";
            for (SetupConfig::State choice : {SetupConfig::State::New, SetupConfig::State::Offered, SetupConfig::State::Done})
            {
                if (state == setupStateName(choice))
                {
                    s.state = choice;
                    return true;
                }
            }
            return strict ? setError(error, "Setup: state must be new, offered or done") : true;
        }

        // Spec 014: the automatic close's policy (its named choices: ConfigJsonGroups.cpp).
        bool applyAutoClose(const Section &root, Config &cfg, std::string *error)
        {
            const Section a = root.child("autoClose");
            AutoCloseConfig &c = cfg.autoClose;
            a.take("rearmMinutes", c.rearmMinutes);
            a.take("parkRequestSeconds", c.parkRequestSeconds);
            a.take("parkHoldSeconds", c.parkHoldSeconds);
            a.take("retryMinutes", c.retryMinutes);
            a.take("closeStartSeconds", c.closeStartSeconds);
            a.take("closeGuardSeconds", c.closeGuardSeconds);
            a.take("remindMinutes", c.remindMinutes);
            a.take("unsafeHoldSeconds", c.unsafeHoldSeconds);
            a.take("ninaLostClose", c.ninaLostClose); // spec 030
            a.take("ninaLostMinutes", c.ninaLostMinutes);
            a.take("remoteStop", c.remoteStop);
            a.take("stopHoldMinutes", c.stopHoldMinutes); // spec 044
            root.child("ui").take("confirmOpenClose", cfg.ui.confirmOpenClose);
            root.child("ui").take("statusLedPercent", cfg.ui.statusLedPercent); // spec 054
            return applyAutoCloseChoices(a, c, error);                          // notStarted, personStopLapse (spec 044)
        }

        bool isPushoverKey(const std::string &key)
        {
            if (key.size() != 30)
                return false;
            for (char c : key)
                if (!std::isalnum(static_cast<unsigned char>(c)))
                    return false;
            return true;
        }

        // Rules only enforced for changes coming from the UI/API, so a value
        // stored by older firmware never stops the config from loading: host
        // and URL forms (IPv6 literals, SQMeter spec 015) and Pushover key format.
        bool validateIncoming(const Config &cfg, std::string *error)
        {
            if (!validateAddresses(cfg, error) || !validateSqmeterAddress(cfg.safety, error))
                return false;
            // Spec 022: a bypass never sits beside the source it stands in for (a
            // save turning the park bypass on has cleared the address: applyJson).
            if (cfg.testBox.park && !cfg.park.ninaUrl.empty())
                return setError(error, "Test box: \"No telescope under this roof\" is on; turn it off before setting a N.I.N.A. address");
            if (!validateParkSource(cfg, error))
                return false;
            if (cfg.testBox.weather && (cfg.safety.httpEnabled || cfg.safety.mqttEnabled))
                return setError(
                    error,
                    "Test box: the weather bypass is for a box with no weather source; turn SQMeter HTTP and MQTT off first (or turn the "
                    "bypass off)");
            if (!cfg.alerts.pushoverEnabled)
                return true;
            if (!isPushoverKey(cfg.alerts.pushoverUserKey))
                return setError(error, "Pushover user key must be 30 letters and digits");
            if (!isPushoverKey(cfg.alerts.pushoverAppToken))
                return setError(error, "Pushover app token must be 30 letters and digits");
            return true;
        }
        // Every section, in order. False (with the reason) on a value that
        // can never be stored.
        bool applySections(const Section &root, Config &cfg, bool keep, std::string *error, const CopiedSecrets *copied)
        {
            applyRoot(root, cfg);
            applyWifi(root.child("wifi"), cfg.wifi, keep);
            if (!applyPins(root, cfg.pins, error) || !applyNetwork(root.child("network"), cfg.network, error) ||
                !applyAnalog(root, cfg.analog, error))
                return false;
            applyMqtt(root.child("mqtt"), cfg.mqtt, keep);
            applyAccess(root, cfg, keep);
            applyTime(root, cfg);
            root.child("alpaca").take("enabled", cfg.alpaca.enabled);
            const Section diag = root.child("diag");
            diag.take("enabled", cfg.diag.enabled);
            diag.take("keepSummaries", cfg.diag.keepSummaries);
            diag.take("mqtt", cfg.diag.mqtt);
            applySafety(root.child("safety"), cfg.safety, keep);
            if (!applyPark(root.child("park"), cfg.park, error) || !applyDaylight(root, cfg, error) ||
                !applySetup(root.child("setup"), cfg.setup, error) || !applyAutoClose(root, cfg, error))
                return false;
            if (!applyRoof(root.child("roof"), cfg.roof, error) || !applyAlerts(root.child("alerts"), cfg.alerts, keep, error) ||
                !applyAlertsClient(root.child("alertsClient"), cfg.alerts, error))
                return false;
            applyTestBox(root.child("testBox"), cfg.testBox);
            applySync(root.child("sqmeterSync"), cfg.sqmeterSync);
            if (!root.reader().strict() && !root.has("sqmeterSync"))
                migrateSync(cfg);
            // Spec 024: before the checks, so a swapped-in secret is checked too.
            return !keep || fillCopiedSecrets(cfg, copied, error);
        }
    } // namespace

    namespace
    {
        // Owner decision 2026-11-24: a save (UI/API, `incoming`) that turns "No
        // telescope under this roof" on clears the N.I.N.A. address in the same
        // save, so a bench box can never ask a real mount to park. Turning it off
        // later doesn't bring the address back.
        void dropNinaForParkBypass(bool incoming, bool parkBypassBefore, Config &cfg)
        {
            if (incoming && cfg.testBox.park && !parkBypassBefore)
                cfg.park.ninaUrl.clear();
        }

        // Spec 026: a save from the UI/API sets a followed SQMeter group here when it changes the
        // group's values, and clears the measured bit of each roof value it types over.
        void afterChange(const Section &root, const SyncedValues &synced, const RoofConfig &roofBefore, Config &cfg)
        {
            if (!root.reader().strict())
                return; // stored settings
            unfollowEdited(root.child("sqmeterSync"), synced, cfg);
            if (!root.child("roof").has("measured"))
                cfg.roof.measured &= static_cast<uint8_t>(~typedOver(roofBefore, cfg.roof));
        }
    } // namespace

    bool Config::applyJson(
        const std::string &json, Config &cfg, bool preserveSecretPlaceholders, std::string *errorOut, const CopiedSecrets *copied)
    {
        // Parsing copies every string, and custom alert texts can make the JSON
        // much bigger than the defaults.
        DynamicJsonDocument doc(ConfigJson::parseCapacity(json.size())); // spec 046: +512 for mqtt.telemetry
        const DeserializationError error = deserializeJson(doc, json);
        if (error)
            return setError(errorOut, std::string("Settings JSON couldn't be read: ") + error.c_str());
        if (!checkWholeNumbers(doc, errorOut))
            return false;

        const bool keep = preserveSecretPlaceholders;
        // Changes from the UI/API are strict about types; stored settings
        // keep going (see JsonReader).
        JsonReader reader(preserveSecretPlaceholders);
        if (reader.strict() && !doc.is<JsonObject>())
            return setError(errorOut, "Settings must be a JSON object");
        const Section root(reader, doc.as<JsonVariant>(), "");
        const std::string previousSsid = cfg.wifi.ssid;
        const SyncedValues synced = syncedValues(cfg);
        const RoofConfig roofBefore = cfg.roof;
        const bool parkBypassBefore = cfg.testBox.park;
        if (!applySections(root, cfg, keep, errorOut, copied))
            return false;
        dropNinaForParkBypass(keep, parkBypassBefore, cfg);
        afterChange(root, synced, roofBefore, cfg); // spec 026
        if (reader.failed())
            return typeError(reader, errorOut);
        // Saving settings never takes the device off its network: changing
        // networks is WiFi setup's job (POST /api/wifi/connect).
        if (reader.strict() && isBlank(cfg.wifi.ssid) && !isBlank(previousSsid))
            return setError(errorOut, "WiFi network can't be blank; use WiFi setup to change networks");

        // Stored settings (not strict): a critical alert setting that is too
        // low or silent is raised, never a reason to drop the alerts (spec 007).
        if (!reader.strict())
            cfg.alerts.raiseCriticalToMinimum();
        if (!(reader.strict() ? cfg.validate(errorOut) : cfg.validateLoaded(errorOut)))
            return false;
        return !preserveSecretPlaceholders || validateIncoming(cfg, errorOut);
    }

    bool Config::placeholderSecret(const std::string &value)
    {
        return isPlaceholderSecret(value.c_str());
    }

    bool Config::validateChange(std::string *error) const
    {
        return validate(error) && validateIncoming(*this, error);
    }

    std::optional<std::string> Config::mqttTestPassword(const MQTTConfig &saved, const MqttTestTarget &target)
    {
        if (!isPlaceholderSecret(target.password.c_str()) || saved.password.empty())
            return target.password;
        if (target.broker == saved.broker && target.port == saved.port && target.username == saved.username)
            return saved.password;
        if (target.password.empty())
            return target.password; // testing another broker without a password
        return std::nullopt;
    }
} // namespace SQM
