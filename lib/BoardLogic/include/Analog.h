#pragma once

// The analog front end as settings (spec 023, owner requirement "Advanced"):
// each analog input's divider and an optional trim, with presets per board,
// and the warnings when a divider could put more than 3.3 V on an ADC pin.
// The Hall thresholds are raw ADC counts, so a Hall divider changes nothing
// the motion logic compares; it is checked for the pin's voltage only.

#include <cstdint>
#include <string>
#include <vector>

namespace SQM
{
    namespace Board
    {
        enum class AnalogPreset : uint8_t
        {
            DevkitBench = 0,    // the DevKit bench wiring (the values before this setting)
            Wt32CarrierV11 = 1, // the WT32 carrier v1.1: its supply sense sits after a reverse-polarity diode
            Custom = 2,
            S3EthCarrierV2 = 3, // the ESP32-S3-ETH carrier v2.0: v1.1's dividers, a 1N5822 before the supply divider
        };

        struct Divider
        {
            uint32_t topOhms = 10000;
            uint32_t bottomOhms = 20000;
            // Input volts per pin volt; 0 when the divider can't be used.
            float ratio() const;
        };

        // value = (pin volts x divider ratio) x gain + offset, in the input's
        // own unit (volts for the supply, amps for current sense).
        struct Trim
        {
            float gain = 1.0f;
            float offset = 0.0f;
        };

        struct AnalogConfig
        {
            AnalogPreset preset = AnalogPreset::DevkitBench;
            Divider supply{100000, 22000};
            Trim supplyTrim; // offset in volts (e.g. a diode drop, +0.3 V)
            Divider hall{10000, 20000};
            Divider currentR{10000, 20000};
            Trim currentRTrim; // offset in amps
            Divider currentL{10000, 20000};
            Trim currentLTrim;

            bool operator==(const AnalogConfig &other) const;
            bool operator!=(const AnalogConfig &other) const { return !(*this == other); }
        };

        AnalogConfig analogPreset(AnalogPreset preset);
        constexpr bool isNamed(AnalogPreset preset)
        {
            return preset != AnalogPreset::Custom;
        }
        constexpr size_t ANALOG_PRESET_COUNT = 4;
        const char *analogPresetName(AnalogPreset preset);
        bool parseAnalogPreset(const std::string &name, AnalogPreset &out);

        // The ranges a value must be in (errors). A trim corrects a part's
        // tolerance, never the scaling: the gain stays within -20 %/+25 %.
        constexpr uint32_t MIN_RESISTOR_OHMS = 100;
        constexpr uint32_t MAX_RESISTOR_OHMS = 10000000;
        constexpr float MIN_GAIN = 0.8f;
        constexpr float MAX_GAIN = 1.25f;
        constexpr float MAX_SUPPLY_OFFSET_VOLTS = 1.0f;
        // Roof::MIN_CURRENT_READING_AMPS's size: an idle input (0 V at the pin)
        // must still read as readable (static_assert in RoofSettings.cpp).
        constexpr float MAX_CURRENT_OFFSET_AMPS = 0.5f;
        // The most the supply trim may raise a reading at the low-supply limit,
        // so it can't hide a real under-voltage by more than this.
        constexpr float MAX_SUPPLY_TRIM_RAISE_VOLTS = 1.0f;
        // The highest pin voltage taken as readable at 11 dB: below the ESP32's
        // typical ~3.1 V, since the full scale varies by chip and bends at the top.
        constexpr float ADC_FULL_SCALE_VOLTS = 2.9f;
        // A named preset's values are compared within this (JSON round trips).
        constexpr float PRESET_TOLERANCE = 0.0001f;
        // The most each sensor puts out (warnings above 3.3 V at the pin): a
        // 12 V system's supply at its highest, the SS49E on 5 V, the BTS7960's IS.
        constexpr float SUPPLY_MAX_VOLTS_IN = 15.0f;
        constexpr float HALL_MAX_VOLTS_IN = 4.2f;
        constexpr float IS_MAX_VOLTS_IN = 5.0f;
        constexpr float ADC_SAFE_VOLTS = 3.3f;

        struct AnalogIssue
        {
            std::string input; // "supply", "hall", "currentR", "currentL"
            bool error = true;
            std::string text;
        };
        // What the roof's gates compare the scaled readings with (RoofConfig's
        // values): a trim must never stop over-current or a low supply tripping.
        struct AnalogGates
        {
            bool currentSense = false;
            float maxCurrentAmps = 10.0f;
            float ampsPerVolt = 8.5f;
            float minRunningAmps = 0.0f;
            float minSupplyVolts = 11.0f;
            // The lowest duty a move drives at: the reading is scaled back by the
            // duty (RoofIo::runningAmps), so an offset weighs 100 / this much more.
            float slowDutyPercent = 40.0f;
        };
        std::vector<AnalogIssue> checkAnalog(const AnalogConfig &analog, const AnalogGates &gates);

        // A number as "%.<places>f" shows it (places 0-3), without the C
        // library's float formatting: that mallocs (newlib's _dtoa_r) and the
        // analog checks run deep in every settings save (fix 041).
        struct FixedText
        {
            char text[32];
            const char *str() const { return text; }
        };
        FixedText fixedText(double value, int places);
        // The highest current a sense input can report at full duty: the lower of
        // the ADC's full scale and the IS output's own top (IS_MAX_VOLTS_IN), scaled.
        float highestSenseAmps(const Divider &divider, const Trim &trim, float ampsPerVolt);

        // The scaled readings. NaN in, NaN out; NaN (unreadable) for a divider that can't be used.
        float scaledSupplyVolts(float pinMillivolts, const AnalogConfig &analog);
        float scaledSenseAmps(float pinMillivolts, const Divider &divider, const Trim &trim, float ampsPerVolt);

        // The supply gain for `edited` that makes `nowVolts` (the device's reading,
        // scaled with the `saved` setup it runs) read as `measuredVolts`, keeping
        // the edited offset; 0 when it can't be worked out.
        float calibratedSupplyGain(const AnalogConfig &saved, const AnalogConfig &edited, float nowVolts, float measuredVolts);
    } // namespace Board
} // namespace SQM
