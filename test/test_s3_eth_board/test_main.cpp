// Spec 054: the Waveshare ESP32-S3-ETH on the RoofRoof carrier v2.0. The S3's
// pin facts and rules, the preset, the chip check both ways, ADC2 current
// sense, the supply start gate, the status LED and the 16 MB image layout.

#include <cmath>
#include <cstring>
#include <string>
#include <unity.h>

#include "Analog.h"
#include "Config.h"
#include "ConfigPins.h"
#include "DriverLogic.h"
#include "FirmwareImage.h"
#include "PinMap.h"
#include "PinRules.h"
#include "StatusLed.h"

using namespace SQM;
using namespace SQM::Board;

void setUp(void) {}
void tearDown(void) {}

namespace
{
    const Facts S3 = facts(BoardId::Esp32S3Eth, true, Chip::Esp32S3);
    const Facts DEVKIT = facts(BoardId::Esp32Devkit, false, Chip::Esp32);

    PinMap s3Custom()
    {
        PinMap map = presetMap(Preset::S3EthCarrierV2);
        map.preset = Preset::Custom;
        return map;
    }

    const Issue *issueFor(const PinReport &report, Function function)
    {
        for (const Issue &issue : report.issues)
            if (issue.function == function)
                return &issue;
        return nullptr;
    }

    void assertError(Function function, uint8_t pin, IssueCode code)
    {
        PinMap map = s3Custom();
        map.setPin(function, pin);
        const PinReport report = check(map, S3);
        const Issue *issue = issueFor(report, function);
        TEST_ASSERT_NOT_NULL_MESSAGE(issue, issueCodeName(code));
        TEST_ASSERT_TRUE(issue->error);
        TEST_ASSERT_EQUAL_STRING(issueCodeName(code), issueCodeName(issue->code));
        TEST_ASSERT_FALSE(report.valid());
    }

    Config applied(const std::string &json)
    {
        const Config base = Config::createDefault();
        std::string error;
        const auto cfg = Config::fromJson(json, &base, &error);
        TEST_ASSERT_TRUE_MESSAGE(cfg.has_value(), error.c_str());
        return *cfg;
    }

    FirmwareImage::Scanner scanned(const std::string &image)
    {
        FirmwareImage::Scanner scanner;
        scanner.feed(reinterpret_cast<const uint8_t *>(image.data()), image.size());
        return scanner;
    }
} // namespace

void test_preset_pins_match_the_carrier_v2_pin_map()
{
    const PinMap map = presetMap(Preset::S3EthCarrierV2);
    TEST_ASSERT_TRUE(map.board == BoardId::Esp32S3Eth);
    TEST_ASSERT_EQUAL(16, map.rpwm);
    TEST_ASSERT_EQUAL(38, map.lpwm);
    TEST_ASSERT_EQUAL(17, map.enable);
    TEST_ASSERT_EQUAL(15, map.currentR);
    TEST_ASSERT_EQUAL(18, map.currentL);
    TEST_ASSERT_EQUAL(1, map.supply);
    TEST_ASSERT_EQUAL(2, map.hall);
    TEST_ASSERT_EQUAL(39, map.parkA);
    TEST_ASSERT_EQUAL(40, map.parkB);
    TEST_ASSERT_TRUE(isNamed(Preset::S3EthCarrierV2));
    TEST_ASSERT_TRUE(presetBoard(Preset::S3EthCarrierV2) == BoardId::Esp32S3Eth);
}

void test_preset_is_valid_on_the_s3_with_only_adc2_warnings()
{
    const PinReport report = check(presetMap(Preset::S3EthCarrierV2), S3);
    TEST_ASSERT_TRUE(report.valid());
    TEST_ASSERT_EQUAL(2, report.issues.size());
    for (const Issue &issue : report.issues)
    {
        TEST_ASSERT_FALSE(issue.error);
        TEST_ASSERT_TRUE(issue.code == IssueCode::Adc2);
        TEST_ASSERT_TRUE(issue.function == Function::CurrentR || issue.function == Function::CurrentL);
    }
    TEST_ASSERT_TRUE(bootPins(presetMap(Preset::S3EthCarrierV2), S3, false).valid);
}

void test_chip_check_refuses_the_other_boards_both_ways()
{
    const PinMap s3 = presetMap(Preset::S3EthCarrierV2);
    const PinReport onClassic = check(s3, facts(s3.board, false, Chip::Esp32));
    TEST_ASSERT_FALSE(onClassic.valid());
    TEST_ASSERT_TRUE(onClassic.firstError()->code == IssueCode::WrongChip);
    TEST_ASSERT_TRUE(onClassic.firstError()->function == Function::None);
    for (Preset preset : {Preset::Devkit, Preset::Wt32CarrierV1})
    {
        const PinMap map = presetMap(preset);
        const PinReport onS3 = check(map, facts(map.board, true, Chip::Esp32S3));
        TEST_ASSERT_FALSE(onS3.valid());
        TEST_ASSERT_TRUE(onS3.firstError()->code == IssueCode::WrongChip);
        TEST_ASSERT_FALSE(bootPins(map, facts(map.board, true, Chip::Esp32S3), false).valid);
    }
    // The classic presets stay valid on the classic chip (the default argument).
    TEST_ASSERT_TRUE(check(presetMap(Preset::Devkit), facts(BoardId::Esp32Devkit, false)).valid());
    TEST_ASSERT_TRUE(check(presetMap(Preset::Wt32CarrierV1), facts(BoardId::Wt32Eth01, false)).valid());
}

void test_s3_reserved_pins_are_refused()
{
    assertError(Function::Rpwm, 22, IssueCode::Missing); // 22-25 don't exist on the S3
    assertError(Function::Rpwm, 49, IssueCode::Missing);
    assertError(Function::Rpwm, 26, IssueCode::Flash); // 26-32 flash
    assertError(Function::Lpwm, 32, IssueCode::Flash);
    assertError(Function::Lpwm, 33, IssueCode::Psram); // 33-37 the octal PSRAM
    assertError(Function::Enable, 37, IssueCode::Psram);
    assertError(Function::ParkA, 19, IssueCode::Usb); // native USB
    assertError(Function::ParkB, 20, IssueCode::Usb);
    assertError(Function::ParkA, 43, IssueCode::Uart); // UART0
    assertError(Function::ParkB, 44, IssueCode::Uart);
    for (uint8_t pin = 9; pin <= 14; ++pin) // the W5500
        assertError(Function::Rpwm, pin, IssueCode::Ethernet);
    for (uint8_t pin : {4, 5, 6, 7, 8, 21}) // TF slot, camera power, RGB LED
        assertError(Function::Lpwm, pin, IssueCode::OnBoard);
    for (uint8_t pin : {0, 3, 45, 46}) // straps: refused, not warned about
        assertError(Function::ParkA, pin, IssueCode::StrapS3);
}

void test_s3_analog_rules()
{
    // Supply and Hall must be on ADC1 (GPIO1-10); current sense may use ADC2 (GPIO11-20).
    assertError(Function::Supply, 15, IssueCode::NotAdc1S3);
    assertError(Function::Hall, 18, IssueCode::NotAdc1S3);
    assertError(Function::CurrentR, 38, IssueCode::NotAdc1S3); // on neither ADC
    PinMap map = s3Custom();
    map.currentR = 16;
    map.rpwm = 15;
    const PinReport report = check(map, S3);
    TEST_ASSERT_TRUE(report.valid());
    TEST_ASSERT_TRUE(issueFor(report, Function::CurrentR)->code == IssueCode::Adc2);
}

void test_no_wt32_probe_pins_on_the_s3()
{
    TEST_ASSERT_EQUAL_UINT64(0, S3.probe);
    TEST_ASSERT_NOT_EQUAL(0, DEVKIT.probe);
}

void test_classic_facts_and_texts_unchanged_for_the_wt32()
{
    PinMap map = presetMap(Preset::Wt32CarrierV1);
    map.preset = Preset::Custom;
    map.rpwm = 18;
    const PinReport report = check(map, facts(BoardId::Wt32Eth01, false));
    TEST_ASSERT_TRUE(issueFor(report, Function::Rpwm)->code == IssueCode::Ethernet);
    TEST_ASSERT_NOT_NULL(strstr(issueFor(report, Function::Rpwm)->text.c_str(), "WT32-ETH01"));
    TEST_ASSERT_EQUAL_UINT64(0, DEVKIT.adc2);
    TEST_ASSERT_EQUAL_UINT64(0, DEVKIT.usb);
    TEST_ASSERT_EQUAL_UINT64(0, DEVKIT.strapsForbidden);
}

void test_invalid_s3_map_holds_the_carrier_motor_pins_as_inputs()
{
    PinMap map = s3Custom();
    map.supply = 15; // not ADC1: invalid
    const BootPins boot = bootPins(map, S3, false);
    TEST_ASSERT_FALSE(boot.valid);
    bool held16 = false, held17 = false, held38 = false;
    for (uint8_t pin : boot.holdAsInputs)
    {
        held16 = held16 || pin == 16;
        held17 = held17 || pin == 17;
        held38 = held38 || pin == 38;
        TEST_ASSERT_FALSE(Facts::has(S3.flash | S3.psram | S3.ethernet | S3.usb | S3.uart, pin));
        TEST_ASSERT_TRUE(Facts::has(S3.exists, pin));
    }
    TEST_ASSERT_TRUE(held16 && held17 && held38);
}

void test_names_parse_and_print()
{
    Preset preset = Preset::Custom;
    TEST_ASSERT_TRUE(parsePreset("s3eth-carrier-v2", preset));
    TEST_ASSERT_TRUE(preset == Preset::S3EthCarrierV2);
    TEST_ASSERT_EQUAL_STRING("s3eth-carrier-v2", presetName(Preset::S3EthCarrierV2));
    BoardId board = BoardId::Esp32Devkit;
    TEST_ASSERT_TRUE(parseBoard("esp32-s3-eth", board));
    TEST_ASSERT_TRUE(board == BoardId::Esp32S3Eth);
    TEST_ASSERT_EQUAL_STRING("esp32-s3-eth", boardName(BoardId::Esp32S3Eth));
    TEST_ASSERT_EQUAL_STRING("Waveshare ESP32-S3-ETH", boardLabel(BoardId::Esp32S3Eth));
    AnalogPreset analog = AnalogPreset::Custom;
    TEST_ASSERT_TRUE(parseAnalogPreset("s3eth-carrier-v2", analog));
    TEST_ASSERT_TRUE(analog == AnalogPreset::S3EthCarrierV2);
}

void test_analog_preset_keeps_the_v11_dividers_with_the_1n5822_offset()
{
    const AnalogConfig a = analogPreset(AnalogPreset::S3EthCarrierV2);
    TEST_ASSERT_EQUAL_UINT32(100000, a.supply.topOhms);
    TEST_ASSERT_EQUAL_UINT32(22000, a.supply.bottomOhms);
    TEST_ASSERT_EQUAL_UINT32(10000, a.hall.topOhms);
    TEST_ASSERT_EQUAL_UINT32(20000, a.currentR.bottomOhms);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.4f, a.supplyTrim.offset);
    TEST_ASSERT_TRUE(isNamed(a.preset));
}

void test_adc2_reads_only_with_the_radio_off()
{
    TEST_ASSERT_TRUE(analogReadableNow(S3.adc2, 15, false));
    TEST_ASSERT_FALSE(analogReadableNow(S3.adc2, 15, true));
    TEST_ASSERT_FALSE(analogReadableNow(S3.adc2, 18, true));
    TEST_ASSERT_TRUE(analogReadableNow(S3.adc2, 1, true)); // ADC1 always
    TEST_ASSERT_TRUE(analogReadableNow(S3.adc2, 2, true));
    TEST_ASSERT_TRUE(analogReadableNow(DEVKIT.adc2, 34, true));
}

void test_supply_start_gate()
{
    TEST_ASSERT_TRUE(Driver::supplyAllowsDrive(11.0f, 11.0f)); // at the minimum: allowed (>=)
    TEST_ASSERT_FALSE(Driver::supplyAllowsDrive(10.99f, 11.0f));
    TEST_ASSERT_FALSE(Driver::supplyAllowsDrive(NAN, 11.0f));
    TEST_ASSERT_FALSE(Driver::supplyAllowsDrive(0.2f, 11.0f)); // 12 V off, the board on USB
    const Driver::Outputs off;
    const Driver::Outputs forward = Driver::outputsFor(Driver::Command::Forward, 200);
    const Driver::Outputs reverse = Driver::outputsFor(Driver::Command::Reverse, 200);
    TEST_ASSERT_FALSE(Driver::anyOn(Driver::supplyGated(forward, off, false)));
    TEST_ASSERT_FALSE(Driver::anyOn(Driver::supplyGated(reverse, off, false)));
    TEST_ASSERT_TRUE(Driver::supplyGated(forward, off, true).rpwm == 200);
    // Once on, a dip is left to the confirmed low-supply fault.
    TEST_ASSERT_TRUE(Driver::supplyGated(forward, forward, false).enable);
    // Off is always allowed.
    TEST_ASSERT_FALSE(Driver::anyOn(Driver::supplyGated(off, forward, false)));
    // A lone PWM duty counts as on.
    Driver::Outputs pwmOnly;
    pwmOnly.lpwm = 1;
    TEST_ASSERT_FALSE(Driver::anyOn(Driver::supplyGated(pwmOnly, off, false)));
}

void test_status_led_codes()
{
    using namespace StatusLed;
    Inputs in;
    in.pinsValid = true;
    in.state = Roof::State::Closed;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Green);
    in.state = Roof::State::Open;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Blue);
    in.state = Roof::State::Opening;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Blue);
    in.state = Roof::State::Closing;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Amber);
    in.state = Roof::State::Stopped;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Amber);
    in.state = Roof::State::Unknown;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Amber);
    in.state = Roof::State::Open;
    in.held = true;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Amber);
    in.state = Roof::State::Error;
    TEST_ASSERT_TRUE(codeFor(in) == Code::RedBlink);
    in.state = Roof::State::Closed;
    in.faultLatched = true;
    TEST_ASSERT_TRUE(codeFor(in) == Code::RedBlink);
    in.pinsValid = false;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Red);
    in.percent = 0;
    TEST_ASSERT_TRUE(codeFor(in) == Code::Off);
}

void test_status_led_colours_are_capped_and_blink()
{
    using namespace StatusLed;
    const Colour green = colourFor(Code::Green, 10, 0);
    TEST_ASSERT_EQUAL(0, green.r);
    TEST_ASSERT_EQUAL(26, green.g); // 255 x 10 %, rounded
    TEST_ASSERT_EQUAL(0, green.b);
    TEST_ASSERT_EQUAL(38, colourFor(Code::Blue, 100, 0).b); // capped at 15 %
    TEST_ASSERT_TRUE(colourFor(Code::Off, 15, 0) == Colour{});
    TEST_ASSERT_TRUE(colourFor(Code::Red, 0, 0) == Colour{});
    TEST_ASSERT_EQUAL(1, colourFor(Code::Amber, 1, 0).g); // a lit channel never rounds to dark
    TEST_ASSERT_EQUAL(26, colourFor(Code::RedBlink, 10, 0).r);
    TEST_ASSERT_TRUE(colourFor(Code::RedBlink, 10, BLINK_HALF_PERIOD_MS) == Colour{});
    TEST_ASSERT_EQUAL(26, colourFor(Code::RedBlink, 10, 2 * BLINK_HALF_PERIOD_MS).r);
    TEST_ASSERT_TRUE(colourFor(Code::Red, 10, BLINK_HALF_PERIOD_MS).r > 0); // solid red doesn't blink
    TEST_ASSERT_EQUAL_STRING("redBlink", codeName(Code::RedBlink));
}

void test_image_layouts_refuse_the_other_board()
{
    TEST_ASSERT_EQUAL_STRING("s3e16", FirmwareImage::layoutOf(0x400000, 0x100000).c_str());
    TEST_ASSERT_EQUAL_STRING("l2", FirmwareImage::layoutOf(0x1C0000, 0x70000).c_str());
    TEST_ASSERT_EQUAL_STRING("other", FirmwareImage::layoutOf(0x400000, 0x70000).c_str());
    const FirmwareImage::Scanner s3 = scanned(FirmwareImage::marker(FirmwareImage::PRODUCT, FirmwareImage::LAYOUT_S3ETH));
    const FirmwareImage::Scanner classic = scanned(FirmwareImage::marker());
    TEST_ASSERT_TRUE(FirmwareImage::check(s3, "s3e16") == FirmwareImage::Verdict::Ok);
    TEST_ASSERT_TRUE(FirmwareImage::check(s3, "l2") == FirmwareImage::Verdict::OtherLayout);
    TEST_ASSERT_TRUE(FirmwareImage::check(classic, "s3e16") == FirmwareImage::Verdict::OtherLayout);
    TEST_ASSERT_TRUE(FirmwareImage::check(classic, "l2") == FirmwareImage::Verdict::Ok);
    // A bench S3 image on a standard S3 board: refused as a bench image.
    const FirmwareImage::Scanner s3Bench =
        scanned(FirmwareImage::marker(FirmwareImage::PRODUCT, FirmwareImage::LAYOUT_S3ETH, FirmwareImage::BUILD_BENCH));
    TEST_ASSERT_TRUE(FirmwareImage::check(s3Bench, "s3e16") == FirmwareImage::Verdict::BenchImage);
}

void test_config_save_checks_the_chip_and_adc2_current_sense()
{
    std::string error;
    const Config s3 = applied(R"({"pins":{"preset":"s3eth-carrier-v2"}})");
    TEST_ASSERT_TRUE(s3.pins.board == BoardId::Esp32S3Eth);
    TEST_ASSERT_TRUE(s3.validatePins(true, &error, false, Chip::Esp32S3));
    TEST_ASSERT_FALSE(s3.validatePins(false, &error, false, Chip::Esp32));
    const Config devkit = applied(R"({"pins":{"preset":"devkit"}})");
    TEST_ASSERT_FALSE(devkit.validatePins(true, &error, false, Chip::Esp32S3));
    // Current sense on ADC2: only in the Ethernet only network mode.
    // Every strict save checks it too (Config::validate), whatever the route.
    const Config base = Config::createDefault();
    TEST_ASSERT_FALSE(Config::fromJson(
                          R"({"pins":{"preset":"s3eth-carrier-v2"},"roof":{"currentSenseEnabled":true,"maxCurrentAmps":4,"currentAmpsPerVolt":1.13}})",
                          &base,
                          &error)
                          .has_value());
    TEST_ASSERT_EQUAL_STRING(adc2SenseText(), error.c_str());
    const Config senseEth = applied(
        R"({"pins":{"preset":"s3eth-carrier-v2"},"network":{"mode":"ethernet"},"roof":{"currentSenseEnabled":true,"maxCurrentAmps":4,"currentAmpsPerVolt":1.13}})");
    TEST_ASSERT_TRUE_MESSAGE(senseEth.validatePins(true, &error, false, Chip::Esp32S3), error.c_str());
    const Config senseOff = applied(R"({"pins":{"preset":"s3eth-carrier-v2"},"network":{"mode":"wifi"}})");
    TEST_ASSERT_TRUE(senseOff.validatePins(true, &error, false, Chip::Esp32S3));
    // A new device (no board chosen) is never refused for it.
    TEST_ASSERT_TRUE(Config::createDefault().validatePins(true, &error, false, Chip::Esp32S3));
}

void test_status_led_setting()
{
    TEST_ASSERT_EQUAL(10, Config::createDefault().ui.statusLedPercent);
    TEST_ASSERT_EQUAL(0, applied(R"({"ui":{"statusLedPercent":0}})").ui.statusLedPercent);
    TEST_ASSERT_EQUAL(15, applied(R"({"ui":{"statusLedPercent":15}})").ui.statusLedPercent);
    const Config base = Config::createDefault();
    std::string error;
    TEST_ASSERT_FALSE(Config::fromJson(R"({"ui":{"statusLedPercent":16}})", &base, &error).has_value());
}

namespace
{
    // The presets' and boards' names in a pins document for `chip`.
    std::string listed(Chip chip)
    {
        ConfigPins::PinsView view;
        view.chip = chip;
        DynamicJsonDocument doc(ConfigPins::PINS_DOCUMENT_BYTES);
        ConfigPins::writePinsDocument(doc.to<JsonObject>(), view);
        TEST_ASSERT_FALSE(doc.overflowed());
        std::string names = std::string(doc["chip"].as<const char *>()) + ":";
        for (JsonObjectConst p : doc["presets"].as<JsonArrayConst>())
            names += std::string(p["preset"].as<const char *>()) + ",";
        for (JsonObjectConst b : doc["boards"].as<JsonArrayConst>())
            names += std::string(b["board"].as<const char *>()) + "(" + std::to_string(b["ethernet"].size()) + "),";
        for (JsonObjectConst a : doc["analogPresets"].as<JsonArrayConst>())
            names += std::string(a["preset"].as<const char *>()) + ",";
        return names;
    }
} // namespace

void test_pins_document_lists_only_the_chips_boards_and_presets()
{
    TEST_ASSERT_EQUAL_STRING("esp32s3:s3eth-carrier-v2,esp32-s3-eth(6),s3eth-carrier-v2,", listed(Chip::Esp32S3).c_str());
    TEST_ASSERT_EQUAL_STRING(
        "esp32:devkit,wt32-carrier-v1,esp32-devkit(0),wt32-eth01(10),devkit-bench,wt32-carrier-v1.1,", listed(Chip::Esp32).c_str());
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_preset_pins_match_the_carrier_v2_pin_map);
    RUN_TEST(test_preset_is_valid_on_the_s3_with_only_adc2_warnings);
    RUN_TEST(test_chip_check_refuses_the_other_boards_both_ways);
    RUN_TEST(test_s3_reserved_pins_are_refused);
    RUN_TEST(test_s3_analog_rules);
    RUN_TEST(test_no_wt32_probe_pins_on_the_s3);
    RUN_TEST(test_classic_facts_and_texts_unchanged_for_the_wt32);
    RUN_TEST(test_invalid_s3_map_holds_the_carrier_motor_pins_as_inputs);
    RUN_TEST(test_names_parse_and_print);
    RUN_TEST(test_analog_preset_keeps_the_v11_dividers_with_the_1n5822_offset);
    RUN_TEST(test_adc2_reads_only_with_the_radio_off);
    RUN_TEST(test_supply_start_gate);
    RUN_TEST(test_status_led_codes);
    RUN_TEST(test_status_led_colours_are_capped_and_blink);
    RUN_TEST(test_image_layouts_refuse_the_other_board);
    RUN_TEST(test_config_save_checks_the_chip_and_adc2_current_sense);
    RUN_TEST(test_status_led_setting);
    RUN_TEST(test_pins_document_lists_only_the_chips_boards_and_presets);
    return UNITY_END();
}
