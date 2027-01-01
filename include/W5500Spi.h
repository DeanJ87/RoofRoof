#pragma once

// The ESP32-S3-ETH's W5500 SPI access for ESP-IDF's W5500 driver (spec 054):
// the same frames as the driver's own SPI code, through its hooks
// (eth_spi_custom_driver_config_t). A frame lwIP placed in PSRAM is copied
// into internal DMA-capable memory before the SPI DMA sends it, and the
// transfers are counted.

#include "BuildTarget.h"

#if ROOFROOF_S3ETH
#include <cstdint>
#include <driver/spi_master.h>
#include <esp_eth_mac_spi.h>

namespace SQM
{
    namespace W5500Spi
    {
        // The driver hooks for `device` on `host` (the bus already initialised).
        eth_spi_custom_driver_config_t hooks(spi_host_device_t host, const spi_device_interface_config_t &device);

        struct Counters
        {
            uint32_t reads = 0;
            uint32_t writes = 0;
            uint32_t errors = 0;
            uint32_t bounced = 0; // writes copied out of PSRAM first
        };
        Counters counters();
    } // namespace W5500Spi
} // namespace SQM
#endif
