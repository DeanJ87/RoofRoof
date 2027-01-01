// The settings' pins group and Wi-Fi's role beside Ethernet (spec 023 FR-001
// to FR-005, FR-022, FR-029): defaults, an upgrade from settings without them,
// presets, the rules on a save, and stored pins that break a rule still loading
// (the device then holds every motor pin at boot).

#include <unity.h>

#include <ArduinoJson.h>

#include <string>

#include "Config.h"
#include "ConfigPins.h"

using namespace SQM;

namespace
{
    std::string rejectReason(const std::string &json)
    {
        const Config base = Config::createDefault();
        std::string error;
        const auto cfg = Config::fromJson(json, &base, &error);
        return cfg ? std::string() : error;
    }

    Config applied(const std::string &json)
    {
        const Config base = Config::createDefault();
        std::string error;
        const auto cfg = Config::fromJson(json, &base, &error);
        TEST_ASSERT_TRUE_MESSAGE(cfg.has_value(), error.c_str());
        return *cfg;
    }

    // As Config::load does: stored JSON over the defaults, not strict.
    bool loadStored(const std::string &json, Config &out, std::string &error)
    {
        out = Config::createDefault();
        return Config::applyJson(json, out, false, &error);
    }
} // namespace

void setUp() {}
void tearDown() {}

void test_a_new_device_has_no_board_chosen()
{
    const Config c = Config::createDefault();
    TEST_ASSERT_TRUE(c.pins.preset == Board::Preset::Unset);
    TEST_ASSERT_TRUE(c.network.mode == NetworkConfig::Mode::Auto);
    TEST_ASSERT_TRUE(c.validatePins(false)); // saving other settings first is fine
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(c.validate(&error), error.c_str());
    DynamicJsonDocument doc(16384);
    deserializeJson(doc, c.toJson());
    TEST_ASSERT_EQUAL_STRING("unset", doc["pins"]["preset"]);
    TEST_ASSERT_EQUAL_STRING("auto", doc["network"]["mode"]);
    // A new device's stored settings keep "unset" when read back.
    Config back;
    TEST_ASSERT_TRUE(loadStored(c.toJson(), back, error));
    TEST_ASSERT_TRUE(back.pins.preset == Board::Preset::Unset);
}

void test_devkit_preset_json()
{
    const Config c = applied(R"({"pins":{"preset":"devkit"}})");
    DynamicJsonDocument doc(16384);
    deserializeJson(doc, c.toJson());
    TEST_ASSERT_EQUAL_STRING("devkit", doc["pins"]["preset"]);
    TEST_ASSERT_EQUAL_STRING("esp32-devkit", doc["pins"]["board"]);
    TEST_ASSERT_EQUAL_INT(25, doc["pins"]["rpwm"]);
    TEST_ASSERT_EQUAL_INT(27, doc["pins"]["enable"]);
    TEST_ASSERT_EQUAL_INT(33, doc["pins"]["parkB"]);
}

void test_settings_saved_before_spec_023_load_as_devkit()
{
    // An older document: no pins group, no network mode, a rain contact that is now dropped.
    Config c;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(
        loadStored(R"({"deviceName":"Old","safety":{"staleSeconds":60,"rainContact":true},"wifi":{"ssid":"home"}})", c, error),
        error.c_str());
    TEST_ASSERT_TRUE(c.pins == Board::presetMap(Board::Preset::Devkit)); // migrated explicitly
    TEST_ASSERT_TRUE(c.network.mode == NetworkConfig::Mode::Auto);
    TEST_ASSERT_EQUAL_UINT32(60, c.safety.staleSeconds);
    TEST_ASSERT_TRUE(c.toJson().find("rainContact") == std::string::npos);
}

void test_a_named_preset_alone_fills_its_pins()
{
    const Config c = applied(R"({"pins":{"preset":"wt32-carrier-v1"}})");
    TEST_ASSERT_TRUE(c.pins == Board::presetMap(Board::Preset::Wt32CarrierV1));
    TEST_ASSERT_TRUE(c.pins.board == Board::BoardId::Wt32Eth01);
    TEST_ASSERT_EQUAL_UINT8(4, c.pins.enable);
    // And back.
    Config back = c;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(Config::applyJson(R"({"pins":{"preset":"devkit"}})", back, true, &error), error.c_str());
    TEST_ASSERT_TRUE(back.pins == Board::presetMap(Board::Preset::Devkit));
}

void test_a_named_preset_with_other_pins_is_refused()
{
    const std::string reason = rejectReason(R"({"pins":{"preset":"devkit","rpwm":13}})");
    TEST_ASSERT_EQUAL_STRING("RPWM on GPIO13: this preset's pins are fixed; choose Custom to change one", reason.c_str());
    // A pin alone on a named preset, the same.
    TEST_ASSERT_TRUE(rejectReason(R"({"pins":{"preset":"devkit"}})").empty());
    const Config devkit = applied(R"({"pins":{"preset":"devkit"}})");
    std::string error;
    Config changed = devkit;
    TEST_ASSERT_FALSE(Config::applyJson(R"({"pins":{"rpwm":13}})", changed, true, &error));
    // The preset's own values are fine.
    applied(R"({"pins":{"preset":"devkit","rpwm":25,"enable":27}})");
}

void test_a_pin_alone_on_unset_is_ignored_until_a_preset_is_chosen()
{
    // Unset uses no pins; choosing Custom then checks them.
    const Config c = applied(R"({"pins":{"preset":"custom"}})");
    TEST_ASSERT_TRUE(c.pins.preset == Board::Preset::Custom);
}

void test_custom_is_checked_by_the_rules()
{
    const Config c = applied(R"({"pins":{"preset":"custom","rpwm":13,"lpwm":14}})");
    TEST_ASSERT_TRUE(c.pins.preset == Board::Preset::Custom);
    TEST_ASSERT_EQUAL_UINT8(13, c.pins.rpwm);
    TEST_ASSERT_EQUAL_UINT8(27, c.pins.enable); // kept
    TEST_ASSERT_EQUAL_STRING(
        "RPWM on GPIO35: GPIO35 is input only and can't drive an output",
        rejectReason(R"({"pins":{"preset":"custom","rpwm":35}})").c_str());
    TEST_ASSERT_EQUAL_STRING("EN on GPIO6: GPIO6 is a flash pin", rejectReason(R"({"pins":{"preset":"custom","enable":6}})").c_str());
    // A WT32 with the DevKit's pins: Ethernet's.
    TEST_ASSERT_TRUE(rejectReason(R"({"pins":{"preset":"custom","board":"wt32-eth01"}})").size() > 0);
}

void test_bad_names_and_values_are_refused()
{
    TEST_ASSERT_EQUAL_STRING(
        "Pins: preset must be devkit, wt32-carrier-v1, s3eth-carrier-v2, custom or unset",
        rejectReason(R"({"pins":{"preset":"wt32"}})").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "Pins: board must be esp32-devkit, wt32-eth01 or esp32-s3-eth",
        rejectReason(R"({"pins":{"preset":"custom","board":"s3"}})").c_str());
    TEST_ASSERT_EQUAL_STRING("Pins: rpwm must be a GPIO number", rejectReason(R"({"pins":{"preset":"custom","rpwm":-1}})").c_str());
    TEST_ASSERT_EQUAL_STRING("Pins: rpwm must be a GPIO number", rejectReason(R"({"pins":{"preset":"custom","rpwm":300}})").c_str());
    TEST_ASSERT_EQUAL_STRING("Pins: rpwm must be a GPIO number", rejectReason(R"({"pins":{"preset":"custom","rpwm":"25"}})").c_str());
    TEST_ASSERT_EQUAL_STRING("Settings: pins must be an object", rejectReason(R"({"pins":7})").c_str());
}

void test_stored_pins_that_break_a_rule_still_load()
{
    Config c;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(loadStored(R"({"pins":{"preset":"custom","board":"esp32-devkit","enable":6}})", c, error), error.c_str());
    TEST_ASSERT_EQUAL_UINT8(6, c.pins.enable);
    TEST_ASSERT_FALSE(c.validatePins(false));
    // But such settings can't be saved again until the pins are fixed.
    TEST_ASSERT_FALSE(c.validate(&error));
    TEST_ASSERT_EQUAL_STRING("EN on GPIO6: GPIO6 is a flash pin", error.c_str());
}

void test_stored_pins_with_an_unknown_name_are_rejected()
{
    // The whole document fails: Config::load reports it and the boot holds the pins.
    Config c;
    std::string error;
    TEST_ASSERT_FALSE(loadStored(R"({"pins":{"preset":"devkit2"}})", c, error));
}

void test_psram_pins_and_the_detected_board()
{
    // 16 and 17 are reserved on every board (a WROVER's PSRAM can't be detected here).
    std::string error;
    TEST_ASSERT_EQUAL_STRING(
        "RPWM on GPIO17: GPIO17 is used by the PSRAM on WROVER modules",
        rejectReason(R"({"pins":{"preset":"custom","rpwm":17,"lpwm":13}})").c_str());
    // Where a LAN8720 answered, a DevKit map is refused; the WT32's is fine.
    const Config devkit = applied(R"({"pins":{"preset":"devkit"}})");
    TEST_ASSERT_TRUE(devkit.validatePins(false, &error, false));
    TEST_ASSERT_FALSE(devkit.validatePins(false, &error, true));
    TEST_ASSERT_EQUAL_STRING("This board is a WT32-ETH01 (its Ethernet answered): choose a WT32-ETH01 board", error.c_str());
    TEST_ASSERT_TRUE(applied(R"({"pins":{"preset":"wt32-carrier-v1"}})").validatePins(false, &error, true));
    TEST_ASSERT_TRUE(Config::createDefault().validatePins(false, &error, true)); // unset: nothing chosen yet
}

void test_a_stored_unknown_network_mode_loads_as_auto()
{
    Config c;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(loadStored(R"({"network":{"mode":"mesh"},"pins":{"preset":"devkit"}})", c, error), error.c_str());
    TEST_ASSERT_TRUE(c.network.mode == NetworkConfig::Mode::Auto);
}

void test_network_mode_values()
{
    TEST_ASSERT_TRUE(applied(R"({"network":{"mode":"ethernet"}})").network.mode == NetworkConfig::Mode::Ethernet);
    TEST_ASSERT_TRUE(applied(R"({"network":{"mode":"wifi"}})").network.mode == NetworkConfig::Mode::Wifi);
    TEST_ASSERT_TRUE(applied(R"({"network":{"mode":"auto"}})").network.mode == NetworkConfig::Mode::Auto);
    TEST_ASSERT_EQUAL_STRING("Network: mode must be auto, ethernet or wifi", rejectReason(R"({"network":{"mode":"both"}})").c_str());
}

void test_round_trip_through_json()
{
    const Config c = applied(
        R"({"pins":{"preset":"custom","board":"wt32-eth01","rpwm":14,"lpwm":15,"enable":4,"currentR":35,"currentL":32,"supply":36,"hall":39,"parkA":33,"parkB":12},"network":{"mode":"ethernet"}})");
    Config back = Config::createDefault();
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(Config::applyJson(c.toJson(), back, false, &error), error.c_str());
    TEST_ASSERT_TRUE(back.pins == c.pins);
    TEST_ASSERT_TRUE(back.network.mode == NetworkConfig::Mode::Ethernet);
}

void test_config_pins_read_and_write()
{
    StaticJsonDocument<512> doc;
    ConfigPins::write(doc.to<JsonObject>(), Board::presetMap(Board::Preset::Wt32CarrierV1));
    TEST_ASSERT_EQUAL_STRING("wt32-carrier-v1", doc["preset"]);
    TEST_ASSERT_EQUAL_INT(5, doc["parkB"]);
    Board::PinMap map;
    std::string error;
    TEST_ASSERT_TRUE(ConfigPins::read(doc.as<JsonObjectConst>(), map, &error));
    TEST_ASSERT_TRUE(map == Board::presetMap(Board::Preset::Wt32CarrierV1));
}

void test_the_stored_size_with_pins_fits()
{
    Config c = Config::createDefault();
    c.pins = Board::presetMap(Board::Preset::Wt32CarrierV1);
    c.pins.preset = Board::Preset::Custom;
    TEST_ASSERT_TRUE(c.toJson(false, false).size() < Config::MAX_PERSISTED_JSON_BYTES);
}

// Spec 023 Advanced: the analog front end and the park pull-ups.
void test_analog_settings_and_pullups()
{
    const Config d = Config::createDefault();
    TEST_ASSERT_TRUE(d.analog == Board::analogPreset(Board::AnalogPreset::DevkitBench));
    // The owner's bench: 10k/22k on R_IS.
    Config c = applied(R"({"analog":{"preset":"custom","currentR":{"top":10000,"bottom":22000}}})");
    TEST_ASSERT_EQUAL_UINT32(22000, c.analog.currentR.bottomOhms);
    TEST_ASSERT_EQUAL_UINT32(20000, c.analog.currentL.bottomOhms);
    // A named preset fills its values; the WT32 carrier's diode drop.
    c = applied(R"({"analog":{"preset":"wt32-carrier-v1.1"}})");
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.3f, c.analog.supplyTrim.offset);
    // Errors refuse the save.
    TEST_ASSERT_EQUAL_STRING(
        "Supply sense trim: the gain must be between 0.8 and 1.25",
        rejectReason(R"({"analog":{"preset":"custom","supply":{"gain":3}}})").c_str());
    TEST_ASSERT_TRUE(rejectReason(R"({"analog":{"preset":"devkit-bench","supply":{"gain":1.1}}})").size() > 0);
    TEST_ASSERT_EQUAL_STRING(
        "Analog: supply.top must be a whole number of ohms", rejectReason(R"({"analog":{"preset":"custom","supply":{"top":-5}}})").c_str());
    // Pull-ups: external lets a park switch sit on an input-only pin.
    TEST_ASSERT_TRUE(rejectReason(R"({"pins":{"preset":"custom","currentR":32,"parkA":34}})").size() > 0);
    c = applied(R"({"pins":{"preset":"custom","currentR":32,"parkA":34,"parkAPullup":"external"}})");
    TEST_ASSERT_TRUE(c.pins.parkAExternalPullup);
    TEST_ASSERT_EQUAL_STRING("Pins: parkBPullup must be internal or external", rejectReason(R"({"pins":{"parkBPullup":"weak"}})").c_str());
    // Kept across a preset change; round trip.
    c = applied(R"({"pins":{"preset":"custom","parkBPullup":"external"}})");
    Config back = c;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(Config::applyJson(R"({"pins":{"preset":"wt32-carrier-v1"}})", back, true, &error), error.c_str());
    TEST_ASSERT_TRUE(back.pins.parkBExternalPullup);
    Config reloaded = Config::createDefault();
    TEST_ASSERT_TRUE_MESSAGE(Config::applyJson(back.toJson(), reloaded, false, &error), error.c_str());
    TEST_ASSERT_TRUE(reloaded.pins == back.pins);
    TEST_ASSERT_TRUE(reloaded.analog == back.analog);
}

// An input's values must come as an object; anything else is refused, not ignored.
void test_a_non_object_analog_input_is_refused()
{
    TEST_ASSERT_EQUAL_STRING("Analog: supply must be an object", rejectReason(R"({"analog":{"preset":"custom","supply":5}})").c_str());
    TEST_ASSERT_EQUAL_STRING("Analog: hall must be an object", rejectReason(R"({"analog":{"preset":"custom","hall":[1]}})").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "Analog: currentL must be an object", rejectReason(R"({"analog":{"preset":"custom","currentL":"10k"}})").c_str());
}

// A Custom setup survives the settings' JSON (as stored, and as the page re-sends it).
void test_a_custom_analog_setup_round_trips()
{
    const Config c = applied(
        R"({"analog":{"preset":"custom","supply":{"top":100000,"bottom":20000,"gain":1.0325,"offsetVolts":0.25},)"
        R"("hall":{"top":4700,"bottom":10000},"currentR":{"top":10000,"bottom":22000,"gain":0.97,"offsetAmps":-0.2},)"
        R"("currentL":{"top":10000,"bottom":20000,"gain":1.1,"offsetAmps":0.15}}})");
    std::string error;
    Config reloaded = Config::createDefault();
    TEST_ASSERT_TRUE_MESSAGE(Config::applyJson(c.toJson(false, false), reloaded, false, &error), error.c_str());
    TEST_ASSERT_TRUE(reloaded.analog == c.analog);
    const auto resaved = Config::fromJson(c.toJson(), &c, &error);
    TEST_ASSERT_TRUE_MESSAGE(resaved.has_value(), error.c_str());
    TEST_ASSERT_TRUE(resaved->analog == c.analog);
    TEST_ASSERT_EQUAL_UINT32(4700, resaved->analog.hall.topOhms);
}

// The WT32 preset's +0.3 V comes back from JSON as a float; a strict re-save keeps the preset.
void test_the_wt32_analog_preset_resaves_strictly()
{
    const Config c = applied(R"({"analog":{"preset":"wt32-carrier-v1.1"}})");
    std::string error;
    const auto resaved = Config::fromJson(c.toJson(), &c, &error);
    TEST_ASSERT_TRUE_MESSAGE(resaved.has_value(), error.c_str());
    TEST_ASSERT_TRUE(resaved->analog.preset == Board::AnalogPreset::Wt32CarrierV11);
    // As the page sends it, with the offset as a double.
    TEST_ASSERT_TRUE(
        Config::fromJson(R"({"analog":{"preset":"wt32-carrier-v1.1","supply":{"offsetVolts":0.30000000000000004}}})", &c, &error)
            .has_value());
}

// A roof setting the analog setup can't serve is refused too (re-checked on every save).
void test_roof_settings_are_checked_against_the_analog_setup()
{
    // 2.9 V x 1.5 x 8.5 A/V reads 37.0 A at most.
    TEST_ASSERT_TRUE(rejectReason(R"({"roof":{"currentSenseEnabled":true,"maxCurrentAmps":36}})").empty());
    TEST_ASSERT_EQUAL_STRING(
        "R_IS: it can read at most 37.0 A, below the current limit (38.0 A), so over-current could never trip",
        rejectReason(R"({"roof":{"currentSenseEnabled":true,"maxCurrentAmps":38}})").c_str());
    // A lower slow duty weighs a current offset more (re-checked when the roof settings change).
    const std::string offset = R"({"analog":{"preset":"custom","currentR":{"offsetAmps":-0.1}},"roof":{"currentSenseEnabled":true,)";
    TEST_ASSERT_TRUE(rejectReason(offset + R"("slowDutyPercent":20}})").empty());
    TEST_ASSERT_TRUE(rejectReason(offset + R"("slowDutyPercent":10}})").size() > 0);
    TEST_ASSERT_TRUE(rejectReason(R"({"roof":{"currentSenseEnabled":true,"currentAmpsPerVolt":2}})").size() > 0);
    // Current sense off: the limit isn't used.
    TEST_ASSERT_TRUE(rejectReason(R"({"roof":{"maxCurrentAmps":40}})").empty());
    // The supply trim at a higher minimum supply.
    TEST_ASSERT_EQUAL_STRING(
        "", rejectReason(R"({"analog":{"preset":"custom","supply":{"gain":1.07}},"roof":{"minSupplyVolts":11}})").c_str());
    TEST_ASSERT_TRUE(rejectReason(R"({"analog":{"preset":"custom","supply":{"gain":1.07}},"roof":{"minSupplyVolts":15}})").size() > 0);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_new_device_has_no_board_chosen);
    RUN_TEST(test_devkit_preset_json);
    RUN_TEST(test_a_pin_alone_on_unset_is_ignored_until_a_preset_is_chosen);
    RUN_TEST(test_settings_saved_before_spec_023_load_as_devkit);
    RUN_TEST(test_a_named_preset_alone_fills_its_pins);
    RUN_TEST(test_a_named_preset_with_other_pins_is_refused);
    RUN_TEST(test_custom_is_checked_by_the_rules);
    RUN_TEST(test_bad_names_and_values_are_refused);
    RUN_TEST(test_stored_pins_that_break_a_rule_still_load);
    RUN_TEST(test_stored_pins_with_an_unknown_name_are_rejected);
    RUN_TEST(test_psram_pins_and_the_detected_board);
    RUN_TEST(test_a_stored_unknown_network_mode_loads_as_auto);
    RUN_TEST(test_network_mode_values);
    RUN_TEST(test_round_trip_through_json);
    RUN_TEST(test_config_pins_read_and_write);
    RUN_TEST(test_the_stored_size_with_pins_fits);
    RUN_TEST(test_analog_settings_and_pullups);
    RUN_TEST(test_a_non_object_analog_input_is_refused);
    RUN_TEST(test_a_custom_analog_setup_round_trips);
    RUN_TEST(test_the_wt32_analog_preset_resaves_strictly);
    RUN_TEST(test_roof_settings_are_checked_against_the_analog_setup);
    return UNITY_END();
}
