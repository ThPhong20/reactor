#include "application/web_dashboard/http.h"
#include "application/app.h"
#include "application/calibration_console/manual_pumps.h"
#include "application/scheduler/scheduler.h"

#include <cstdio>

extern const char dashboard_html[] asm("_binary_dashboard_html_start");
extern const char dashboard_js[] asm("_binary_dashboard_js_start");
extern const char control_html[] asm("_binary_control_html_start");
extern const char control_js[] asm("_binary_control_js_start");

namespace app::web_dashboard {
const char* sensor_status_text(const sensor_data::Reading& reading)
{
    using sensor_data::Status;
    switch (sensor_data::effective_status(reading)) {
    case Status::NotInitialized: return "Not initialized";
    case Status::AdcError: return "ADC read failed";
    case Status::VoltageOutOfRange: return "Voltage out of range";
    case Status::ValueOutOfRange: return "Value out of range";
    case Status::NeedsCalibration: return "Needs calibration";
    case Status::Ok: return "Calibrated";
    case Status::RawOnly: return "Voltage only";
    }
    return "Unknown";
}

namespace {

// Static assets reside in flash and are sent directly.
esp_err_t html(httpd_req_t* request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    return httpd_resp_sendstr(request, dashboard_html);
}

esp_err_t script(httpd_req_t* request, const char* source)
{
    httpd_resp_set_type(request, "text/javascript; charset=utf-8");
    return httpd_resp_sendstr(request, source);
}

// JSON uses null for missing numbers, preserving a real zero.
struct Number {
    char text[24];
    explicit Number(double value)
    {
        if (std::isfinite(value)) std::snprintf(text, sizeof(text), "%.8g", value);
        else std::snprintf(text, sizeof(text), "null");
    }
};

Number value(const sensor_data::Reading& reading)
{
    return Number(sensor_data::has_value(reading) ? reading.value : NAN);
}

// Encode one bounded record for both endpoints.
int encode(char* json, std::size_t capacity, const sensor_data::Record& record)
{
    const auto& s = record.sensors;
    return std::snprintf(json, capacity,
        R"json({"sequence":%llu,"sampled_at_ms":%llu,"anode_ph":%s,"anode_ph_mv":%s,"anode_ph_status":"%s","cathode_ph":%s,"cathode_ph_mv":%s,"cathode_ph_status":"%s","turb_mv":%s,"turb_status":"%s"})json",
        static_cast<unsigned long long>(record.sequence),
        static_cast<unsigned long long>(record.sampled_at_ms),
        value(s.anode_ph).text, Number(s.anode_ph.board_mv).text, sensor_status_text(s.anode_ph),
        value(s.cathode_ph).text, Number(s.cathode_ph.board_mv).text, sensor_status_text(s.cathode_ph),
        Number(s.turbidity.board_mv).text, sensor_status_text(s.turbidity));
}

void json_headers(httpd_req_t* request)
{
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
}

esp_err_t live(httpd_req_t* request)
{
    sensor_data::Record record;
    state_machine::State state;
    bool available, pumps_active;
    {
        std::lock_guard<std::recursive_mutex> lock(control_mutex());
        available = latest_reading(record, state);
        pumps_active = manual_pumps::active();
    }
    const auto now = scheduler::uptime_ms();
    char sample[512];
    if (available) {
        const auto length = encode(sample, sizeof(sample), record);
        if (length < 0 || length >= static_cast<int>(sizeof(sample))) return ESP_FAIL;
    }
    char response[704];
    const auto length = std::snprintf(response, sizeof(response),
        R"json({"state":"%s","uptime_ms":%llu,"fresh":%s,"manual_pumps_active":%s,"sample":%s})json",
        state_machine::name(state), static_cast<unsigned long long>(now),
        sensor_data::is_fresh(record, now) ? "true" : "false", pumps_active ? "true" : "false",
        available ? sample : "null");
    if (length < 0 || length >= static_cast<int>(sizeof(response))) return ESP_FAIL;
    json_headers(request);
    return httpd_resp_send(request, response, length);
}

esp_err_t history(httpd_req_t* request)
{
    // URI handlers run on one HTTP task. Reuse this buffer and release the app
    // lock before sending, so slow clients do not hold up sampling or controls.
    static HistorySnapshot records;
    const auto count = copy_history(records);
    json_headers(request);
    if (count == 0) return httpd_resp_sendstr(request, "[]");
    for (std::size_t i = 0; i < count; ++i) {
        // Send the opening bracket or comma with its record in the same chunk.
        char chunk[513];
        chunk[0] = i == 0 ? '[' : ',';
        const auto length = encode(chunk + 1, sizeof(chunk) - 1, records[i]);
        if (length < 0 || length >= static_cast<int>(sizeof(chunk) - 1)) return ESP_FAIL;
        if (httpd_resp_send_chunk(request, chunk, length + 1) != ESP_OK) return ESP_FAIL;
    }
    if (httpd_resp_send_chunk(request, "]", 1) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(request, nullptr, 0);
}
} // namespace

esp_err_t start_http(httpd_handle_t& server)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    // USB pump supervision runs at priority 3.
    config.task_priority = 2;
    config.max_uri_handlers = 8;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    config.stack_size = 6144;

    auto result = httpd_start(&server, &config);
    if (result != ESP_OK) return result;
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = html, .user_ctx = nullptr},
        {.uri = "/dashboard.js", .method = HTTP_GET, .handler = [](httpd_req_t* request) { return script(request, dashboard_js); }, .user_ctx = nullptr},
        {.uri = "/control", .method = HTTP_GET, .handler = [](httpd_req_t* request) {
            httpd_resp_set_type(request, "text/html; charset=utf-8");
            return httpd_resp_sendstr(request, control_html);
        }, .user_ctx = nullptr},
        {.uri = "/control.js", .method = HTTP_GET, .handler = [](httpd_req_t* request) { return script(request, control_js); }, .user_ctx = nullptr},
        {.uri = "/api/control", .method = HTTP_POST, .handler = control_request, .user_ctx = nullptr},
        {.uri = "/api/latest", .method = HTTP_GET, .handler = live, .user_ctx = nullptr},
        {.uri = "/api/history", .method = HTTP_GET, .handler = history, .user_ctx = nullptr}
    };
    for (const auto& route : routes) {
        result = httpd_register_uri_handler(server, &route);
        if (result != ESP_OK) return result;
    }
    return ESP_OK;
}
} // namespace app::web_dashboard
