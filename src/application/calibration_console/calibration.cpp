#include "application/calibration_console/calibration.h"
#include "application/sensor_manager/sensor_manager.h"
#include "application/pump_calibration/log.h"
#include "driver/serial/serial.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <array>
#include <cstdio>

namespace app::calibration
{
namespace
{
using drivers::serial::write_line;
using Values = std::array<float, 2>;
constexpr char ph_key[] = "ph_v1", ec_key[] = "ec_v1", turbidity_key[] = "turb_ref_v1";
nvs_handle_t storage;
bool ready = false;

// Keep the original two-float NVS layout for boards calibrated with older firmware.
bool load(const char* key, Values& values)
{
    size_t size = sizeof(values);
    return ready && nvs_get_blob(storage, key, values.data(), &size) == ESP_OK && size == sizeof(values);
}

// Report each stored pair, including the optional turbidity reference point.
void show()
{
    for (const char* key : {ph_key, ec_key, turbidity_key}) {
        Values values{};
        char message[96];
        if (load(key, values)) {
            std::snprintf(message, sizeof(message), "%s: %.5f %.5f", key, values[0], values[1]);
        } else {
            std::snprintf(message, sizeof(message), "%s: no saved record", key);
        }
        write_line(message);
    }
}
} // namespace

void init()
{
    ready = nvs_flash_init() == ESP_OK && nvs_open("reactor_cal", NVS_READWRITE, &storage) == ESP_OK;
    if (!ready)
        write_line("Calibration storage unavailable");
    if (ready) pump_calibration::load(storage);
    Values v{};
    if (load(ph_key, v) && !sensor_manager::set_ph_calibration({v[0], v[1], true}))
        write_line("Saved pH calibration rejected");
    if (load(ec_key, v) && !sensor_manager::set_ec_calibration({v[0], v[1], true}))
        write_line("Saved EC calibration rejected");
}

const char* parse(const calibration_console::Arguments& args, Request& request)
{
    if (args.count == 2 && (args[1] == "read" || args[1] == "show")) {
        request.action = args[1] == "read" ? Action::Read : Action::Show;
        return nullptr;
    }
    if (args.count != 4 || !args.number(2, request.first) || !args.number(3, request.second))
        return "ERROR: expected two finite calibration values; use help";
    if (args[1] == "ph") {
        request.action = Action::Ph;
        if (!system_config::PhCalibration{request.first, request.second, true}.valid())
            return "ERROR: pH reference voltages outside supported windows";
    } else if (args[1] == "ec") {
        request.action = Action::Ec;
        if (!system_config::EcCalibration{request.first, request.second, true}.valid())
            return "ERROR: EC factors must be between 0.5 and 1.5";
    } else if (args[1] == "turb") {
        request.action = Action::Turbidity;
        if (request.first < 0 || request.second <= 0 || request.second > 4500)
            return "ERROR: invalid NTU reference or board voltage";
    } else {
        return "ERROR: unknown sensor";
    }
    return nullptr;
}

const char* execute(const Request& request, sensor_data::Snapshot* reading)
{
    if (request.action == Action::Read) {
        const auto s = sensor_manager::sample();
        if (reading) {
            *reading = s;
            return "Sensor voltages read";
        }
        char message[180];
        std::snprintf(
            message, sizeof(message),
            "board mV: pH=%.2f EC=%.2f turb=%.2f; status=%d/%d/%d; inspect errors before using readings",
            s.ph.board_mv, s.ec.board_mv, s.turbidity.board_mv, int(s.ph.status), int(s.ec.status),
            int(s.turbidity.status));
        write_line(message);
        return nullptr;
    }
    if (!ready) {
        return "ERROR: NVS unavailable";
    }
    if (request.action == Action::PumpPoint)
        return pump_calibration::append(storage, {request.pump, request.first, request.second});
    if (request.action == Action::Show) {
        show();
        return nullptr;
    }
    const bool ph = request.action == Action::Ph;
    const char* key = ph ? ph_key : request.action == Action::Ec ? ec_key : turbidity_key;
    const Values values{request.first, request.second};
    // Keep the live coefficients until the new record has been committed.
    if (nvs_set_blob(storage, key, values.data(), sizeof(values)) != ESP_OK || nvs_commit(storage) != ESP_OK) {
        return "ERROR: save failed; live calibration unchanged";
    }
    if (request.action == Action::Turbidity) {
        return "Saved turbidity reference (replaces previous point); NTU conversion not implemented";
    }
    const bool applied = ph ? sensor_manager::set_ph_calibration({request.first, request.second, true})
                            : sensor_manager::set_ec_calibration({request.first, request.second, true});
    return applied ? "Calibration saved and applied" : "Saved, but sensor unavailable; not applied live";
}
} // namespace app::calibration
