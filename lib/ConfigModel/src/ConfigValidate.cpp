#include "Config.h"
#include "ConfigPins.h"
#include "ConfigInternal.h"
#include "PinRules.h"
#include "NetAddress.h"
#include <cctype>
#include <cmath>
#include <initializer_list>

// Config::validate(): every rule the device enforces, one function per
// settings area, checked in a fixed order so the first problem found is the
// one reported. The web UI applies the same rules
// (web/src/validation/configSchema.ts, test/fixtures/config-ranges.json).

namespace SQM
{
    using namespace ConfigDetail;

    namespace
    {
        // Thresholds saved by firmware from before the Hall's low rail rose to
        // 400 counts still load (so an update keeps the rest of the settings);
        // the roof refuses to move on them (validSettings) and a save needs
        // RoofConfig::MIN_HALL_COUNTS.
        constexpr uint32_t LOADED_MIN_HALL_COUNTS = 100;

        // Letters, digits, _ and -, with / between levels (same rule as the web UI).
        bool validTopic(const std::string &topic)
        {
            if (topic.empty() || topic.front() == '/' || topic.back() == '/' || topic.find("//") != std::string::npos)
                return false;
            for (char c : topic)
                if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '/'))
                    return false;
            return true;
        }

        // Characters, not bytes: the web UI counts what people type, and one
        // Japanese or Arabic character is two or three bytes in UTF-8.
        size_t utf8Length(const std::string &text)
        {
            size_t count = 0;
            for (char c : text)
                if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) // not a continuation byte
                    ++count;
            return count;
        }

        // A DNS label, so it works as <hostname>.local (same rule as the web UI).
        bool validHostname(const std::string &name)
        {
            if (name.empty() || name.size() > 32 || name.front() == '-' || name.back() == '-')
                return false;
            for (char c : name)
                if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-'))
                    return false;
            return true;
        }

        bool isHttpUrl(const std::string &url)
        {
            return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0;
        }

        bool validateIdentity(const Config &c, std::string *error)
        {
            if (c.deviceName.empty())
                return setError(error, "Device name is required");
            return true;
        }

        bool validReconnectDelays(const WiFiConfig &w)
        {
            constexpr uint32_t DAY_MS = 86400000;
            return w.reconnectDelayMs > 0 && w.maxReconnectDelayMs > 0 && w.reconnectDelayMs <= DAY_MS && w.maxReconnectDelayMs <= DAY_MS &&
                   w.reconnectDelayMs <= w.maxReconnectDelayMs;
        }

        // How often MQTT publishes: the interval, the change gap (spec 014), telemetry (spec 046).
        bool validateMqttTiming(const MQTTConfig &m, std::string *error)
        {
            if (m.publishIntervalMs < 1000 || m.publishIntervalMs > 86400000)
                return setError(error, "MQTT publish interval is invalid");
            if (m.changeMinSeconds < MQTTConfig::MIN_CHANGE_MIN_SECONDS || m.changeMinSeconds > MQTTConfig::MAX_CHANGE_MIN_SECONDS)
                return setError(error, "MQTT: change gap must be between 1 and 60 seconds");
            if (m.telemetry.restVoltsSeconds > MQTTConfig::Telemetry::MAX_REST_VOLTS_SECONDS)
                return setError(error, "MQTT: telemetry supply interval must be between 0 and 3600 seconds");
            return true;
        }

        bool validateWifiAndMqtt(const Config &c, std::string *error)
        {
            const WiFiConfig &w = c.wifi;
            if (!validReconnectDelays(w))
                return setError(error, "WiFi reconnect delays are invalid");
            if (c.mqtt.port == 0)
                return setError(error, "MQTT port is invalid");
            if (c.mqtt.enabled && (c.mqtt.broker.empty() || c.mqtt.topic.empty()))
                return setError(error, "MQTT broker and topic are required when MQTT is enabled");
            if (!validHostname(w.hostname))
                return setError(error, "Hostname: use up to 32 letters, numbers and hyphens (not at either end)");
            if (c.mqtt.enabled && !validTopic(c.mqtt.topic))
                return setError(error, "MQTT topic: use letters, numbers, _ and -, with / between levels");
            if (c.mqtt.homeAssistant && !validTopic(c.mqtt.discoveryPrefix))
                return setError(error, "MQTT discovery prefix: use letters, numbers, _ and -, with / between levels");
            return validateMqttTiming(c.mqtt, error);
        }

        bool validateAuthAndNtp(const Config &c, std::string *error)
        {
            if (c.auth.enabled && c.auth.password.empty())
                return setError(error, "HTTP auth password is required when auth is enabled");
            if (c.auth.enabled && c.auth.username.empty())
                return setError(error, "HTTP auth username is required when auth is enabled");
            if (c.ntp.enabled && c.ntp.server1.empty())
                return setError(error, "Primary NTP server is required when NTP is enabled");
            if (c.ntp.syncIntervalMs < 600000 || c.ntp.syncIntervalMs > 86400000)
                return setError(error, "NTP sync interval is invalid");
            return true;
        }

        bool validateAlertThresholds(const Config &c, std::string *error)
        {
            if (c.alerts.cooldownSeconds > 86400)
                return setError(error, "Alerts: cooldown must be between 0 and 86400 seconds");
            return true;
        }

        bool validateAlertEvents(const Config &c, std::string *error)
        {
            const AlertsConfig &a = c.alerts;
            const auto settings = eventSettings(a);
            // Constitution II and III: the roof's critical alerts can't be
            // switched off or quietened (spec 007 FR-003).
            for (size_t i = 0; i < CRITICAL_EVENT_COUNT; ++i)
            {
                if (settings[i].second->level < AlertsConfig::MIN_CRITICAL_LEVEL || settings[i].second->level > 4)
                    return setError(error, "Alerts: the roof's critical alerts are urgent or wake me");
                if (!AlertsConfig::audibleSound(settings[i].second->sound))
                    return setError(error, "Alerts: the roof's critical alerts can't be silent or vibrate only");
            }
            if (a.testBox.level < AlertsConfig::MIN_TEST_BOX_LEVEL)
                return setError(error, "Alerts: the test box alert can't be off");
            for (const auto &entry : settings)
            {
                if (entry.second->level > 4)
                    return setError(error, "Alerts: event levels are 0 (off) to 4 (wake me)");
                if (!AlertsConfig::templateFits(entry.second->title, entry.second->message))
                    return setError(error, "Alerts: custom titles are up to 80 characters and messages up to 240");
            }
            if (a.sendMode != AlertsConfig::SendMode::Any && a.sendMode != AlertsConfig::SendMode::WhileConnected)
                return setError(error, "Alerts: when to send must be any or whileConnected");
            if (a.clientSilentSeconds < AlertsConfig::MIN_CLIENT_SILENT_SECONDS ||
                a.clientSilentSeconds > AlertsConfig::MAX_CLIENT_SILENT_SECONDS)
                return setError(error, "Alerts: silence time must be between 30 and 3600 seconds");
            return true;
        }

        // NVS strings top out just under 4000 bytes; each stored part has its
        // own key. Checked before a save, not on load: settings stored before
        // a release added events must still load (spec 007).
        bool validateStoredSize(const Config &c, std::string *error)
        {
            if (c.alertsToJson(false, Config::AlertsPart::Main).size() > Config::MAX_ALERTS_JSON_BYTES ||
                c.alertsToJson(false, Config::AlertsPart::Client).size() > Config::MAX_ALERTS_JSON_BYTES)
                return setError(
                    error,
                    "Alerts: the alert settings are too long to store - shorten custom alert texts or long channel settings (webhook URL "
                    "or header, tokens)");
            return true;
        }

        // N.I.N.A.'s address may be http or (spec 027, behind a TLS proxy) https.
        // SQMeter's address may be https (spec 020 FR-039); its form is checked
        // on a save (validateSqmeterAddress).
        bool validateSafety(const Config &c, std::string *error)
        {
            const SafetyConfig &s = c.safety;
            if (s.httpEnabled && s.httpUrl.empty())
                return setError(error, "SQMeter's address isn't set: e.g. 192.168.1.50 or sqmeter.local");
            if (s.mqttEnabled && !validTopic(s.mqttTopic))
                return setError(error, "SQMeter MQTT topic: use letters, numbers, _ and -, with / between levels");
            if (s.staleSeconds < SafetyConfig::MIN_STALE_SECONDS || s.staleSeconds > SafetyConfig::MAX_STALE_SECONDS)
                return setError(error, "Safety: stale time must be between 10 and 600 seconds");
            const std::string &nina = c.park.ninaUrl;
            if (!nina.empty() && nina.rfind("http://", 0) != 0 && nina.rfind("https://", 0) != 0)
                return setError(error, "N.I.N.A. URL must start with http:// or https://");
            if (c.park.timeoutSeconds < ParkConfig::MIN_TIMEOUT_SECONDS || c.park.timeoutSeconds > ParkConfig::MAX_TIMEOUT_SECONDS)
                return setError(error, "Park: time limit must be between 30 and 1800 seconds");
            return true;
        }

        // Spec 020: SQMeter's login (HTTP Basic: no ':' in the user name).
        bool validateSqmeterLogin(const SafetyConfig &s, std::string *error)
        {
            if (s.httpUsername.size() > SafetyConfig::MAX_LOGIN_LENGTH || s.httpPassword.size() > SafetyConfig::MAX_LOGIN_LENGTH)
                return setError(error, "SQMeter login: user name and password must be at most 64 characters");
            if (s.httpUsername.find(':') != std::string::npos)
                return setError(error, "SQMeter login: the user name can't contain ':'");
            for (const char c : s.httpUsername)
                if (static_cast<unsigned char>(c) < 0x20)
                    return setError(error, "SQMeter login: the user name can't contain control characters");
            return true;
        }

        bool validateAlertChannels(const AlertsConfig &a, std::string *error)
        {
            if (a.pushoverEnabled && (a.pushoverUserKey.empty() || a.pushoverAppToken.empty()))
                return setError(error, "Alerts: Pushover needs both a user key and an application token");
            if (a.ntfyEnabled && (!isHttpUrl(a.ntfyServer) || a.ntfyTopic.empty()))
                return setError(error, "Alerts: ntfy needs an http(s):// server and a topic");
            if (a.webhookEnabled && !isHttpUrl(a.webhookUrl))
                return setError(error, "Alerts: webhook URL must start with http:// or https://");
            return true;
        }

        // The measured slow speed and its duty: each 0 (not measured) or in range.
        bool validateRoofSlowSpeed(const RoofConfig &r, std::string *error)
        {
            if (r.slowSpeedMmPerSecond != 0.0f &&
                !inRange(r.slowSpeedMmPerSecond, RoofConfig::MIN_SPEED_MM_PER_SECOND, RoofConfig::MAX_SPEED_MM_PER_SECOND))
                return setError(error, "Roof: slow speed must be 0 (not measured) or between 1 and 500 mm/s");
            if (r.slowSpeedDutyPercent != 0 &&
                (r.slowSpeedDutyPercent < RoofConfig::MIN_SLOW_DUTY_PERCENT || r.slowSpeedDutyPercent > RoofConfig::MAX_DUTY_PERCENT))
                return setError(error, "Roof: the slow speed's duty must be 0 (none) or between 10 and 100 %");
            return true;
        }

        bool validateRoofTiming(const RoofConfig &r, std::string *error)
        {
            if (r.travelMm < RoofConfig::MIN_TRAVEL_MM || r.travelMm > RoofConfig::MAX_TRAVEL_MM)
                return setError(error, "Roof: travel must be between 100 and 20000 mm");
            if (!inRange(r.speedMmPerSecond, RoofConfig::MIN_SPEED_MM_PER_SECOND, RoofConfig::MAX_SPEED_MM_PER_SECOND))
                return setError(error, "Roof: speed must be between 1 and 500 mm/s");
            if (r.timeoutMarginSeconds < RoofConfig::MIN_TIMEOUT_MARGIN_SECONDS ||
                r.timeoutMarginSeconds > RoofConfig::MAX_TIMEOUT_MARGIN_SECONDS)
                return setError(error, "Roof: timeout margin must be between 3 and 300 seconds");
            if (r.leaveMagnetSeconds < RoofConfig::MIN_LEAVE_MAGNET_SECONDS || r.leaveMagnetSeconds > RoofConfig::MAX_LEAVE_MAGNET_SECONDS)
                return setError(error, "Roof: leave-magnet time must be between 2 and 120 seconds");
            if (r.calibrationLimitSeconds < RoofConfig::MIN_CALIBRATION_LIMIT_SECONDS ||
                r.calibrationLimitSeconds > RoofConfig::MAX_CALIBRATION_LIMIT_SECONDS)
                return setError(error, "Roof: calibration time limit must be between 30 and 600 seconds");
            if (r.rampUpMs > RoofConfig::MAX_RAMP_MS)
                return setError(error, "Roof: ramp up must be between 0 and 30000 ms");
            if (r.rampDownMs > RoofConfig::MAX_RAMP_MS)
                return setError(error, "Roof: ramp down must be between 0 and 30000 ms");
            return true;
        }

        bool validateRoofDuty(const RoofConfig &r, std::string *error)
        {
            if (r.topDutyPercent < RoofConfig::MIN_TOP_DUTY_PERCENT || r.topDutyPercent > RoofConfig::MAX_DUTY_PERCENT)
                return setError(error, "Roof: top duty must be between 20 and 100 percent");
            if (r.slowDutyPercent < RoofConfig::MIN_SLOW_DUTY_PERCENT || r.slowDutyPercent > RoofConfig::MAX_DUTY_PERCENT)
                return setError(error, "Roof: slow duty must be between 10 and 100 percent");
            if (r.slowDutyPercent > r.topDutyPercent)
                return setError(error, "Roof: slow duty can't be above the top duty");
            if (r.endPlausiblePercent < RoofConfig::MIN_END_PLAUSIBLE_PERCENT ||
                r.endPlausiblePercent > RoofConfig::MAX_END_PLAUSIBLE_PERCENT)
                return setError(error, "Roof: end plausible point must be between 50 and 95 percent"); // spec 036
            if (r.endOverrunPercent < RoofConfig::MIN_END_OVERRUN_PERCENT || r.endOverrunPercent > RoofConfig::MAX_END_OVERRUN_PERCENT)
                return setError(error, "Roof: end overrun must be between 105 and 200 percent");
            if (r.motionSagVolts != 0.0f && !inRange(r.motionSagVolts, RoofConfig::MIN_MOTION_SAG_VOLTS, RoofConfig::MAX_MOTION_SAG_VOLTS))
                return setError(error, "Roof: movement check sag must be 0 (off) or between 0.05 and 2 volts");
            if (r.motionCheckSeconds < RoofConfig::MIN_MOTION_CHECK_SECONDS || r.motionCheckSeconds > RoofConfig::MAX_MOTION_CHECK_SECONDS)
                return setError(error, "Roof: movement check time must be between 5 and 60 seconds");
            return true;
        }

        // A save needs thresholds above the low rail (validateRoofSensing takes older ones on load).
        bool validateHallMinimum(const RoofConfig &r, std::string *error)
        {
            if (r.hallHighCounts < RoofConfig::MIN_HALL_COUNTS)
                return setError(error, "Roof: Hall high threshold must be between 500 and 3995 counts");
            if (r.hallLowCounts < RoofConfig::MIN_HALL_COUNTS)
                return setError(error, "Roof: Hall low threshold must be between 500 and 3995 counts");
            return true;
        }

        bool validateRoofSensing(const RoofConfig &r, std::string *error)
        {
            if (r.hallHighCounts < LOADED_MIN_HALL_COUNTS || r.hallHighCounts > RoofConfig::MAX_HALL_COUNTS)
                return setError(error, "Roof: Hall high threshold must be between 500 and 3995 counts");
            if (r.hallLowCounts < LOADED_MIN_HALL_COUNTS || r.hallLowCounts > RoofConfig::MAX_HALL_COUNTS)
                return setError(error, "Roof: Hall low threshold must be between 500 and 3995 counts");
            if (r.hallHighCounts < r.hallLowCounts + RoofConfig::MIN_HALL_GAP_COUNTS)
                return setError(error, "Roof: the Hall high threshold must be at least 80 counts above the low threshold");
            if (!inRange(r.maxCurrentAmps, RoofConfig::MIN_CURRENT_AMPS, RoofConfig::MAX_CURRENT_AMPS))
                return setError(error, "Roof: current limit must be between 0.5 and 40 amps");
            if (!inRange(r.currentAmpsPerVolt, RoofConfig::MIN_CURRENT_AMPS_PER_VOLT, RoofConfig::MAX_CURRENT_AMPS_PER_VOLT))
                return setError(error, "Roof: current scale must be between 0.5 and 100 A/V");
            if (!inRange(r.minRunningAmps, 0.0f, RoofConfig::MAX_MIN_RUNNING_AMPS))
                return setError(error, "Roof: minimum running current must be between 0 and 20 amps");
            if (!inRange(r.minSupplyVolts, RoofConfig::MIN_SUPPLY_VOLTS, RoofConfig::MAX_SUPPLY_VOLTS))
                return setError(error, "Roof: minimum supply must be between 6 and 15 volts");
            if (!inRange(r.blindSagVolts, RoofConfig::MIN_BLIND_SAG_VOLTS, RoofConfig::MAX_BLIND_SAG_VOLTS))
                return setError(error, "Roof: blind close stall sag must be between 0.5 and 6 volts"); // spec 030
            return true;
        }

        bool validateDaylight(const Config &c, std::string *error)
        {
            if (!inRange(c.daylight.sunAltitudeDeg, DaylightConfig::MIN_SUN_ALTITUDE_DEG, DaylightConfig::MAX_SUN_ALTITUDE_DEG))
                return setError(error, "Daylight: sun altitude must be between -18 and 30 degrees");
            if (!inRange(c.daylight.bandDeg, DaylightConfig::MIN_BAND_DEG, DaylightConfig::MAX_BAND_DEG))
                return setError(error, "Daylight: band must be between 0.1 and 2 degrees");
            return validateLocation(c.location, error);
        }

        // Spec 014: each policy value within the range that keeps constitution I-III.
        // Spec 022.
        bool validateTestBox(const Config &c, std::string *error)
        {
            const TestBoxConfig &t = c.testBox;
            if (t.hours < TestBoxConfig::MIN_HOURS || t.hours > TestBoxConfig::MAX_HOURS)
                return setError(error, "Test box: hours must be between 1 and 720");
            return true;
        }

        bool validateAutoClose(const Config &c, std::string *error)
        {
            const AutoCloseConfig &a = c.autoClose;
            using A = AutoCloseConfig;
            struct Range
            {
                uint32_t value;
                uint32_t min;
                uint32_t max;
                const char *text;
            };
            const Range ranges[] = {
                {a.rearmMinutes, A::MIN_REARM_MINUTES, A::MAX_REARM_MINUTES, "safe spell to re-arm must be between 5 and 60 minutes"},
                {a.parkRequestSeconds,
                 A::MIN_PARK_REQUEST_SECONDS,
                 A::MAX_PARK_REQUEST_SECONDS,
                 "park request spacing must be between 10 and 120 seconds"},
                {a.parkHoldSeconds, A::MIN_PARK_HOLD_SECONDS, A::MAX_PARK_HOLD_SECONDS, "park hold must be between 4 and 30 seconds"},
                {a.retryMinutes, A::MIN_RETRY_MINUTES, A::MAX_RETRY_MINUTES, "back-off must be between 1 and 30 minutes"},
                {a.closeStartSeconds,
                 A::MIN_CLOSE_START_SECONDS,
                 A::MAX_CLOSE_START_SECONDS,
                 "close start limit must be between 25 and 120 seconds"},
                {a.closeGuardSeconds,
                 A::MIN_CLOSE_GUARD_SECONDS,
                 A::MAX_CLOSE_GUARD_SECONDS,
                 "close guard must be between 10 and 120 seconds"},
                {a.remindMinutes, A::MIN_REMIND_MINUTES, A::MAX_REMIND_MINUTES, "reminder interval must be between 10 and 120 minutes"},
                {a.unsafeHoldSeconds,
                 A::MIN_UNSAFE_HOLD_SECONDS,
                 A::MAX_UNSAFE_HOLD_SECONDS,
                 "unsafe hold must be between 0 and 300 seconds"},
                {a.ninaLostMinutes,
                 A::MIN_NINA_LOST_MINUTES,
                 A::MAX_NINA_LOST_MINUTES,
                 "N.I.N.A. lost time must be between 1 and 60 minutes"},
                {a.stopHoldMinutes, A::MIN_STOP_HOLD_MINUTES, A::MAX_STOP_HOLD_MINUTES, "Stop hold must be between 2 and 60 minutes"},
            };
            for (const Range &r : ranges)
                if (r.value < r.min || r.value > r.max)
                    return setError(error, std::string("Automatic close: ") + r.text);
            return true;
        }

        bool validateRoof(const Config &c, std::string *error)
        {
            return validateRoofTiming(c.roof, error) && validateRoofSlowSpeed(c.roof, error) && validateRoofDuty(c.roof, error) &&
                   validateRoofSensing(c.roof, error);
        }
    } // namespace

    bool AlertsConfig::templateFits(const std::string &title, const std::string &message)
    {
        return utf8Length(title) <= MAX_TEMPLATE_TITLE && utf8Length(message) <= MAX_TEMPLATE_MESSAGE;
    }

    namespace ConfigDetail
    {
        bool validateLocation(const LocationConfig &location, std::string *error)
        {
            if (!std::isfinite(location.latitude) || location.latitude < -90.0 || location.latitude > 90.0)
                return setError(error, "Location: latitude must be between -90 and 90 degrees");
            if (!std::isfinite(location.longitude) || location.longitude < -180.0 || location.longitude > 180.0)
                return setError(error, "Location: longitude must be between -180 and 180 degrees");
            return true;
        }

        bool validateAddresses(const Config &cfg, std::string *error)
        {
            if (!cfg.mqtt.broker.empty())
            {
                Net::Host host;
                const Net::HostError hostError = Net::parseHost(cfg.mqtt.broker, host);
                if (hostError != Net::HostError::None)
                    return setError(error, std::string("MQTT broker: ") + Net::hostErrorText(hostError));
            }
            const std::pair<bool, std::pair<const char *, const std::string *>> urls[] = {
                {cfg.alerts.webhookEnabled, {"Alerts: webhook URL: ", &cfg.alerts.webhookUrl}},
                {cfg.alerts.ntfyEnabled, {"Alerts: ntfy server: ", &cfg.alerts.ntfyServer}},
                {!cfg.park.ninaUrl.empty(), {"N.I.N.A. URL: ", &cfg.park.ninaUrl}},
            };
            for (const auto &entry : urls)
            {
                if (!entry.first)
                    continue;
                Net::HttpUrl url;
                Net::HostError hostError = Net::HostError::None;
                const Net::UrlError urlError = Net::parseHttpUrl(*entry.second.second, url, &hostError);
                if (urlError != Net::UrlError::None)
                    return setError(error, entry.second.first + Net::urlErrorText(urlError, hostError));
            }
            for (const std::string *server : {&cfg.ntp.server1, &cfg.ntp.server2})
            {
                if (Net::isIpv6Literal(*server))
                    return setError(error, std::string("NTP server: ") + Net::NTP_IPV6_TEXT);
            }
            return true;
        }

        // Spec 020 FR-036: a set address (used by the weather poll, the location,
        // the copy and the sync, on or off) is SQMeter's address only.
        bool validateSqmeterAddress(const SafetyConfig &s, std::string *error)
        {
            if (s.httpUrl.empty())
                return true;
            Net::HttpUrl url;
            Net::HostError hostError = Net::HostError::None;
            const Net::UrlError urlError = Net::parseHttpUrl(s.httpUrl, url, &hostError);
            if (urlError != Net::UrlError::None)
                return setError(error, "SQMeter's address: " + Net::urlErrorText(urlError, hostError));
            if (url.path != "/")
                return setError(error, "SQMeter's address only, e.g. 192.168.1.50: RoofRoof adds /api/safety itself");
            return true;
        }
    } // namespace ConfigDetail

    // Spec 023: not part of validateLoaded(), so stored pins that break a
    // rule still load; the device then holds every motor pin (src/PinSetup.cpp).
    // Spec 054: `chip` is this firmware's, so another chip's board is refused.
    bool Config::validatePins(bool psram, std::string *error, bool requireWt32, Board::Chip chip) const
    {
        Board::Facts facts = Board::facts(pins.board, psram, chip);
        facts.requireWt32 = requireWt32 && pins.preset != Board::Preset::Unset;
        const Board::PinReport report = Board::check(pins, facts);
        const Board::Issue *first = report.firstError();
        if (first != nullptr)
            return setError(error, first->text);
        // Spec 054: ADC2 reads nothing while the WiFi radio is on, so current
        // sense on an ADC2 pin needs the network mode that keeps it off.
        const bool senseOnAdc2 = Board::Facts::has(facts.adc2, pins.currentR) || Board::Facts::has(facts.adc2, pins.currentL);
        if (pins.preset != Board::Preset::Unset && roof.currentSenseEnabled && senseOnAdc2 && network.mode != NetworkConfig::Mode::Ethernet)
            return setError(error, ConfigPins::adc2SenseText());
        return true;
    }

    const char *ConfigPins::adc2SenseText()
    {
        return "Current sense on this board's ADC2 pins needs the Ethernet only network mode: ADC2 can't be read while WiFi is on";
    }

    Board::AnalogGates RoofConfig::analogGates() const
    {
        Board::AnalogGates g;
        g.currentSense = currentSenseEnabled;
        g.maxCurrentAmps = maxCurrentAmps;
        g.ampsPerVolt = currentAmpsPerVolt;
        g.minRunningAmps = minRunningAmps;
        g.minSupplyVolts = minSupplyVolts;
        g.slowDutyPercent = static_cast<float>(slowDutyPercent);
        return g;
    }

    Board::AnalogGates Config::analogGates() const
    {
        return roof.analogGates();
    }

    bool analogUsable(const Board::AnalogConfig &analog, const RoofConfig &roof, std::string *error)
    {
        for (const Board::AnalogIssue &issue : Board::checkAnalog(analog, roof.analogGates()))
            if (issue.error)
                return setError(error, issue.text);
        return true;
    }

    // Spec 023: the dividers and trims, also against the roof's gates (errors
    // only; a divider that could put over 3.3 V on a pin is a warning the Pins
    // page shows). Part of every save, so a roof setting change re-checks them.
    bool Config::validateAnalog(std::string *error) const
    {
        return analogUsable(analog, roof, error);
    }

    bool Config::validate(std::string *error) const
    {
        // The pins against their own board's chip: whether that is this device's
        // chip is the save route's check (validatePins with the build's chip) and
        // the boot check's (spec 054), which this pure model can't know.
        return validateLoaded(error) && validateHallMinimum(roof, error) &&
               validatePins(false, error, false, Board::boardChip(pins.board)) && validateAnalog(error) && validateStoredSize(*this, error);
    }

    bool Config::validateLoaded(std::string *error) const
    {
        using Check = bool (*)(const Config &, std::string *);
        static const Check CHECKS[] = {
            validateIdentity,
            validateWifiAndMqtt,
            validateAuthAndNtp,
            validateAlertThresholds,
            validateRoof,
            validateAlertEvents,
            [](const Config &c, std::string *e) { return validateAlertChannels(c.alerts, e); },
            validateSafety,
            [](const Config &c, std::string *e) { return validateSqmeterLogin(c.safety, e); },
            validateDaylight,
            validateAutoClose,
            validateTestBox,
            [](const Config &c, std::string *e)
            {
                // Spec 054: the status LED's brightness cap.
                return c.ui.statusLedPercent <= ConfigPins::MAX_STATUS_LED_PERCENT ||
                       setError(e, "Status LED brightness must be between 0 and 15 %");
            },
        };
        for (Check check : CHECKS)
            if (!check(*this, error))
                return false;
        return true;
    }
} // namespace SQM
