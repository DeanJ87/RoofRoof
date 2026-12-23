#pragma once

// The partition layout and build this image is for (SQMeter spec 027). Both go
// into the image marker (src/FirmwareMarker.cpp), so an upload only installs an
// image built for this device's partition table. Two targets (spec 054): the
// classic ESP32 (DevKit, WT32-ETH01: 4 MB, layout "l2") and the Waveshare
// ESP32-S3-ETH (16 MB, layout "s3e16", env esp32s3eth). An image for one has
// the other's layout, so OTA refuses it on the other board.

#include <sdkconfig.h>

#ifndef ROOFROOF_S3ETH
#define ROOFROOF_S3ETH 0
#endif

#if ROOFROOF_S3ETH
#if !CONFIG_IDF_TARGET_ESP32S3
#error "ROOFROOF_S3ETH needs the ESP32-S3 target (env esp32s3eth)"
#endif
#define SQM_LAYOUT_ID "s3e16"
#else
#if !CONFIG_IDF_TARGET_ESP32
#error "The standard build is for the classic ESP32 (env esp32dev)"
#endif
#define SQM_LAYOUT_ID "l2"
#endif

#include <esp_heap_caps.h>

#include "PinMap.h"

namespace SQM
{
    namespace BuildTarget
    {
        constexpr bool S3ETH = ROOFROOF_S3ETH != 0;
        // The chip the pin rules check boards against.
        constexpr Board::Chip CHIP = S3ETH ? Board::Chip::Esp32S3 : Board::Chip::Esp32;
    } // namespace BuildTarget

    // The heap the memory guards measure. On the ESP32-S3-ETH the byte-addressable
    // heap includes its 8 MB of PSRAM, but mbedTLS, lwIP and every allocation under
    // 4 KB use internal RAM, so a guard counting PSRAM would always pass: there it
    // is internal RAM only. On the classic ESP32 it is the byte-addressable heap, as before.
    constexpr uint32_t HEAP_CAPS = BuildTarget::S3ETH ? (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : MALLOC_CAP_8BIT;
} // namespace SQM
