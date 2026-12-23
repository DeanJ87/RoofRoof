#include "W5500Spi.h"

#if ROOFROOF_S3ETH
#include <atomic>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <freertos/semphr.h>

namespace SQM
{
    namespace W5500Spi
    {
        namespace
        {
            constexpr uint32_t LOCK_TIMEOUT_MS = 50;
            constexpr uint32_t ADDR_OFFSET = 16; // W5500_ADDR_OFFSET
            constexpr uint32_t RWB_OFFSET = 2;   // W5500_RWB_OFFSET

            struct Context
            {
                spi_host_device_t host = SPI2_HOST;
                spi_device_interface_config_t device = {};
                spi_device_handle_t handle = nullptr;
                SemaphoreHandle_t lock = nullptr;
            };
            Context context;
            std::atomic<uint32_t> reads{0};
            std::atomic<uint32_t> writes{0};
            std::atomic<uint32_t> errors{0};
            std::atomic<uint32_t> bounced{0};
            // Frames from lwIP may sit in PSRAM (CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP):
            // they're copied here, in internal DMA-capable memory, before the SPI sends them.
            constexpr uint32_t BOUNCE_BYTES = 1600;
            uint8_t *bounce = nullptr;

            void *init(const void *config)
            {
                auto *c = static_cast<Context *>(const_cast<void *>(config));
                spi_device_interface_config_t device = c->device;
                device.command_bits = 16; // the W5500 frame's address phase
                device.address_bits = 8;  // its control phase
                if (spi_bus_add_device(c->host, &device, &c->handle) != ESP_OK)
                    return nullptr;
                c->lock = xSemaphoreCreateMutex();
                if (bounce == nullptr)
                    bounce = static_cast<uint8_t *>(heap_caps_malloc(BOUNCE_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
                return c->lock != nullptr && bounce != nullptr ? c : nullptr;
            }

            esp_err_t deinit(void *ctx)
            {
                auto *c = static_cast<Context *>(ctx);
                spi_bus_remove_device(c->handle);
                vSemaphoreDelete(c->lock);
                c->handle = nullptr;
                c->lock = nullptr;
                return ESP_OK;
            }

            esp_err_t transfer(Context *c, spi_transaction_t &trans, bool bounceTx = false)
            {
                if (c == nullptr || c->lock == nullptr || xSemaphoreTake(c->lock, pdMS_TO_TICKS(LOCK_TIMEOUT_MS)) != pdTRUE)
                {
                    errors.fetch_add(1);
                    return ESP_ERR_TIMEOUT;
                }
                if (bounceTx)
                {
                    // Under the lock: the one bounce buffer is this transfer's.
                    memcpy(bounce, trans.tx_buffer, trans.length / 8);
                    trans.tx_buffer = bounce;
                    bounced.fetch_add(1);
                }
                const esp_err_t ret = spi_device_polling_transmit(c->handle, &trans);
                xSemaphoreGive(c->lock);
                if (ret != ESP_OK)
                    errors.fetch_add(1);
                return ret;
            }

            esp_err_t write(void *ctx, uint32_t cmd, uint32_t addr, const void *data, uint32_t len)
            {
                spi_transaction_t trans = {};
                trans.cmd = static_cast<uint16_t>(cmd);
                trans.addr = addr;
                trans.length = 8 * len;
                trans.tx_buffer = data;
                writes.fetch_add(1);
                const bool external = len > 4 && !esp_ptr_internal(data);
                if (external && len > BOUNCE_BYTES)
                {
                    errors.fetch_add(1);
                    return ESP_ERR_INVALID_SIZE;
                }
                return transfer(static_cast<Context *>(ctx), trans, external);
            }

            esp_err_t read(void *ctx, uint32_t cmd, uint32_t addr, void *data, uint32_t len)
            {
                spi_transaction_t trans = {};
                // Registers (up to 4 bytes) into the transaction itself, as the driver does.
                trans.flags = len <= 4 ? SPI_TRANS_USE_RXDATA : 0;
                trans.cmd = static_cast<uint16_t>(cmd);
                trans.addr = addr;
                trans.length = 8 * len;
                trans.rx_buffer = len <= 4 ? nullptr : data;
                reads.fetch_add(1);
                const esp_err_t ret = transfer(static_cast<Context *>(ctx), trans);
                if (len <= 4)
                    memcpy(data, trans.rx_data, len);
                return ret;
            }
        } // namespace

        eth_spi_custom_driver_config_t hooks(spi_host_device_t host, const spi_device_interface_config_t &device)
        {
            context.host = host;
            context.device = device;
            eth_spi_custom_driver_config_t h = {};
            h.config = &context;
            h.init = init;
            h.deinit = deinit;
            h.read = read;
            h.write = write;
            return h;
        }

        Counters counters()
        {
            Counters c;
            c.reads = reads.load();
            c.writes = writes.load();
            c.errors = errors.load();
            c.bounced = bounced.load();
            return c;
        }

        bool readRegister(uint32_t address, uint8_t *data, uint32_t len)
        {
            if (context.handle == nullptr)
                return false;
            uint8_t chunk[4];
            for (uint32_t done = 0; done < len; done += sizeof(chunk))
            {
                // Four bytes at a time (into the transaction itself), so `data` may be anywhere.
                const uint32_t part = len - done < sizeof(chunk) ? len - done : sizeof(chunk);
                const uint32_t at = address + (done << ADDR_OFFSET);
                if (read(&context, at >> ADDR_OFFSET, (at & 0xFFFF) | (0u << RWB_OFFSET), chunk, part) != ESP_OK)
                    return false;
                memcpy(data + done, chunk, part);
            }
            return true;
        }

        bool writeRegister(uint32_t address, uint8_t value)
        {
            if (context.handle == nullptr)
                return false;
            static uint8_t one; // internal memory, set under no lock: bench diagnostics only
            one = value;
            return write(&context, address >> ADDR_OFFSET, (address & 0xFFFF) | (1u << RWB_OFFSET), &one, 1) == ESP_OK;
        }
    } // namespace W5500Spi
} // namespace SQM
#endif
