#include "EthernetLink.h"

#include <Arduino.h>
#include <Network.h>
#include <atomic>
#include <esp_eth.h>
#include <esp_event.h>
#include <esp_netif.h>
#if ROOFROOF_S3ETH
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <cstdarg>
#include <esp_log.h>
#include <esp_mac.h>

#include "BenchMode.h"
#include "W5500Spi.h"
#endif

#include "BuildTarget.h"
#include "Logger.h"
#include "NetState.h"
#include "PinMap.h"
#include "PinSetup.h"

// ESP-IDF's own driver rather than Arduino's ETH class: only the LAN87xx PHY
// and the EMAC are linked (the class links every PHY it supports). On the
// ESP32-S3-ETH (spec 054) the same driver runs the W5500 over SPI; its
// install reads the W5500's VERSIONR (0x04) and fails without one.

namespace SQM
{
    namespace EthernetLink
    {
        namespace
        {
            constexpr const char *TAG = "Ethernet";
            bool isPresent = false;
            bool ipv6On = false;
            esp_eth_handle_t handle = nullptr;
            esp_netif_t *netif = nullptr;
            std::atomic<bool> driverStarted{false};
            std::atomic<bool> link{false};
            std::atomic<bool> addressed{false};
            std::atomic<bool> addressedOnce{false};
            std::atomic<uint32_t> downSinceMs{0};
            std::atomic<uint32_t> linkSinceMs{0};

            void lost(const char *what)
            {
                if (addressed.exchange(false))
                    downSinceMs = millis();
                Logger::warn(TAG, "%s", what);
            }

            void onEthEvent(void *, esp_event_base_t, int32_t id, void *)
            {
                if (id == ETHERNET_EVENT_CONNECTED)
                {
                    linkSinceMs = millis();
                    link = true;
                    if (ipv6On)
                        esp_netif_create_ip6_linklocal(netif);
                    Logger::info(TAG, "Link up: %u Mbit/s", static_cast<unsigned>(speedMbps()));
                }
                else if (id == ETHERNET_EVENT_DISCONNECTED || id == ETHERNET_EVENT_STOP)
                {
                    link = false;
                    lost("Link down");
                }
            }

            void onIpEvent(void *, esp_event_base_t, int32_t id, void *data)
            {
                if (id == IP_EVENT_ETH_GOT_IP)
                {
                    addressed = true;
                    addressedOnce = true;
                    const auto *got = static_cast<const ip_event_got_ip_t *>(data);
                    Logger::info(TAG, "Got IP address: " IPSTR, IP2STR(&got->ip_info.ip));
                }
                else if (id == IP_EVENT_ETH_LOST_IP)
                {
                    lost("Address lost");
                }
            }

#if ROOFROOF_S3ETH
            constexpr const char *CHIP_NAME = "W5500";
            constexpr int W5500_SPI_MHZ = 20;
            constexpr uint32_t W5500_POLL_MS = 10;

            // Frames through the driver both ways (diagnostics).
            std::atomic<uint32_t> txFrames{0};
            std::atomic<uint32_t> txFailed{0};
            std::atomic<uint32_t> rxFrames{0};
            esp_err_t (*driverTransmit)(esp_eth_mac_t *, uint8_t *, uint32_t) = nullptr;

            // A W5500 register or buffer read (bench diagnostics): offset, block (0 common,
            // 1 socket 0's registers, 2 its TX buffer), up to 4 bytes big-endian.
            uint32_t chipRead(uint32_t offset, uint32_t block, uint32_t len)
            {
                uint8_t bytes[4] = {};
                if (!W5500Spi::readRegister(offset << 16 | block << 3, bytes, len))
                    return 0xFFFFFFFF;
                uint32_t value = 0;
                for (uint32_t i = 0; i < len; ++i)
                    value = value << 8 | bytes[i];
                return value;
            }

            // ARP senders seen (which subnet the cable is on) and the probe's target.
            constexpr size_t ARP_SENDERS = 5;
            uint32_t arpSenders[ARP_SENDERS] = {};
            size_t arpSenderCount = 0;
            std::atomic<uint32_t> probeTarget{0}; // the first sender's IPv4, network order bytes packed
            std::atomic<uint32_t> arpRepliesToUs{0};
            std::atomic<uint32_t> probesSent{0};

            void noteArp(const uint8_t *f, uint32_t length, const uint8_t *us)
            {
                if (length < 42 || f[12] != 0x08 || f[13] != 0x06)
                    return;
                const uint16_t op = static_cast<uint16_t>(f[20] << 8 | f[21]);
                const uint32_t ip = static_cast<uint32_t>(f[28]) << 24 | f[29] << 16 | f[30] << 8 | f[31];
                if (op == 2 && memcmp(f + 32, us, 6) == 0)
                {
                    arpRepliesToUs.fetch_add(1);
                    Logger::info("Ethernet", "ARP reply to us from %u.%u.%u.%u (%02X:%02X:%02X:%02X:%02X:%02X)", f[28], f[29], f[30], f[31],
                                 f[22], f[23], f[24], f[25], f[26], f[27]);
                }
                if (ip == 0 || arpSenderCount >= ARP_SENDERS)
                    return;
                for (size_t i = 0; i < arpSenderCount; ++i)
                    if (arpSenders[i] == ip)
                        return;
                arpSenders[arpSenderCount++] = ip;
                if (probeTarget.load() == 0)
                    probeTarget = ip;
                Logger::info("Ethernet", "ARP %s from %u.%u.%u.%u (%02X:%02X:%02X:%02X:%02X:%02X)", op == 1 ? "request" : "reply", f[28], f[29],
                             f[30], f[31], f[22], f[23], f[24], f[25], f[26], f[27]);
            }

            // Received frames by destination (bench diagnostics).
            std::atomic<uint32_t> rxBroadcast{0};
            std::atomic<uint32_t> rxMulticast{0};
            std::atomic<uint32_t> rxToUs{0};
            std::atomic<uint32_t> rxOtherUnicast{0};
            std::atomic<uint32_t> rxDhcpClient{0}; // UDP to port 68
            uint8_t ourMac[6] = {};
            constexpr uint32_t TX_DUMPS = 4;
            constexpr uint32_t DUMP_BYTES = 42;

            void dumpFrame(const char *what, const uint8_t *buf, uint32_t length)
            {
                char hex[DUMP_BYTES * 2 + 1] = "";
                const uint32_t n = length < DUMP_BYTES ? length : DUMP_BYTES;
                for (uint32_t i = 0; i < n; ++i)
                    snprintf(hex + 2 * i, 3, "%02X", buf[i]);
                Logger::info("Ethernet", "%s %u B: %s", what, static_cast<unsigned>(length), hex);
            }

            bool udpToPort68(const uint8_t *f, uint32_t length)
            {
                // Ethernet II, IPv4, UDP: ethertype 0x0800, protocol 17, destination port 68.
                if (length < 42 || f[12] != 0x08 || f[13] != 0x00 || f[23] != 17)
                    return false;
                const uint32_t ipHeader = (f[14] & 0x0F) * 4u;
                const uint32_t port = 14 + ipHeader + 2;
                return length > port + 1 && f[port] == 0 && f[port + 1] == 68;
            }

            std::atomic<uint32_t> rxIpv4{0};
            std::atomic<uint32_t> rxArp{0};
            std::atomic<uint32_t> rxIpv6{0};
            std::atomic<uint32_t> rxOtherType{0};
            std::atomic<uint32_t> ipv4SourceSeen{0}; // any IPv4 source, for the probe's fallback target
            std::atomic<uint32_t> groupDumps{0};
            constexpr uint32_t GROUP_DUMPS = 10;

            // Bench: a broadcast or multicast frame's addresses and, for IPv4, its IPs and UDP ports.
            void describeFrame(const uint8_t *f, uint32_t length)
            {
                const unsigned type = static_cast<unsigned>(f[12] << 8 | f[13]);
                char extra[80] = "";
                if (type == 0x0800 && length >= 34)
                {
                    const uint32_t ihl = (f[14] & 0x0F) * 4u;
                    const bool udp = f[23] == 17 && length >= 14 + ihl + 4;
                    snprintf(extra, sizeof(extra), " %u.%u.%u.%u -> %u.%u.%u.%u proto %u ports %u -> %u", f[26], f[27], f[28], f[29], f[30],
                             f[31], f[32], f[33], f[23], udp ? static_cast<unsigned>(f[14 + ihl] << 8 | f[15 + ihl]) : 0,
                             udp ? static_cast<unsigned>(f[16 + ihl] << 8 | f[17 + ihl]) : 0);
                }
                Logger::info("Ethernet", "RX %u B dst %02X:%02X:%02X:%02X:%02X:%02X src %02X:%02X:%02X:%02X:%02X:%02X type %04X%s",
                             static_cast<unsigned>(length), f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], type,
                             extra);
            }

            void countType(const uint8_t *f, uint32_t length)
            {
                const unsigned type = static_cast<unsigned>(f[12] << 8 | f[13]);
                if (type == 0x0800)
                {
                    rxIpv4.fetch_add(1);
                    if (length >= 34 && ipv4SourceSeen.load() == 0 && f[26] != 0)
                        ipv4SourceSeen = static_cast<uint32_t>(f[26]) << 24 | f[27] << 16 | f[28] << 8 | f[29];
                }
                else if (type == 0x0806)
                    rxArp.fetch_add(1);
                else if (type == 0x86DD)
                    rxIpv6.fetch_add(1);
                else
                    rxOtherType.fetch_add(1);
            }

            void classify(const uint8_t *f, uint32_t length)
            {
                if (length < 14)
                    return;
                countType(f, length);
                if ((f[0] & 1) && groupDumps.fetch_add(1) < GROUP_DUMPS)
                    describeFrame(f, length);
                noteArp(f, length, ourMac);
                bool broadcast = true;
                for (int i = 0; i < 6; ++i)
                    broadcast = broadcast && f[i] == 0xFF;
                if (broadcast)
                    rxBroadcast.fetch_add(1);
                else if (f[0] & 1)
                    rxMulticast.fetch_add(1);
                else if (memcmp(f, ourMac, 6) == 0)
                    rxToUs.fetch_add(1);
                else
                    rxOtherUnicast.fetch_add(1);
                if (udpToPort68(f, length))
                {
                    if (rxDhcpClient.fetch_add(1) < TX_DUMPS)
                        dumpFrame("RX to port 68", f, length);
                }
            }

            // Bench: the frame as the W5500 holds it in its TX buffer, against what was sent.
            void checkSent(const uint8_t *buf, uint32_t length, uint32_t wrBefore, esp_err_t ret)
            {
                const uint32_t wrAfter = chipRead(0x0024, 1, 2);
                const uint32_t rdAfter = chipRead(0x0022, 1, 2);
                uint8_t held[16] = {};
                const uint32_t n = length < sizeof(held) ? length : sizeof(held);
                const bool read = W5500Spi::readRegister((wrBefore & 0x3FFF) << 16 | 2u << 3, held, n);
                Logger::info("Ethernet", "TX check: ret %d, WR %u -> %u (expected +%u), RD %u, first %u bytes in the chip %s", static_cast<int>(ret),
                             static_cast<unsigned>(wrBefore), static_cast<unsigned>(wrAfter), static_cast<unsigned>(length),
                             static_cast<unsigned>(rdAfter), static_cast<unsigned>(n),
                             !read ? "unread" : memcmp(held, buf, n) == 0 ? "match" : "DIFFER");
            }

            esp_err_t countedTransmit(esp_eth_mac_t *mac, uint8_t *buf, uint32_t length)
            {
                const bool check = Bench::BUILD && txFrames.load() + txFailed.load() < TX_DUMPS;
                if (check)
                    dumpFrame("TX", buf, length);
                const uint32_t wrBefore = check ? chipRead(0x0024, 1, 2) : 0;
                const esp_err_t ret = driverTransmit(mac, buf, length);
                (ret == ESP_OK ? txFrames : txFailed).fetch_add(1);
                if (check)
                    checkSent(buf, length, wrBefore, ret);
                return ret;
            }

            // Bench: an ARP probe (RFC 5227: sender IP 0.0.0.0) for the first ARP sender seen,
            // padded to the 60-byte minimum. A reply to our MAC proves frames reach the wire.
            void sendArpProbe(uint32_t target)
            {
                uint8_t f[60] = {};
                memset(f, 0xFF, 6);
                memcpy(f + 6, ourMac, 6);
                const uint8_t head[] = {0x08, 0x06, 0x00, 0x01, 0x08, 0x00, 6, 4, 0x00, 0x01};
                memcpy(f + 12, head, sizeof(head));
                memcpy(f + 22, ourMac, 6);
                for (int i = 0; i < 4; ++i)
                    f[38 + i] = static_cast<uint8_t>(target >> (24 - 8 * i));
                if (esp_eth_transmit(handle, f, sizeof(f)) == ESP_OK)
                    probesSent.fetch_add(1);
            }

            // As the netif glue's own input (esp_eth_netif_glue.c), counted.
            esp_err_t countedInput(esp_eth_handle_t, uint8_t *buffer, uint32_t length, void *priv)
            {
                rxFrames.fetch_add(1);
                if (Bench::BUILD)
                    classify(buffer, length);
                return esp_netif_receive(static_cast<esp_netif_t *>(priv), buffer, length, nullptr);
            }

            // The W5500 on SPI2 (MOSI 11, MISO 12, SCLK 13, CS 14, INT 10, RST 9).
            bool newDriver(esp_eth_mac_t *&mac, esp_eth_phy_t *&phy)
            {
                spi_bus_config_t bus = {};
                bus.mosi_io_num = Board::W5500_MOSI;
                bus.miso_io_num = Board::W5500_MISO;
                bus.sclk_io_num = Board::W5500_SCLK;
                bus.quadwp_io_num = -1;
                bus.quadhd_io_num = -1;
                if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
                    return false;
                // The driver's INT handler needs the GPIO ISR service (already installed is fine).
                const esp_err_t isr = gpio_install_isr_service(0);
                if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE)
                    return false;
                spi_device_interface_config_t device = {};
                device.mode = 0;
                device.clock_speed_hz = W5500_SPI_MHZ * 1000 * 1000;
                // As Arduino's ETH class sets it for the W5500 (Waveshare's examples): SCLK 13 and
                // MISO 12 are routed through the GPIO matrix, so MISO is sampled late enough.
                device.input_delay_ns = 20;
                device.spics_io_num = Board::W5500_CS;
                device.queue_size = 20;
                eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(SPI2_HOST, &device);
                // Polled every 10 ms rather than on INT (GPIO10): bench finding, no frame
                // got through with the interrupt (spec 054 bench notes).
                w5500.int_gpio_num = -1;
                w5500.poll_period_ms = W5500_POLL_MS;
                w5500.custom_spi_driver = W5500Spi::hooks(SPI2_HOST, device);
                eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
                eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
                phyConfig.reset_gpio_num = Board::W5500_RST;
                mac = esp_eth_mac_new_w5500(&w5500, &macConfig);
                phy = esp_eth_phy_new_w5500(&phyConfig);
                if (mac == nullptr || phy == nullptr)
                    return false;
                driverTransmit = mac->transmit;
                mac->transmit = countedTransmit;
                return true;
            }

            // The W5500 has no MAC address of its own: the chip's Ethernet one (eFuse).
            // Bench bring-up: the driver's own log lines go to the USB console with ours.
            int benchLog(const char *format, va_list args)
            {
                char line[160];
                const int n = vsnprintf(line, sizeof(line), format, args);
                Serial.print(line);
                return n;
            }

            void benchLogLevels()
            {
                if (!Bench::BUILD)
                    return;
                esp_log_set_vprintf(benchLog);
                for (const char *tag : {"w5500.mac", "w5500.phy", "esp_eth", "esp_eth.netif.netif_glue", "esp_netif_lwip"})
                    esp_log_level_set(tag, ESP_LOG_INFO);
            }

            void countInput()
            {
                esp_eth_update_input_path(handle, countedInput, netif);
            }

            bool setMac()
            {
                uint8_t address[6] = {};
                if (esp_read_mac(address, ESP_MAC_ETH) != ESP_OK || esp_eth_ioctl(handle, ETH_CMD_S_MAC_ADDR, address) != ESP_OK)
                    return false;
                memcpy(ourMac, address, sizeof(ourMac));
                return true;
            }
#else
            constexpr const char *CHIP_NAME = "LAN8720";

            bool newDriver(esp_eth_mac_t *&mac, esp_eth_phy_t *&phy)
            {
                eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
                eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();
                emac.smi_gpio.mdc_num = Board::ETH_MDC;
                emac.smi_gpio.mdio_num = Board::ETH_MDIO;
                emac.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN; // the 50 MHz clock comes in on GPIO0
                emac.clock_config.rmii.clock_gpio = EMAC_CLK_IN_GPIO;
                eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
                phyConfig.phy_addr = Board::ETH_PHY_ADDRESS;
                // GPIO16 switches the oscillator on; the driver drives it as the PHY's reset (low, then high).
                phyConfig.reset_gpio_num = Board::ETH_POWER;
                mac = esp_eth_mac_new_esp32(&emac, &macConfig);
                phy = esp_eth_phy_new_lan87xx(&phyConfig);
                return mac != nullptr && phy != nullptr;
            }

            bool setMac()
            {
                return true; // the EMAC uses the chip's Ethernet MAC address itself
            }

            void countInput()
            {
            }
#endif

            bool install(const Config &config)
            {
                esp_eth_mac_t *mac = nullptr;
                esp_eth_phy_t *phy = nullptr;
#if ROOFROOF_S3ETH
                benchLogLevels();
#endif
                if (!newDriver(mac, phy))
                    return false;
                esp_eth_config_t ethConfig = ETH_DEFAULT_CONFIG(mac, phy);
                if (esp_eth_driver_install(&ethConfig, &handle) != ESP_OK || !setMac())
                    return false;
                esp_netif_config_t netifConfig = ESP_NETIF_DEFAULT_ETH(); // "ETH_DEF": mDNS answers on it too
                netif = esp_netif_new(&netifConfig);
                if (netif == nullptr || esp_netif_attach(netif, esp_eth_new_netif_glue(handle)) != ESP_OK)
                    return false;
                countInput();
                esp_netif_set_hostname(netif, config.wifi.hostname.c_str());
                esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, onEthEvent, nullptr);
                esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, onIpEvent, nullptr);
                esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, onIpEvent, nullptr);
                return esp_eth_start(handle) == ESP_OK;
            }
        } // namespace

#if ROOFROOF_S3ETH
        void benchMacFilterOff();
#endif

        void begin(const Config &config)
        {
            // Spec 023: not in the Wi-Fi only mode.
            isPresent = PinSetup::ethernetBoard() && config.network.mode != NetworkConfig::Mode::Wifi;
            downSinceMs = millis();
            if (!isPresent)
                return;
            Network.begin(); // the TCP/IP stack and the default event loop
            ipv6On = config.wifi.ipv6;
            const bool ok = install(config);
            driverStarted = ok;
#if ROOFROOF_S3ETH
            if (ok && Bench::BUILD)
                benchMacFilterOff();
#endif
            if (ok)
                Logger::info(TAG, "Started (%s, MAC %s)", CHIP_NAME, macText().c_str());
            else
                Logger::error(TAG, "Didn't start: the %s didn't answer", CHIP_NAME);
        }

        void keepDefaultRoute(bool wifiUp)
        {
            // Outbound traffic (N.I.N.A., SQMeter, alerts) prefers the cable,
            // and goes over a fallback Wi-Fi while the cable has no address.
            // Setting a default overrides lwIP's own choice, so it is kept right both ways.
            static esp_netif_t *chosen = nullptr;
            esp_netif_t *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
            esp_netif_t *want = hasAddress() ? netif : (wifiUp ? station : nullptr);
            if (want != nullptr && want != chosen)
            {
                esp_netif_set_default_netif(want);
                chosen = want;
            }
        }

        bool present()
        {
            return isPresent;
        }

        bool started()
        {
            return driverStarted.load();
        }

        bool linkUp()
        {
            return started() && link.load();
        }

        uint16_t speedMbps()
        {
            eth_speed_t speed = ETH_SPEED_10M;
            if (!linkUp() || esp_eth_ioctl(handle, ETH_CMD_G_SPEED, &speed) != ESP_OK)
                return 0;
            return speed == ETH_SPEED_100M ? 100 : 10;
        }

        bool fullDuplex()
        {
            eth_duplex_t duplex = ETH_DUPLEX_HALF;
            return linkUp() && esp_eth_ioctl(handle, ETH_CMD_G_DUPLEX_MODE, &duplex) == ESP_OK && duplex == ETH_DUPLEX_FULL;
        }

        bool hasAddress()
        {
            return addressed.load();
        }

        bool everAddressed()
        {
            return addressedOnce.load();
        }

        uint32_t msSinceLink(uint32_t nowMs)
        {
            return linkUp() ? nowMs - linkSinceMs.load() : 0;
        }

        uint32_t msWithoutAddress(uint32_t nowMs)
        {
            return hasAddress() ? 0 : nowMs - downSinceMs.load();
        }

        std::vector<Net::Ipv6> ipv6Addresses()
        {
            std::vector<Net::Ipv6> addresses;
            if (!ipv6On || !started() || netif == nullptr || !hasAddress())
                return addresses;
            esp_ip6_addr_t found[LWIP_IPV6_NUM_ADDRESSES];
            const int count = esp_netif_get_all_ip6(netif, found);
            for (int i = 0; i < count; ++i)
            {
                Net::Ipv6 address{};
                memcpy(address.data(), found[i].addr, address.size());
                addresses.push_back(address);
            }
            return addresses;
        }

#if ROOFROOF_S3ETH
        namespace
        {
            constexpr uint32_t W5500_COMMON = 0;
            constexpr uint32_t W5500_SOCKET0 = 1;
            constexpr uint32_t DIAG_PERIOD_MS = 5000;

            constexpr uint32_t w5500Address(uint32_t offset, uint32_t block)
            {
                return offset << 16 | block << 3;
            }

            uint32_t w5500Read(uint32_t offset, uint32_t block, uint32_t len)
            {
                uint8_t bytes[4] = {};
                if (!W5500Spi::readRegister(w5500Address(offset, block), bytes, len))
                    return 0xFFFFFFFF;
                uint32_t value = 0;
                for (uint32_t i = 0; i < len; ++i)
                    value = value << 8 | bytes[i];
                return value;
            }
        } // namespace

        // Bench bring-up: socket 0 reopened without the W5500's MAC filter (MFEN), so a
        // frame to another address than SHAR still reaches lwIP (which filters itself).
        void benchMacFilterOff()
        {
            const uint32_t mr = w5500Address(0x0000, W5500_SOCKET0);
            const uint32_t cr = w5500Address(0x0001, W5500_SOCKET0);
            const bool done = W5500Spi::writeRegister(cr, 0x10) && (vTaskDelay(pdMS_TO_TICKS(10)), true) &&
                              W5500Spi::writeRegister(mr, 0x24) && W5500Spi::writeRegister(cr, 0x01);
            vTaskDelay(pdMS_TO_TICKS(10));
            Logger::warn(TAG, "Bench: W5500 MAC filter off (%s), socket 0 MR %02X SR %02X", done ? "done" : "failed",
                         static_cast<unsigned>(w5500Read(0x0000, W5500_SOCKET0, 1)),
                         static_cast<unsigned>(w5500Read(0x0003, W5500_SOCKET0, 1)));
        }

        void benchDiagnostics(uint32_t nowMs)
        {
            // Bench builds only (spec 054 bench bring-up): the W5500's state every 5 s.
            static uint32_t lastMs = 0;
            if (!Bench::BUILD || !isPresent || nowMs - lastMs < DIAG_PERIOD_MS)
                return;
            lastMs = nowMs;
            esp_netif_dhcp_status_t dhcp = ESP_NETIF_DHCP_INIT;
            if (netif != nullptr)
                esp_netif_dhcpc_get_status(netif, &dhcp);
            const W5500Spi::Counters spi = W5500Spi::counters();
            uint32_t target = probeTarget.load();
            const uint32_t seen = ipv4SourceSeen.load();
            if (target == 0 && seen != 0)
                target = (seen & 0xFFFFFF00u) | 1u; // no ARP sender yet: a.b.c.1 of an IPv4 source seen
            if (target != 0 && !addressed.load())
                sendArpProbe(target);
            Logger::info(TAG, "W5500 diag: rx types IPv4 %u ARP %u IPv6 %u other %u", static_cast<unsigned>(rxIpv4.load()),
                         static_cast<unsigned>(rxArp.load()), static_cast<unsigned>(rxIpv6.load()), static_cast<unsigned>(rxOtherType.load()));
            Logger::info(TAG, "W5500 diag: ARP probes sent %u (for %u.%u.%u.%u), ARP replies to us %u", static_cast<unsigned>(probesSent.load()),
                         static_cast<unsigned>(target >> 24), static_cast<unsigned>(target >> 16 & 0xFF), static_cast<unsigned>(target >> 8 & 0xFF),
                         static_cast<unsigned>(target & 0xFF), static_cast<unsigned>(arpRepliesToUs.load()));
            uint8_t shar[6] = {};
            W5500Spi::readRegister(w5500Address(0x0009, W5500_COMMON), shar, sizeof(shar));
            uint8_t netifMac[6] = {};
            if (netif != nullptr)
                esp_netif_get_mac(netif, netifMac);
            Logger::info(
                TAG,
                "W5500 diag: SHAR %02X:%02X:%02X:%02X:%02X:%02X netif %02X:%02X:%02X:%02X:%02X:%02X | rx bcast %u mcast %u to us %u "
                "other %u port68 %u | bounced %u",
                shar[0], shar[1], shar[2], shar[3], shar[4], shar[5],
                netifMac[0], netifMac[1], netifMac[2], netifMac[3], netifMac[4], netifMac[5],
                static_cast<unsigned>(rxBroadcast.load()),
                static_cast<unsigned>(rxMulticast.load()),
                static_cast<unsigned>(rxToUs.load()),
                static_cast<unsigned>(rxOtherUnicast.load()),
                static_cast<unsigned>(rxDhcpClient.load()),
                static_cast<unsigned>(spi.bounced));
            Logger::info(
                TAG,
                "W5500 diag: link %d addr %d dhcpc %d | tx %u (failed %u) rx %u | spi r %u w %u err %u | VERSIONR %02X PHYCFGR %02X "
                "S0 MR %02X SR %02X IR %02X SIMR %02X TX_FSR %u RX_RSR %u",
                link.load() ? 1 : 0,
                addressed.load() ? 1 : 0,
                static_cast<int>(dhcp),
                static_cast<unsigned>(txFrames.load()),
                static_cast<unsigned>(txFailed.load()),
                static_cast<unsigned>(rxFrames.load()),
                static_cast<unsigned>(spi.reads),
                static_cast<unsigned>(spi.writes),
                static_cast<unsigned>(spi.errors),
                static_cast<unsigned>(w5500Read(0x0039, W5500_COMMON, 1)),
                static_cast<unsigned>(w5500Read(0x002E, W5500_COMMON, 1)),
                static_cast<unsigned>(w5500Read(0x0000, W5500_SOCKET0, 1)),
                static_cast<unsigned>(w5500Read(0x0003, W5500_SOCKET0, 1)),
                static_cast<unsigned>(w5500Read(0x0002, W5500_SOCKET0, 1)),
                static_cast<unsigned>(w5500Read(0x0018, W5500_COMMON, 1)),
                static_cast<unsigned>(w5500Read(0x0020, W5500_SOCKET0, 2)),
                static_cast<unsigned>(w5500Read(0x0026, W5500_SOCKET0, 2)));
        }
#else
        void benchDiagnostics(uint32_t)
        {
        }
#endif

        std::string macText()
        {
            uint8_t mac[6] = {};
            char text[20] = "";
            if (started() && esp_eth_ioctl(handle, ETH_CMD_G_MAC_ADDR, mac) == ESP_OK)
                snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            return text;
        }

        std::string ipText()
        {
            char text[20] = "";
            esp_netif_ip_info_t ip{};
            if (hasAddress() && esp_netif_get_ip_info(netif, &ip) == ESP_OK)
                snprintf(text, sizeof(text), IPSTR, IP2STR(&ip.ip));
            return text;
        }

        void appendStatus(JsonDocument &doc)
        {
            JsonObject eth = doc.createNestedObject("ethernet");
            eth["present"] = isPresent;
            eth["mode"] = NetState::ethernetOnly() ? "ethernet" : isPresent ? "auto" : "wifi"; // in effect since boot
            eth["started"] = started();
            eth["phyFound"] = started();
            eth["link"] = linkUp();
            eth["speedMbps"] = speedMbps();
            eth["fullDuplex"] = fullDuplex();
            eth["ip"] = ipText();
            eth["mac"] = macText();
            JsonArray ipv6 = eth.createNestedArray("ipv6");
            for (const Net::Ipv6 &address : ipv6Addresses())
                ipv6.add(Net::formatIpv6(address));
        }
    } // namespace EthernetLink
} // namespace SQM
