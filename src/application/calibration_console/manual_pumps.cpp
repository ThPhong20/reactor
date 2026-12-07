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

// A failed duty write can leave the physical output uncertain. Stop every channel.
bool set_duty(std::size_t index, float percent)
{
    if (pump_manager::set_manual_duty(static_cast<system_config::Pump>(index), percent))
        return true;
    fault = true;
    request_stop();
    return false;
}
} // namespace

// Route operator STOP through the FSM so its state and outputs agree.
void request_stop()
{
    std::lock_guard<std::recursive_mutex> lock(app::control_mutex());
    const bool stopped = app::command(state_machine::Event::Stop);
    write_line(stopped && !fault ? "All pumps commanded off" : "PUMP FAULT: inspect hardware before reboot");
}

bool active()
{
    return std::any_of(channels.begin(), channels.end(), [](const Channel& p) { return p.deadline_us != 0; });
}

bool stop_all()
{
    const bool stopped = pump_manager::stop_all();
    channels.fill({});
    if (!stopped)
        fault = true;
    return stopped;
}

void tick(bool connected)
{
    if (!active())
        return;
    if (!connected || app::reactor_state() != state_machine::State::Idle) {
        request_stop();
        return;
    }
    const auto now = esp_timer_get_time();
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
    const auto name = std::find(names.begin(), names.end(), args[1]);
    if (name == names.end()) {
        write_line("pump inlet|outlet1|outlet2 DUTY SECONDS; pump NAME stop; pump stop; pump status");
        return;
    }
    const auto index = static_cast<std::size_t>(name - names.begin());
    if (args.count == 3 && args[2] == "stop") {
        if (app::reactor_state() != state_machine::State::Idle) {
            request_stop(); // Coordinated reactor operation requires every pump.
        } else if (set_duty(index, 0)) {
            channels[index] = {};
            write_line("Selected pump commanded off");
        }
        return;
    }
    float duty = 0, seconds = 0;
    if (args.count != 4 || !args.number(2, duty) || !args.number(3, seconds) || duty <= 0 || duty > 100 ||
        seconds < 1 || seconds > 60 || std::floor(seconds) != seconds) {
        write_line("ERROR: duty must be >0..100%; duration 1..60 whole seconds");
        return;
    }
    if (calibration_pending || !hal::serial::connected() ||
        app::reactor_state() != state_machine::State::Idle || fault || !pump_manager::is_ready()) {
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
