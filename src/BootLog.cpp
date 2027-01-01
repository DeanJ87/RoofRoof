#include "BootLog.h"

#include <Arduino.h>

#include "EthernetLink.h"
#include "FirmwareMarker.h"
#include "Logger.h"
#include "NetState.h"

namespace SQM
{
    namespace BootLog
    {
        void chip()
        {
            Logger::info("Main", "ESP32 Chip: %s Rev %d", ESP.getChipModel(), ESP.getChipRevision());
            Logger::info("Main", "Flash: %d bytes", ESP.getFlashChipSize());
            if (ESP.getPsramSize() > 0) // the ESP32-S3-ETH's 8 MB
                Logger::info(
                    "Main",
                    "PSRAM: %u bytes, %u free",
                    static_cast<unsigned>(ESP.getPsramSize()),
                    static_cast<unsigned>(ESP.getFreePsram()));
            Logger::info("Main", "Firmware %s partitions %s", FirmwareMarker::fields(), FirmwareMarker::layout().c_str());
        }

        void addresses(const std::string &wifiIp, const std::string &wifiMac)
        {
            if (EthernetLink::present())
            {
                // The wired board's interface (an address comes later, by DHCP).
                Logger::info("Main", "Ethernet IP Address: %s", EthernetLink::hasAddress() ? EthernetLink::ipText().c_str() : "none yet");
                Logger::info("Main", "Ethernet MAC Address: %s", EthernetLink::macText().c_str());
            }
            if (NetState::ethernetOnly())
                return;
            Logger::info("Main", "IP Address: %s", wifiIp.c_str());
            Logger::info("Main", "MAC Address: %s", wifiMac.c_str());
        }
    } // namespace BootLog
} // namespace SQM
