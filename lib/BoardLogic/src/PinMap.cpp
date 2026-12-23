#include "PinMap.h"

namespace SQM
{
    namespace Board
    {
        namespace
        {
            constexpr const char *PRESET_NAMES[] = {"devkit", "wt32-carrier-v1", "custom", "unset", "s3eth-carrier-v2"};
            constexpr size_t PRESET_COUNT = 5;
            constexpr const char *BOARD_NAMES[] = {"esp32-devkit", "wt32-eth01", "esp32-s3-eth"};
            constexpr const char *FUNCTION_NAMES[] = {"rpwm", "lpwm", "enable", "currentR", "currentL", "supply", "hall", "parkA", "parkB"};
            constexpr const char *FUNCTION_LABELS[] = {
                "RPWM", "LPWM", "EN", "R_IS", "L_IS", "Supply sense", "Hall sensor", "Park switch A", "Park switch B"};

            uint8_t *slot(PinMap &map, Function function)
            {
                switch (function)
                {
                case Function::Rpwm:
                    return &map.rpwm;
                case Function::Lpwm:
                    return &map.lpwm;
                case Function::Enable:
                    return &map.enable;
                case Function::CurrentR:
                    return &map.currentR;
                case Function::CurrentL:
                    return &map.currentL;
                case Function::Supply:
                    return &map.supply;
                case Function::Hall:
                    return &map.hall;
                case Function::ParkA:
                    return &map.parkA;
                case Function::ParkB:
                    return &map.parkB;
                default:
                    return nullptr;
                }
            }

            // Classic ESP32 (datasheet, research R2).
            // 37 and 38 aren't brought out on the modules RoofRoof uses (WROOM/WROVER, WT32-ETH01).
            constexpr uint64_t ESP32_EXISTS = gpioRange(0, 19) | gpioRange(21, 23) | gpioRange(25, 27) | gpioRange(32, 36) | gpioBit(39);
            constexpr uint64_t ESP32_FLASH = gpioRange(6, 11);
            constexpr uint64_t ESP32_PSRAM = gpioBit(16) | gpioBit(17);
            constexpr uint64_t ESP32_UART0 = gpioBit(1) | gpioBit(3);
            constexpr uint64_t ESP32_INPUT_ONLY = gpioRange(34, 39);
            constexpr uint64_t ESP32_ADC1 = gpioRange(32, 39);
            constexpr uint64_t ESP32_STRAPS = gpioBit(0) | gpioBit(2) | gpioBit(5) | gpioBit(12) | gpioBit(15);
            constexpr uint64_t ESP32_BOOT_PULSES = gpioBit(5) | gpioBit(14) | gpioBit(15);
            // WT32-ETH01 (research R2): the RMII, MDIO/MDC, clock and oscillator pins, and its header.
            constexpr uint64_t WT32_ETHERNET = gpioBit(0) | gpioBit(16) | gpioBit(18) | gpioBit(19) | gpioRange(21, 23) | gpioRange(25, 27);
            constexpr uint64_t WT32_HEADER = gpioBit(2) | gpioBit(4) | gpioBit(5) | gpioBit(12) | gpioBit(14) | gpioBit(15) | gpioBit(17) |
                                             gpioBit(32) | gpioBit(33) | gpioBit(35) | gpioBit(36) | gpioBit(39);

            // ESP32-S3 (datasheet) and the Waveshare ESP32-S3-ETH (schematic, spec 054): 26-32 the
            // flash, 33-37 the S3R8's octal PSRAM, 19/20 USB, 43/44 UART0, 9-14 the W5500, 4-7 the
            // TF slot, 8 the camera power switch, 21 the module's RGB LED.
            constexpr uint64_t S3_EXISTS = gpioRange(0, 21) | gpioRange(26, 48);
            constexpr uint64_t S3_FLASH = gpioRange(26, 32);
            constexpr uint64_t S3_PSRAM = gpioRange(33, 37);
            constexpr uint64_t S3_UART0 = gpioBit(43) | gpioBit(44);
            constexpr uint64_t S3_USB = gpioBit(19) | gpioBit(20);
            constexpr uint64_t S3_ADC1 = gpioRange(1, 10);
            constexpr uint64_t S3_ADC2 = gpioRange(11, 20);
            constexpr uint64_t S3_STRAPS = gpioBit(0) | gpioBit(3) | gpioBit(45) | gpioBit(46);
            constexpr uint64_t S3ETH_ETHERNET = gpioRange(9, 14);
            constexpr uint64_t S3ETH_ON_BOARD = gpioRange(4, 8) | gpioBit(21);
            constexpr uint64_t S3ETH_HEADER = gpioRange(0, 3) | gpioRange(15, 21) | gpioRange(33, 48);

            void classicFacts(Facts &f)
            {
                f.exists = ESP32_EXISTS;
                f.flash = ESP32_FLASH;
                // On every board: this build can't tell a WROVER's PSRAM from free pins
                // (psramFound() needs CONFIG_SPIRAM), so 16 and 17 are never a roof function.
                f.psram = ESP32_PSRAM;
                f.uart = ESP32_UART0;
                f.inputOnly = ESP32_INPUT_ONLY;
                f.adc1 = ESP32_ADC1;
                f.straps = ESP32_STRAPS;
                f.bootPulses = ESP32_BOOT_PULSES;
                // The WT32-ETH01 probe's pins (GPIO0 clock, 16 power, 18 MDIO, 23 MDC) on every
                // board: a new or unreadable device probes them before it knows its wiring.
                f.probe = gpioBit(ETH_CLOCK) | gpioBit(ETH_POWER) | gpioBit(ETH_MDIO) | gpioBit(ETH_MDC);
                if (f.board == BoardId::Wt32Eth01)
                {
                    f.ethernet = WT32_ETHERNET;
                    f.header = WT32_HEADER;
                }
            }

            // No WT32-ETH01 probe on the S3: it would drive GPIO16 (RPWM) and 18 (L_IS).
            void s3EthFacts(Facts &f)
            {
                f.exists = S3_EXISTS;
                f.flash = S3_FLASH;
                f.psram = S3_PSRAM;
                f.octalPsram = true;
                f.uart = S3_UART0;
                f.usb = S3_USB;
                f.adc1 = S3_ADC1;
                f.adc2 = S3_ADC2;
                f.straps = S3_STRAPS;
                f.strapsForbidden = S3_STRAPS;
                f.ethernet = S3ETH_ETHERNET;
                f.onBoard = S3ETH_ON_BOARD;
                f.header = S3ETH_HEADER;
            }
        } // namespace

        uint8_t PinMap::pin(Function function) const
        {
            uint8_t *where = slot(const_cast<PinMap &>(*this), function);
            return where != nullptr ? *where : 255;
        }

        void PinMap::setPin(Function function, uint8_t gpio)
        {
            uint8_t *where = slot(*this, function);
            if (where != nullptr)
                *where = gpio;
        }

        bool PinMap::samePins(const PinMap &other) const
        {
            if (board != other.board)
                return false;
            for (size_t i = 0; i < FUNCTION_COUNT; ++i)
                if (pin(static_cast<Function>(i)) != other.pin(static_cast<Function>(i)))
                    return false;
            return true;
        }

        PinMap presetMap(Preset preset)
        {
            PinMap map; // the DevKit's
            map.preset = preset;
            if (preset == Preset::S3EthCarrierV2)
            {
                // PINMAP.md of the carrier v2.0: 1.5 kOhm pull-ups on the park inputs (the internal ones stay on too).
                map.board = BoardId::Esp32S3Eth;
                map.rpwm = 16;
                map.lpwm = 38;
                map.enable = 17;   // 10 kOhm pull-down at the buffer input, 15 kOhm on the IBT-2 side
                map.currentR = 15; // ADC2: read only while the WiFi radio is off
                map.currentL = 18;
                map.supply = 1;
                map.hall = 2;
                map.parkA = 39;
                map.parkB = 40;
                return map;
            }
            if (preset != Preset::Wt32CarrierV1)
                return map;
            map.board = BoardId::Wt32Eth01;
            map.rpwm = 14;
            map.lpwm = 15;
            map.enable = 4; // 10 kOhm pull-down on the carrier
            map.currentR = 35;
            map.currentL = 32;
            map.supply = 36;
            map.hall = 39;
            map.parkA = 33;
            map.parkB = 5;
            return map;
        }

        BoardId presetBoard(Preset preset)
        {
            return presetMap(preset).board;
        }

        const char *presetName(Preset preset)
        {
            const auto index = static_cast<size_t>(preset);
            return index < PRESET_COUNT ? PRESET_NAMES[index] : "unset";
        }

        bool parsePreset(const std::string &name, Preset &out)
        {
            for (size_t i = 0; i < PRESET_COUNT; ++i)
                if (name == PRESET_NAMES[i])
                {
                    out = static_cast<Preset>(i);
                    return true;
                }
            return false;
        }

        const char *boardName(BoardId board)
        {
            const auto index = static_cast<size_t>(board);
            return index < BOARD_COUNT ? BOARD_NAMES[index] : BOARD_NAMES[0];
        }

        bool parseBoard(const std::string &name, BoardId &out)
        {
            for (size_t i = 0; i < BOARD_COUNT; ++i)
                if (name == BOARD_NAMES[i])
                {
                    out = static_cast<BoardId>(i);
                    return true;
                }
            return false;
        }

        const char *functionName(Function function)
        {
            const auto index = static_cast<size_t>(function);
            return index < FUNCTION_COUNT ? FUNCTION_NAMES[index] : "";
        }

        const char *functionLabel(Function function)
        {
            const auto index = static_cast<size_t>(function);
            return index < FUNCTION_COUNT ? FUNCTION_LABELS[index] : "";
        }

        const char *presetLabel(Preset preset)
        {
            switch (preset)
            {
            case Preset::Devkit:
                return "ESP32 DevKit";
            case Preset::Wt32CarrierV1:
                return "WT32-ETH01 + RoofRoof carrier v1";
            case Preset::S3EthCarrierV2:
                return "ESP32-S3-ETH + RoofRoof carrier v2.0";
            case Preset::Unset:
                return "No board chosen";
            default:
                return "Custom";
            }
        }

        const char *boardLabel(BoardId board)
        {
            return board == BoardId::Wt32Eth01 ? "WT32-ETH01" : board == BoardId::Esp32S3Eth ? "Waveshare ESP32-S3-ETH" : "ESP32 DevKit";
        }

        Facts facts(BoardId board, bool psram, Chip chip)
        {
            (void)psram;
            Facts f;
            f.board = board;
            f.chip = chip;
            if (boardChip(board) == Chip::Esp32S3)
                s3EthFacts(f);
            else
                classicFacts(f);
            return f;
        }
    } // namespace Board
} // namespace SQM
