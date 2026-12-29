#include "application/calibration_console/manual_pumps.h"
#include "application/app.h"
#include "application/pump_manager/pump_manager.h"
#include "driver/serial/serial.h"
#include "hal/serial/serial.h"
#include "esp_timer.h"

#include <algorithm>
#include <cstdio>

namespace app::manual_pumps
{
namespace
{
using drivers::serial::write_line;
struct Channel {
    int64_t deadline_us = 0;
    float duty = 0;
};
std::array<Channel, system_config::pump_count> channels{};
constexpr std::array<std::string_view, system_config::pump_count> names{"inlet", "outlet1", "outlet2"};
bool fault = false;
std::uint32_t web_session = 0;
std::uint32_t generation = 1;
int64_t web_deadline_us = 0;
constexpr int64_t web_lease_us = 4000000;

std::size_t pump_index(std::string_view name)
{
    return static_cast<std::size_t>(std::find(names.begin(), names.end(), name) - names.begin());
}

bool can_start(bool calibration_pending)
{
    return !calibration_pending && !fault && pump_manager::is_ready() &&
        app::reactor_state() == state_machine::State::Idle;
}

bool valid_seconds(float seconds)
{
    return seconds >= 1 && seconds <= 60 && std::floor(seconds) == seconds;
}

// A failed duty write can leave the physical output uncertain. Stop every channel.
bool set_duty(std::size_t index, float percent)
{
    if (pump_manager::set_manual_duty(static_cast<system_config::Pump>(index), percent))
        return true;
    fault = true;
    app::command(state_machine::Event::FaultDetected);
    write_line("PUMP FAULT: inspect hardware before reboot");
    return false;
}
} // namespace

// Route operator STOP through the FSM so its state and outputs agree.
const char* stop_message()
{
    std::lock_guard<std::recursive_mutex> lock(app::control_mutex());
    const bool stopped = app::command(state_machine::Event::Stop);
    return stopped && !fault ? "All pumps commanded off" : "PUMP FAULT: inspect hardware before reboot";
}

void request_stop() { write_line(stop_message()); }

bool active()
{
    return std::any_of(channels.begin(), channels.end(), [](const Channel& p) { return p.deadline_us != 0; });
}

bool stop_all()
{
    const bool stopped = pump_manager::stop_all();
    channels.fill({});
    web_session = 0;
    if (++generation == 0) ++generation;
    if (!stopped)
        fault = true;
    return stopped;
}

void tick(bool connected)
{
    if (!active())
        return;
    const auto now = esp_timer_get_time();
    const bool owner_present = web_session ? now < web_deadline_us : connected;
    if (!owner_present || app::reactor_state() != state_machine::State::Idle) {
        request_stop();
        return;
    }
    for (std::size_t i = 0; i < channels.size(); ++i) {
        if (!channels[i].deadline_us || now < channels[i].deadline_us)
            continue;
        if (!set_duty(i, 0))
            return;
        channels[i] = {};
        char message[80];
        std::snprintf(message, sizeof(message), "%s timed stop: output commanded off", names[i].data());
        write_line(message);
    }
    if (!active()) web_session = 0;
}

std::array<float, system_config::pump_count> commanded_duties()
{
    std::array<float, system_config::pump_count> duties{};
    for (std::size_t i = 0; i < duties.size(); ++i) duties[i] = channels[i].duty;
    return duties;
}

std::uint32_t start_generation() { return generation; }

bool renew_web(std::uint32_t session)
{
    const auto now = esp_timer_get_time();
    if (!session || session != web_session || now >= web_deadline_us) return false;
    web_deadline_us = now + web_lease_us;
    return true;
}

const char* stop_web(std::string_view name)
{
    if (name == "all") return stop_message();
    const auto index = pump_index(name);
    if (index == names.size()) return "ERROR: unknown pump";
    // Individual STOP cannot leave a group run with an unbalanced flow.
    if (web_session && std::count_if(channels.begin(), channels.end(),
            [](const Channel& channel) { return channel.deadline_us != 0; }) > 1)
        return stop_message();
    if (app::reactor_state() != state_machine::State::Idle) return stop_message();
    if (++generation == 0) ++generation;
    if (!channels[index].deadline_us) return "Selected pump already off";
    if (!set_duty(index, 0)) return "ERROR: PWM stop failed";
    channels[index] = {};
    if (!active()) web_session = 0;
    return "Selected pump commanded off";
}

namespace {
const char* web_start_blocker(float seconds, std::uint32_t session,
                              std::uint32_t expected_generation, bool calibration_pending)
{
    if (expected_generation != generation) return "ERROR: control state changed; retry after refresh";
    if (!session || !can_start(calibration_pending))
        return "ERROR: pumps require IDLE, healthy outputs and no pending calibration";
    if (active()) return "ERROR: stop the current run first";
    if (!valid_seconds(seconds)) return "ERROR: enter 1-60 whole seconds";
    return nullptr;
}

constexpr double inlet_slope = 1.66214; // mL/min per PWM percentage point
constexpr double inlet_intercept = -69.56428;
constexpr float inlet_min_duty = 65.0f;
constexpr float inlet_max_duty = 100.0f;
constexpr float inlet_min_flow = static_cast<float>(inlet_slope * inlet_min_duty + inlet_intercept);
constexpr float inlet_max_flow = static_cast<float>(inlet_slope * inlet_max_duty + inlet_intercept);

const char* start_web_duties(const std::array<float, system_config::pump_count>& duties,
                             float seconds, std::uint32_t session)
{
    const auto now = esp_timer_get_time();
    if (++generation == 0) ++generation;
    web_session = session;
    web_deadline_us = now + web_lease_us;
    const auto deadline = now + static_cast<int64_t>(seconds) * 1000000;
    for (std::size_t i = 0; i < duties.size(); ++i) {
        if (!duties[i]) continue;
        if (!set_duty(i, duties[i])) return "ERROR: PWM write failed";
        channels[i] = {deadline, duties[i]};
    }
    return "Timed run started";
}
} // namespace

const char* start_web(std::string_view name, float flow, float seconds,
                      std::uint32_t session, std::uint32_t expected_generation, bool calibration_pending)
{
    if (const char* error = web_start_blocker(seconds, session, expected_generation, calibration_pending))
        return error;
    if (!std::isfinite(flow) || flow <= 0) return "ERROR: enter positive flow";
    const bool all = name == "all";
    const auto selected = pump_index(name);
    if (!all && selected == names.size()) return "ERROR: unknown pump";

    const auto reference = system_config::default_pump_config();
    std::array<float, system_config::pump_count> duties{};
    for (std::size_t i = 0; i < duties.size(); ++i) {
        if (!all && i != selected) continue;
        if (i == static_cast<std::size_t>(system_config::Pump::Inlet)) {
            if (flow < inlet_min_flow || flow > inlet_max_flow)
                return "ERROR: inlet target is outside its calibrated 65-100% PWM range";
            // Bound roundoff at the measured endpoints after rejecting out-of-range flow.
            duties[i] = std::clamp(static_cast<float>((flow - inlet_intercept) / inlet_slope),
                                   inlet_min_duty, inlet_max_duty);
            continue;
        }
        // The outlet reference flows still define the group split and outlet estimates.
        const float target = all ? flow * (reference[i].target_flow_ml_min / reference[0].target_flow_ml_min) : flow;
        const float duty = target / reference[i].target_flow_ml_min * reference[i].duty_percent;
        if (!std::isfinite(duty) || duty < 0.1f || duty > 100)
            return "ERROR: target is outside the supported PWM range";
        duties[i] = duty;
    }
    return start_web_duties(duties, seconds, session);
}

const char* start_pwm_web(std::string_view name, float duty, float seconds, std::uint32_t session,
                          std::uint32_t expected_generation, bool calibration_pending)
{
    if (const char* error = web_start_blocker(seconds, session, expected_generation, calibration_pending))
        return error;
    const auto index = pump_index(name);
    if (index == names.size()) return "ERROR: choose one pump for a calibration run";
    if (!std::isfinite(duty) || duty < 0.1f || duty > 100)
        return "ERROR: test duty must be between 0.1 and 100 percent";
    std::array<float, system_config::pump_count> duties{};
    duties[index] = duty;
    return start_web_duties(duties, seconds, session);
}

void command(const calibration_console::Arguments& args, bool calibration_pending)
{
    if (args.count == 2 && args[1] == "stop") {
        request_stop();
        return;
    }
    if (args.count == 2 && args[1] == "status") {
        char message[160];
        std::snprintf(message, sizeof(message),
                      "Commanded duties: inlet=%.1f outlet1=%.1f outlet2=%.1f; fault=%d", channels[0].duty,
                      channels[1].duty, channels[2].duty, fault);
        write_line(message);
        return;
    }
    const auto index = pump_index(args[1]);
    if (index == names.size()) {
        write_line("pump inlet|outlet1|outlet2 DUTY SECONDS; pump NAME stop; pump stop; pump status");
        return;
    }
    if (args.count == 3 && args[2] == "stop") {
        if (web_session || app::reactor_state() != state_machine::State::Idle) {
            request_stop(); // Coordinated reactor operation requires every pump.
        } else if (set_duty(index, 0)) {
            channels[index] = {};
            write_line("Selected pump commanded off");
        }
        return;
    }
    float duty = 0, seconds = 0;
    if (args.count != 4 || !args.number(2, duty) || !args.number(3, seconds) || duty <= 0 || duty > 100 ||
        !valid_seconds(seconds)) {
        write_line("ERROR: duty must be >0..100%; duration 1..60 whole seconds");
        return;
    }
    if (web_session || !hal::serial::connected() || !can_start(calibration_pending)) {
        write_line("ERROR: manual pumps require IDLE, healthy outputs, USB and no pending calibration");
        return;
    }
    if (channels[index].deadline_us) {
        write_line("ERROR: stop this pump before restarting; timer cannot be extended");
        return;
    }
    const auto deadline = esp_timer_get_time() + static_cast<int64_t>(seconds) * 1000000;
    if (set_duty(index, duty)) {
        channels[index] = {deadline, duty};
        write_line("Selected pump started; independent timer active (sensor guards bypassed)");
    }
}
} // namespace app::manual_pumps
