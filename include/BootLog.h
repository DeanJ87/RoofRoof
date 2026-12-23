#pragma once

#include <string>

// The start-up log's hardware and network lines (main.cpp's setup).
namespace SQM
{
    namespace BootLog
    {
        // The chip, its flash and PSRAM (spec 054), the image's marker and the partition layout.
        void chip();
        // The addresses at the end of start-up: Ethernet's when it is in use, WiFi's unless Ethernet only.
        void addresses(const std::string &wifiIp, const std::string &wifiMac);
    } // namespace BootLog
} // namespace SQM
