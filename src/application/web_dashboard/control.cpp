#include "application/web_dashboard/http.h"
#include "application/app.h"
#include "application/calibration_console/calibration_console.h"
#include "application/calibration_console/manual_pumps.h"
#include "application/pump_calibration/log.h"
#include <algorithm>
#include "sdkconfig.h"

#include <cstdio>
#include <cstring>

namespace app::web_dashboard {
namespace {
using calibration_console::Arguments;
constexpr char password[] = CONFIG_REACTOR_WEB_CONTROL_PASSWORD;

// A custom header also keeps cross-origin forms from issuing commands.
bool authorized(httpd_req_t* request)
{
    if (sizeof(password) < 13 || sizeof(password) > 65) return false;
    char supplied[sizeof(password)];
    if (httpd_req_get_hdr_value_str(request, "X-Reactor-Key", supplied, sizeof(supplied)) != ESP_OK ||
        std::strlen(supplied) != sizeof(password) - 1) return false;
    unsigned difference = 0;
    for (std::size_t i = 0; i < sizeof(password) - 1; ++i)
        difference |= static_cast<unsigned char>(supplied[i] ^ password[i]);
    return difference == 0;
}

std::uint32_t hex_header(httpd_req_t* request, const char* header)
{
    char text[9];
    if (httpd_req_get_hdr_value_str(request, header, text, sizeof(text)) != ESP_OK ||
        std::strlen(text) != 8) return 0;
    std::uint32_t id = 0;
    for (const char ch : std::string_view(text)) {
        if (ch >= '0' && ch <= '9') id = (id << 4) | (ch - '0');
        else if (ch >= 'a' && ch <= 'f') id = (id << 4) | (ch - 'a' + 10);
        else return 0;
    }
    return id;
}

bool read_command(httpd_req_t* request, char (&line)[96])
{
    const auto size = request->content_len;
    if (size == 0 || size >= sizeof(line)) return false;
    std::size_t received = 0;
    while (received < size) {
        const int count = httpd_req_recv(request, line + received, size - received);
        if (count <= 0) return false;
        received += count;
    }
    for (std::size_t i = 0; i < received; ++i)
        if (line[i] < 32 || line[i] > 126) return false;
    line[received] = '\0';
    return true;
}

// Only fixed firmware messages are sent through this helper.
esp_err_t message(httpd_req_t* request, const char* text, const char* status = "200 OK")
{
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, text);
}

void voltage(char (&out)[24], const sensor_data::Reading& reading)
{
    if (std::isfinite(reading.board_mv))
        std::snprintf(out, sizeof(out), "%.1f", static_cast<double>(reading.board_mv));
    else
        std::strcpy(out, "null");
}

esp_err_t report(httpd_req_t* request, std::uint32_t session)
{
    calibration_console::CalibrationResult result;
    std::array<float, system_config::pump_count> duties;
    state_machine::State state;
    bool lease, pending;
    std::uint32_t generation;
    {
        std::lock_guard<std::recursive_mutex> lock(control_mutex());
        lease = manual_pumps::renew_web(session);
        generation = manual_pumps::start_generation();
        duties = manual_pumps::commanded_duties();
        result = calibration_console::last_calibration();
        state = reactor_state();
        pending = calibration_console::calibration_active();
    }
    char anode_ph[24], cathode_ph[24], turb[24];
    voltage(anode_ph, result.sample.anode_ph);
    voltage(cathode_ph, result.sample.cathode_ph);
    voltage(turb, result.sample.turbidity);
    char response[640];
    const auto size = std::snprintf(response, sizeof(response),
        R"json({"state":"%s","lease":%s,"generation":%lu,"pending":%s,"duties":[%.2f,%.2f,%.2f],"ticket":%lu,"message":"%s","has_sample":%s,"anode_ph_mv":%s,"cathode_ph_mv":%s,"turb_mv":%s,"anode_ph_status":"%s","cathode_ph_status":"%s","turb_status":"%s"})json",
        state_machine::name(state), lease ? "true" : "false", static_cast<unsigned long>(generation), pending ? "true" : "false",
        duties[0], duties[1], duties[2], static_cast<unsigned long>(result.ticket),
        result.message ? result.message : "", result.has_sample ? "true" : "false",
        anode_ph, cathode_ph, turb, sensor_status_text(result.sample.anode_ph), sensor_status_text(result.sample.cathode_ph),
        sensor_status_text(result.sample.turbidity));
    if (size < 0 || size >= static_cast<int>(sizeof(response))) return ESP_FAIL;
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, response, size);
}

esp_err_t pump_csv(httpd_req_t* request)
{
    // The HTTP server serializes handlers. Copy once so rows stay consistent during export.
    static pump_calibration::Log log;
    pump_calibration::snapshot(log);
    httpd_resp_set_type(request, "text/csv; charset=utf-8");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=pump-calibration.csv");
    constexpr char header[] = "pwm_duty_pct,measured_flow_ml_min,pump,trial_sequence\r\n";
    if (httpd_resp_send_chunk(request, header, sizeof(header) - 1) != ESP_OK) return ESP_FAIL;
    for (std::size_t i = 0; i < log.size(); ++i) {
        const auto& point = log.oldest(i);
        char row[96];
        const int length = std::snprintf(row, sizeof(row), "%.8g,%.8g,%s,%lu\r\n",
            point.duty_percent, point.flow_ml_min,
            pump_calibration::pump_names[static_cast<std::size_t>(point.pump)].data(),
            static_cast<unsigned long>(log.sequence(i)));
        if (length < 0 || length >= static_cast<int>(sizeof(row)) ||
            httpd_resp_send_chunk(request, row, length) != ESP_OK) return ESP_FAIL;
    }
    return httpd_resp_send_chunk(request, nullptr, 0);
}

const char* save_pump_point(const Arguments& args, std::uint32_t& ticket)
{
    const auto& pumps = pump_calibration::pump_names;
    const auto name = std::find(pumps.begin(), pumps.end(), args[1]);
    calibration::Request point{calibration::Action::PumpPoint};
    if (args.count != 4 || name == pumps.end() || !args.number(2, point.first) ||
        !args.number(3, point.second) || point.first < 0 || point.first > 100 || point.second < 0)
        return "ERROR: enter a pump, duty from 0 to 100, and measured flow at least zero";
    point.pump = static_cast<system_config::Pump>(name - pumps.begin());
    return calibration_console::submit(point, &ticket);
}

const char* execute(const Arguments& args, std::uint32_t session, std::uint32_t generation, std::uint32_t& ticket)
{
    std::lock_guard<std::recursive_mutex> lock(control_mutex());
    if (args[0] == "stop" && args.count == 2) return manual_pumps::stop_web(args[1]);
    if (!calibration_console::ready()) return "ERROR: control task unavailable";
    if (args[0] == "point") return save_pump_point(args, ticket);
    if (args[0] == "pwm") {
        float duty, seconds;
        if (args.count != 4 || !args.number(2, duty) || !args.number(3, seconds))
            return "ERROR: enter PWM duty and duration";
        return manual_pumps::start_pwm_web(args[1], duty, seconds, session, generation,
                                          calibration_console::calibration_active());
    }
    if (args[0] == "run") {
        float flow, seconds;
        if (args.count != 4 || !args.number(2, flow) || !args.number(3, seconds))
            return "ERROR: enter a flow and duration";
        return manual_pumps::start_web(args[1], flow, seconds, session, generation,
                                      calibration_console::calibration_active());
    }
    if (args[0] == "cal" && args[1] != "show") {
        calibration::Request request;
        if (const char* error = calibration::parse(args, request)) return error;
        return calibration_console::submit(request, &ticket);
    }
    return "ERROR: unknown command";
}
} // namespace

esp_err_t control_request(httpd_req_t* request)
{
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (sizeof(password) < 13 || sizeof(password) > 65)
        return message(request, "Web control is disabled in firmware settings.", "403 Forbidden");
    if (!authorized(request)) return message(request, "Enter the web control password.", "403 Forbidden");
    const auto session = hex_header(request, "X-Reactor-Session");
    const auto generation = hex_header(request, "X-Reactor-Generation");
    char line[96];
    Arguments args;
    if (!session || !read_command(request, line) || !args.parse(line) || !args.count)
        return message(request, "Invalid command.", "400 Bad Request");
    if (args[0] == "status" && args.count == 1) return report(request, session);
    if (args[0] == "pump-csv" && args.count == 1) return pump_csv(request);

    std::uint32_t ticket = 0;
    if (const char* result = execute(args, session, generation, ticket)) {
        const bool failed = std::strncmp(result, "ERROR:", 6) == 0 || std::strncmp(result, "PUMP FAULT", 10) == 0;
        return message(request, result, failed ? "409 Conflict" : "200 OK");
    }
    char text[16];
    std::snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(ticket));
    return message(request, text, "202 Accepted");
}
} // namespace app::web_dashboard
