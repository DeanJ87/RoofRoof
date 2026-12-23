# Research: The ESP32-S3-ETH on the Carrier v2.0

## R1 The module's pins

From the Waveshare schematic (2024-12-21) and its GPIO table, as `pcb-s3eth/PINMAP.md` records them:
W5500 on GPIO9-14 (RST 9, INT 10, MOSI 11, MISO 12, SCLK 13, CS 14); TF slot 4-7, camera power 8,
the module's RGB LED 21; USB 19/20; UART0 43/44; straps 0, 3, 45, 46; flash 26-32, octal PSRAM
33-37. ADC1 is GPIO1-10, ADC2 GPIO11-20. Only GPIO1, 2, 3 of ADC1 reach the header. The S3 has no
input-only pins. The carrier v2.0's map: RPWM 16, LPWM 38, EN 17, R_IS 15, L_IS 18, supply 1, Hall 2,
park A 39, park B 40, AUX 41, status LED 42.

## R2 Toolchain

pioarduino 55.03.312 (Arduino-ESP32 3.3.12, ESP-IDF 5.5.5) builds the S3 with the same hybrid
`custom_sdkconfig`; `scripts/check_sdkconfig.py` confirms every option applied (56). The board
esp32-s3-devkitc1-n16r8 with `memory_type = qio_opi` gives `CONFIG_SPIRAM=y`, octal mode, malloc
from PSRAM above 4 KB (`SPIRAM_MALLOC_ALWAYSINTERNAL=4096`), and `SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y`.
`CONFIG_ETH_SPI_ETHERNET_W5500=y` is on by default. mbedTLS allocates internally
(`MBEDTLS_INTERNAL_MEM_ALLOC`): unchanged, so the TLS floor must measure internal RAM (R5).

## R3 The W5500 and PSRAM

ESP-IDF's W5500 MAC writes a frame to the chip with one SPI transaction from the buffer lwIP hands
it. With `SPIRAM_TRY_ALLOCATE_WIFI_LWIP` that buffer can be in PSRAM, which the GPSPI DMA can't
read. The driver's `custom_spi_driver` hooks let the firmware do the SPI itself: a write longer than
4 bytes from non-internal memory is copied into a 1,600 B `MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL`
buffer under the same lock. SCLK 13 and MISO 12 aren't SPI2's IO_MUX pins, so the bus runs through
the GPIO matrix; `input_delay_ns = 20` as Arduino's ETH class sets for the W5500.

## R4 Bring-up on the bench (2026-12-23)

The first bench build had a 100 Mb/s link but no DHCP address. Diagnostics (since removed) showed
every frame handed to the chip arrived intact in its TX buffer, SEND_OK for each, SPI healthy and
frames received, but no frame addressed to the device. A dump of the received frames found only
802.1Q-tagged frames (ethertype 8100) from the gateway and Realtek RRCP (8899) from a managed
switch: the test port carried only tagged VLAN traffic, so the untagged DHCP request was never
answered. The driver path was fine. Kept: the input delay, the PSRAM bounce, the Ethernet lines in
the boot log, and a once-a-minute no-address line with the frame counts; the troubleshooting page
names the tagged-only port.

## R5 Heap accounting on the S3

`ESP.getFreeHeap()` and friends are internal-only on Arduino 3.x, but the firmware's guards use
`heap_caps_*(MALLOC_CAP_8BIT)`, which includes PSRAM on the S3: a TLS floor of 45 KB would always
pass with 8 MB of PSRAM free while mbedTLS (internal) fails. `SQM::HEAP_CAPS` is
`MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT` on the S3 and `MALLOC_CAP_8BIT` on the classic build, so the
classic image's guards are unchanged.

## R6 ADC2 and WiFi

On the S3 the WiFi driver takes ADC2; a oneshot read on ADC2 can fail or return stale data while
the radio runs. The firmware checks `esp_wifi_get_mode` before and after an ADC2 read and returns
unreadable if the radio is on. In the Ethernet only network mode the radio stays off
(`WiFiManager`, spec 023's network plan), so ADC2 reads normally.

## R7 Current-sense scale

A common IBT-2 has 10 kΩ IS resistors; with the carrier's 30 kΩ divider the IS load is 7.5 kΩ, so
with k_ILIS about 8,500 the IS output is about 0.88 V/A (1.13 A/V), saturating near 5 A. With
R27/R28 (1 kΩ) fitted: about 0.10 V/A (9.6 A/V). The global default 8.5 A/V assumed a 1 kΩ IS
resistor; it stays (assumption 6) and the docs give the carrier's values.

## R8 The status LED

`rgbLedWrite(pin, r, g, b)` (Arduino-ESP32 3.x, RMT) drives one WS2812 with the GRB order handled by
the core. Through U2's fourth gate at 5 V; the gate's input pull-down keeps the LED dark in reset.

## R9 The W5500's INT line or polling

ESP-IDF's W5500 driver takes either its INT line or a poll timer. During bring-up polling (10 ms)
replaced INT while the missing address was unexplained; once R4 found the cause, INT was never shown
at fault, so it is used: a frame wakes the driver's task at once, with no SPI read every 10 ms on the
bus lock, and the driver still checks the line once a second in case an edge was missed. The
handler is ESP-IDF's (`IRAM_ATTR`, one task notification). The GPIO ISR service is installed
without `ESP_INTR_FLAG_IRAM`, so while the flash cache is off (a settings or LittleFS write) the
interrupt is masked and taken afterwards, never run from flash. Spec 029's audit
(`tools/firmware/test_isr_audit.py`) lists it as its one allowed entry, with that reason.
