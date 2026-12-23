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
#include <esp_mac.h>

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
            constexpr uint32_t STALL_LOG_MS = 60000;

            // Frames through the driver both ways (the no-address log line).
            std::atomic<uint32_t> txFrames{0};
            std::atomic<uint32_t> txFailed{0};
            std::atomic<uint32_t> rxFrames{0};
            esp_err_t (*driverTransmit)(esp_eth_mac_t *, uint8_t *, uint32_t) = nullptr;

            esp_err_t countedTransmit(esp_eth_mac_t *mac, uint8_t *buf, uint32_t length)
            {
                const esp_err_t ret = driverTransmit(mac, buf, length);
                (ret == ESP_OK ? txFrames : txFailed).fetch_add(1);
                return ret;
            }

            // As the netif glue's own input (esp_eth_netif_glue.c), counted.
            esp_err_t countedInput(esp_eth_handle_t, uint8_t *buffer, uint32_t length, void *priv)
            {
                rxFrames.fetch_add(1);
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
                // The driver's INT handler (ESP-IDF's, in IRAM) needs the GPIO ISR service (already
                // installed is fine). Flags 0, not an IRAM interrupt: masked while the flash cache is
                // off, so never run from flash (tools/firmware/test_isr_audit.py).
                const esp_err_t isr = gpio_install_isr_service(0);
                if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE)
                    return false;
                spi_device_interface_config_t device = {};
                device.mode = 0;
                device.clock_speed_hz = W5500_SPI_MHZ * 1000 * 1000;
                // As Arduino's ETH class sets it for the W5500: SCLK 13 and MISO 12 aren't
                // SPI2's IO_MUX pins, so the bus runs through the GPIO matrix and MISO is sampled late.
                device.input_delay_ns = 20;
                device.spics_io_num = Board::W5500_CS;
                device.queue_size = 20;
                eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(SPI2_HOST, &device);
                // INT on GPIO10; the driver also checks the line once a second in case an edge was missed.
                w5500.int_gpio_num = Board::W5500_INT;
                // Our SPI hooks: the driver's frames, with PSRAM-held data copied to internal memory first.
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

            void countInput()
            {
                esp_eth_update_input_path(handle, countedInput, netif);
            }

            // The W5500 has no MAC address of its own: the chip's Ethernet one (eFuse).
            bool setMac()
            {
                uint8_t address[6] = {};
                return esp_read_mac(address, ESP_MAC_ETH) == ESP_OK && esp_eth_ioctl(handle, ETH_CMD_S_MAC_ADDR, address) == ESP_OK;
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

            void countInput() {}
#endif

            bool install(const Config &config)
            {
                esp_eth_mac_t *mac = nullptr;
                esp_eth_phy_t *phy = nullptr;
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
        void logWhileUnaddressed(uint32_t nowMs)
        {
            // Once a minute while the cable has a link but no address: the frame counts point
            // at the cause (nothing received usually means a tagged-only switch port).
            static uint32_t lastMs = 0;
            if (!isPresent || !linkUp() || hasAddress() || nowMs - lastMs < STALL_LOG_MS)
                return;
            lastMs = nowMs;
            const W5500Spi::Counters spi = W5500Spi::counters();
            Logger::warn(
                TAG,
                "Link up, no address yet: %u frames sent (%u failed), %u received; SPI errors %u",
                static_cast<unsigned>(txFrames.load()),
                static_cast<unsigned>(txFailed.load()),
                static_cast<unsigned>(rxFrames.load()),
                static_cast<unsigned>(spi.errors));
        }
#else
        void logWhileUnaddressed(uint32_t) {}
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
