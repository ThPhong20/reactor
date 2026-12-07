#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
namespace fake
{
inline int64_t now = 0;
inline bool connected = true, commit_ok = true, task_ok = true;
inline std::string input, output;
inline std::vector<char> queued;
inline size_t item_size = 0;
inline std::map<std::string, std::vector<char>> records, staged;
} // namespace fake
using nvs_handle_t = int;
constexpr int ESP_OK = 0, pdTRUE = 1, pdPASS = 1, NVS_READWRITE = 0;
using TickType_t = unsigned;
using QueueHandle_t = void*;
struct usb_serial_jtag_driver_config_t {
    unsigned rx_buffer_size, tx_buffer_size;
};
inline int usb_serial_jtag_driver_install(const usb_serial_jtag_driver_config_t*) { return 0; }
inline bool usb_serial_jtag_is_driver_installed() { return true; }
inline bool usb_serial_jtag_is_connected() { return fake::connected; }
inline int usb_serial_jtag_write_bytes(const void* p, size_t n, unsigned)
{
    fake::output.append(static_cast<const char*>(p), n);
    return n;
}
inline int usb_serial_jtag_read_bytes(void* p, size_t n, unsigned)
{
    n = std::min(n, fake::input.size());
    std::memcpy(p, fake::input.data(), n);
    fake::input.erase(0, n);
    return n;
}
inline int64_t esp_timer_get_time() { return fake::now; }
inline int nvs_flash_init() { return 0; }
inline int nvs_open(const char*, int, nvs_handle_t* h)
{
    *h = 1;
    return 0;
}
inline int nvs_set_blob(nvs_handle_t, const char* key, const void* p, size_t n)
{
    const auto* c = static_cast<const char*>(p);
    fake::staged[key] = {c, c + n};
    return 0;
}
inline int nvs_commit(nvs_handle_t)
{
    if (!fake::commit_ok)
        return -1;
    for (const auto& entry : fake::staged)
        fake::records[entry.first] = entry.second;
    fake::staged.clear();
    return 0;
}
inline int nvs_get_blob(nvs_handle_t, const char* key, void* p, size_t* n)
{
    const auto it = fake::records.find(key);
    if (it == fake::records.end() || it->second.size() > *n)
        return -1;
    *n = it->second.size();
    std::memcpy(p, it->second.data(), *n);
    return 0;
}
inline QueueHandle_t xQueueCreate(unsigned, size_t size)
{
    fake::item_size = size;
    return &fake::queued;
}
inline void vQueueDelete(QueueHandle_t) { fake::queued.clear(); }
inline int xQueueSend(QueueHandle_t, const void* p, unsigned)
{
    if (!fake::queued.empty())
        return 0;
    const auto* c = static_cast<const char*>(p);
    fake::queued = {c, c + fake::item_size};
    return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t, void* p, unsigned wait_ms)
{
    if (fake::queued.empty()) {
        fake::now += wait_ms * 1000LL;
        return 0;
    }
    std::memcpy(p, fake::queued.data(), fake::item_size);
    fake::queued.clear();
    return pdTRUE;
}
inline int xTaskCreate(void (*)(void*), const char*, unsigned, void*, unsigned, void*)
{
    return fake::task_ok ? pdPASS : 0;
}
inline TickType_t xTaskGetTickCount() { return 0; }
inline TickType_t pdMS_TO_TICKS(unsigned ms) { return ms; }
inline void vTaskDelayUntil(TickType_t*, TickType_t) {}
