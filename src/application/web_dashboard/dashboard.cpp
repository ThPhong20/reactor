#include "application/web_dashboard/dashboard.h"
#include "application/web_dashboard/http.h"
#include "driver/serial/serial.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "sdkconfig.h"

#include <cstdio>
#include <cstring>

namespace app::web_dashboard {
namespace {
constexpr char tag[] = "reactor_web";
constexpr char ssid[] = CONFIG_REACTOR_WEB_SSID;
constexpr char password[] = CONFIG_REACTOR_WEB_PASSWORD;
#ifdef CONFIG_REACTOR_WEB_AP
constexpr bool hotspot = true;
#else
constexpr bool hotspot = false;
#endif

// Print the phone URL on both the SDK log and native USB console.
void announce(const esp_ip4_addr_t& ip)
{
    char message[80];
    std::snprintf(message, sizeof(message), "Reactor dashboard: http://" IPSTR "/", IP2STR(&ip));
    ESP_LOGI(tag, "%s", message);
    drivers::serial::write_line(message);
}

// Keep reconnect attempts spaced out when the router is offline.
void connect(void*)
{
    if (esp_wifi_connect() != ESP_OK) ESP_LOGW(tag, "Could not start Wi-Fi connection");
}

void station_event(void* context, esp_event_base_t base, int32_t id, void* data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        announce(static_cast<ip_event_got_ip_t*>(data)->ip_info.ip);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        connect(nullptr);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        esp_timer_start_once(static_cast<esp_timer_handle_t>(context), 5000000);
    }
}

esp_err_t setup_station()
{
    esp_timer_handle_t retry = nullptr;
    esp_timer_create_args_t args{};
    args.callback = connect;
    args.name = "web_wifi_retry";
    auto result = esp_timer_create(&args, &retry);
    if (result != ESP_OK) return result;
    result = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, station_event, retry);
    if (result == ESP_OK) {
        result = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, station_event, nullptr);
        if (result == ESP_OK) return ESP_OK;
        esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, station_event);
    }
    esp_timer_delete(retry);
    return result;
}

esp_err_t configure_wifi()
{
    wifi_config_t config{};
    if (hotspot) {
        std::memcpy(config.ap.ssid, ssid, sizeof(ssid) - 1);
        std::memcpy(config.ap.password, password, sizeof(password) - 1);
        config.ap.ssid_len = sizeof(ssid) - 1;
        config.ap.channel = 1;
        config.ap.authmode = WIFI_AUTH_WPA2_PSK;
        config.ap.max_connection = 3;
    } else {
        std::memcpy(config.sta.ssid, ssid, sizeof(ssid) - 1);
        std::memcpy(config.sta.password, password, sizeof(password) - 1);
        config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    auto result = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (result != ESP_OK) return result;
    result = esp_wifi_set_mode(hotspot ? WIFI_MODE_AP : WIFI_MODE_STA);
    if (result != ESP_OK) return result;
    return esp_wifi_set_config(hotspot ? WIFI_IF_AP : WIFI_IF_STA, &config);
}

esp_err_t initialize(esp_netif_t*& interface)
{
    auto result = esp_netif_init();
    if (result != ESP_OK) return result;
    result = esp_event_loop_create_default();
    if (result != ESP_OK) return result;
    interface = hotspot ? esp_netif_create_default_wifi_ap() : esp_netif_create_default_wifi_sta();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = false; // Wi-Fi does not write credentials to calibration storage.
    result = esp_wifi_init(&config);
    return result == ESP_OK ? configure_wifi() : result;
}
} // namespace

void start()
{
    if (sizeof(ssid) < 2 || sizeof(ssid) > 33 || sizeof(password) < 9 || sizeof(password) > 64) {
        ESP_LOGW(tag, "Set a Wi-Fi SSID and an 8–63 byte password in menuconfig");
        drivers::serial::write_line("Dashboard disabled: configure Wi-Fi credentials in menuconfig.");
        return;
    }

    esp_netif_t* interface = nullptr;
    auto result = initialize(interface);
    httpd_handle_t server = nullptr;
    if (result == ESP_OK) result = start_http(server);
    if (!hotspot && result == ESP_OK) result = setup_station();
    if (result == ESP_OK) result = esp_wifi_start();
    if (result != ESP_OK) {
        if (server) httpd_stop(server);
        ESP_LOGE(tag, "Dashboard startup failed: %s", esp_err_to_name(result));
        return;
    }

    esp_netif_ip_info_t address{};
    if (hotspot && esp_netif_get_ip_info(interface, &address) == ESP_OK) announce(address.ip);
}

} // namespace app::web_dashboard
