#include "PinText.h"

#include <cstdio>

namespace SQM
{
    namespace Board
    {
        namespace
        {
            template <typename... Args> std::string format(const char *pattern, Args... args)
            {
                char buffer[200];
                std::snprintf(buffer, sizeof(buffer), pattern, args...);
                return buffer;
            }

            bool s3Text(IssueCode code, const char *what, unsigned pin, std::string &text);
            std::string otherErrorText(const Issue &issue, const char *what, unsigned pin);

            std::string errorText(const Issue &issue, const char *what, unsigned pin)
            {
                std::string s3;
                if (s3Text(issue.code, what, pin, s3))
                    return s3;
                switch (issue.code)
                {
                case IssueCode::Missing:
                    return format("%s on GPIO%u: the ESP32 has no GPIO%u", what, pin, pin);
                case IssueCode::Flash:
                    return format("%s on GPIO%u: GPIO%u is a flash pin", what, pin, pin);
                case IssueCode::Psram:
                    return format("%s on GPIO%u: GPIO%u is used by the PSRAM on WROVER modules", what, pin, pin);
                case IssueCode::Uart:
                    return format("%s on GPIO%u: GPIO%u is the serial port used for the log and USB flashing", what, pin, pin);
                case IssueCode::Ethernet:
                    return format("%s on GPIO%u: GPIO%u is used by the WT32-ETH01's Ethernet", what, pin, pin);
                case IssueCode::Probe:
                    return format("%s on GPIO%u: GPIO%u is used to look for a WT32-ETH01 at start-up", what, pin, pin);
                case IssueCode::Header:
                    return format("%s on GPIO%u: the WT32-ETH01's header doesn't bring out GPIO%u", what, pin, pin);
                case IssueCode::InputOnly:
                    return format("%s on GPIO%u: GPIO%u is input only and can't drive an output", what, pin, pin);
                case IssueCode::NotAdc1:
                    return format(
                        "%s on GPIO%u: an analog input must be on ADC1 (GPIO32-39), ADC2 can't be read while WiFi is on", what, pin);
                case IssueCode::NoPullup:
                    return format("%s on GPIO%u: GPIO%u has no internal pull-up, so an open switch would float", what, pin, pin);
                case IssueCode::Shared:
                    return format("%s on GPIO%u: GPIO%u is already %s", what, pin, pin, functionLabel(issue.other));
                default:
                    return otherErrorText(issue, what, pin);
                }
            }

            // The ESP32-S3-ETH's wording for the reasons both chips share (spec 054): the
            // pins tell the chips apart (the classic ESP32's PSRAM, Ethernet and header pins are lower).
            bool s3Text(IssueCode code, const char *what, unsigned pin, std::string &text)
            {
                if (code == IssueCode::Psram && pin >= 33)
                    text = format("%s on GPIO%u: GPIO%u is used by the ESP32-S3R8's octal PSRAM", what, pin, pin);
                else if (code == IssueCode::Ethernet && pin >= 9 && pin <= 14)
                    text = format("%s on GPIO%u: GPIO%u is used by the ESP32-S3-ETH's Ethernet (W5500)", what, pin, pin);
                else if (code == IssueCode::Header && pin > 39)
                    text = format("%s on GPIO%u: the ESP32-S3-ETH's header doesn't bring out GPIO%u", what, pin, pin);
                else
                    return false;
                return true;
            }

            // The ESP32-S3's own rules (spec 054), and the rest.
            std::string otherErrorText(const Issue &issue, const char *what, unsigned pin)
            {
                switch (issue.code)
                {
                case IssueCode::Usb:
                    return format("%s on GPIO%u: GPIO%u is the ESP32-S3's USB port, used for flashing and the log", what, pin, pin);
                case IssueCode::OnBoard:
                    return format(
                        "%s on GPIO%u: GPIO%u is wired on the ESP32-S3-ETH module (its TF slot, camera power or RGB LED)", what, pin, pin);
                case IssueCode::StrapS3:
                    return format("%s on GPIO%u: GPIO%u is a strapping pin of the ESP32-S3 (0, 3, 45, 46)", what, pin, pin);
                case IssueCode::NotAdc1S3:
                    return format(
                        "%s on GPIO%u: an analog input must be on ADC1 (GPIO1-10); only current sense may use ADC2 (GPIO11-20)", what, pin);
                case IssueCode::EnStrap:
                    return format(
                        "EN on GPIO%u: EN can't be on a strapping pin or one the chip drives while it starts (0, 2, 5, 12, 14, 15)", pin);
                default:
                    return format("%s on GPIO%u: this preset's pins are fixed; choose Custom to change one", what, pin);
                }
            }

            std::string warningText(const char *what, unsigned pin, IssueCode code)
            {
                switch (code)
                {
                case IssueCode::Adc2:
                    return format(
                        "%s on GPIO%u: ADC2 reads nothing while the WiFi radio is on; with current sense on, use the Ethernet only "
                        "network mode",
                        what,
                        pin);
                case IssueCode::Strap0:
                    return format(
                        "%s on GPIO%u: a strapping pin; held low at reset (a closed switch), the board starts in its download mode instead "
                        "of the firmware",
                        what,
                        pin);
                case IssueCode::Strap2:
                    return format(
                        "%s on GPIO%u: a strapping pin; it must be low or floating for USB flashing, a normal start ignores it", what, pin);
                case IssueCode::Strap5:
                    return format(
                        "%s on GPIO%u: a strapping pin (SDIO timing, unused here) that pulses while the chip starts; fine for a switch "
                        "input, or a PWM input while EN is held low",
                        what,
                        pin);
                case IssueCode::Strap12:
                    return format(
                        "%s on GPIO%u: a strapping pin that sets the flash voltage; held high at reset, a 3.3 V flash module won't start",
                        what,
                        pin);
                default:
                    return format(
                        "%s on GPIO%u: a strapping pin (low at reset only silences the boot log) that pulses while the chip starts; fine "
                        "for a switch input, or a PWM input while EN is held low by its pull-down",
                        what,
                        pin);
                }
            }
        } // namespace

        std::string issueText(const Issue &issue)
        {
            if (issue.function == Function::None && issue.code == IssueCode::BoardDetected)
                return boardDetectedText();
            if (issue.function == Function::None && issue.code == IssueCode::WrongChip)
                return wrongChipText();
            if (issue.function == Function::None)
                return presetBoardText();
            const char *what = functionLabel(issue.function);
            const unsigned pin = issue.pin;
            return issue.error ? errorText(issue, what, pin) : warningText(what, pin, issue.code);
        }

        std::string boardDetectedText()
        {
            return "This board is a WT32-ETH01 (its Ethernet answered): choose a WT32-ETH01 board";
        }

        std::string wrongChipText()
        {
            return "This board has another chip than this firmware is built for (ESP32 or ESP32-S3): choose this device's board";
        }

        std::string presetBoardText()
        {
            return "This preset is for another board; choose Custom to change the board";
        }

        std::string unsetText()
        {
            return "No board chosen yet: choose the board and its pins";
        }

        std::string unreadableText()
        {
            return "The saved pin setup couldn't be read";
        }
    } // namespace Board
} // namespace SQM
