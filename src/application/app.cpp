#include "application/app.h"
#ifdef ESP_PLATFORM
#include "application/calibration_console/calibration_console.h"
#include "application/calibration_console/manual_pumps.h"
#include <cstdio>
#ifdef REACTOR_WEB_ENABLED
#include "application/web_dashboard/dashboard.h"
#endif
#endif

#include "application/data_store/data_store.h"
#include "application/display_manager/display_manager.h"
#include "application/pump_manager/pump_manager.h"
#include "application/scheduler/scheduler.h"
#include "application/sensor_manager/sensor_manager.h"
#include "application/telemetry/telemetry.h"
#include "common/system_config.h"

namespace app {
namespace {
data_store::Store history;
bool display_ready = false;
std::recursive_mutex controls;
// Every FSM shutdown also cancels the console timers under the same control lock.
#ifdef ESP_PLATFORM
constexpr auto stop_pumps = manual_pumps::stop_all;
#else
constexpr auto stop_pumps = pump_manager::stop_all;
#endif
state_machine::Machine reactor({pump_manager::start_all, stop_pumps, nullptr});

// Collect the latest sample and hardware readiness for the FSM.
state_machine::Inputs control_inputs()
{
    state_machine::Inputs inputs;
    history.latest(inputs.sample);
    inputs.now_ms = scheduler::uptime_ms();
    inputs.pumps_ready = pump_manager::is_ready();
    inputs.duties_ready = pump_manager::operating_duties_ready();
    // No verified combined flow calibration, interlock inputs, or PSU backend
    // exists yet. Keep these guards false; do not simulate readiness on hardware.
    return inputs;
}

// Log the current FSM state and its reason.
void report_state(state_machine::State state, state_machine::Reason reason)
{
    telemetry::report_state(state_machine::name(state), state_machine::description(reason));
}
struct Cycle {
    sensor_data::Record sample;
    state_machine::State state;
    state_machine::Reason reason;
    bool state_changed;
};

// Update the history and FSM together, then hand off copies for reporting.
Cycle process_readings(const sensor_data::Snapshot& readings, std::uint64_t sampled_at_ms)
{
    std::lock_guard<std::recursive_mutex> lock(controls);
    history.push(readings, sampled_at_ms);
    const auto previous_state = reactor.state();
    const auto previous_reason = reactor.reason();
    if (previous_state == state_machine::State::Init) reactor.initialize(pump_manager::is_ready());
    const auto inputs = control_inputs();
    reactor.handle(state_machine::Event::Tick, inputs);
    return {inputs.sample, reactor.state(), reactor.reason(),
            previous_state != reactor.state() || previous_reason != reactor.reason()};
}

// Report a completed cycle without holding the actuator lock.
void publish(const Cycle& cycle, bool logging_enabled)
{
    if (logging_enabled && cycle.state_changed) report_state(cycle.state, cycle.reason);
    if (display_ready && !display_manager::update(cycle.sample, scheduler::uptime_ms(),
            state_machine::name(cycle.state), state_machine::description(cycle.reason))) {
        display_ready = false;
        if (logging_enabled) telemetry::report_display_status(false);
    }
#ifdef ESP_PLATFORM
    // Confirm startup on the UART bridge even while USB streaming is disabled.
    if (cycle.sample.sequence == 1 || cycle.sample.sequence == 3) {
        const auto& sensors = cycle.sample.sensors;
        std::printf("Reactor sample %llu at %llu ms: FSM=%s (%s), TFT=%s, board mV anode pH=%.0f cathode pH=%.0f turb=%.0f\n",
                    static_cast<unsigned long long>(cycle.sample.sequence),
                    static_cast<unsigned long long>(cycle.sample.sampled_at_ms),
                    state_machine::name(cycle.state), state_machine::description(cycle.reason),
                    display_ready ? "updated" : "unavailable",
                    sensors.anode_ph.board_mv, sensors.cathode_ph.board_mv, sensors.turbidity.board_mv);
    }
    logging_enabled = logging_enabled && calibration_console::streaming();
#endif
    if (logging_enabled) telemetry::report_sensors(cycle.sample.sensors);
}

void wait_for_sample(int interval_ms)
{
#ifdef ESP_PLATFORM
    // Calibration requests share one deadline, even if several arrive during the wait.
    const auto next_sample = scheduler::uptime_ms() + interval_ms;
    for (auto now = scheduler::uptime_ms(); now < next_sample; now = scheduler::uptime_ms()) {
        calibration_console::poll(static_cast<int>(next_sample - now));
    }
#else
    scheduler::wait_for_next_tick(interval_ms);
#endif
}
} // namespace

// Share the short control lock with the serial actuator task.
std::recursive_mutex& control_mutex() { return controls; }

// Return the current reactor state.
state_machine::State reactor_state()
{
    std::lock_guard<std::recursive_mutex> lock(controls);
    return reactor.state();
}

bool latest_reading(sensor_data::Record& out, state_machine::State& state)
{
    std::lock_guard<std::recursive_mutex> lock(controls);
    state = reactor.state();
    return history.latest(out);
}

std::size_t copy_history(HistorySnapshot& out)
{
    std::lock_guard<std::recursive_mutex> lock(controls);
    const auto count = history.size();
    for (std::size_t i = 0; i < count; ++i) history.newest(count - 1 - i, out[i]);
    return count;
}

// Handle one FSM event and report the result on serial.
bool command(state_machine::Event event)
{
    std::lock_guard<std::recursive_mutex> lock(controls);
#ifdef ESP_PLATFORM
    if (event == state_machine::Event::Start && calibration_console::busy()) return false;
#endif
    const bool accepted = reactor.handle(event, control_inputs());
    if (system_config::default_config().logging_enabled) report_state(reactor.state(), reactor.reason());
    return accepted;
}

// Initialize monitoring and the FSM with pump outputs off.
void init()
{
    // Prepare PWM outputs at zero duty before normal application work. The saved
    // inlet calibration is not a startup command; the main loop does not start pumps.
    const bool pumps_ready = pump_manager::init();
    // Give both managers the same pin map so custom sensor/display settings
    // cannot silently take ownership of each other's GPIOs.
    const auto sensors = system_config::default_sensor_config();
    const auto display = system_config::default_display_config();
    const bool sensors_ready = sensor_manager::init(sensors, display);
    history.clear();
#ifdef ESP_PLATFORM
    calibration_console::init();
#endif
    reactor.initialize(pumps_ready);
    reactor.handle(state_machine::Event::Tick, control_inputs());
    display_ready = display_manager::init(display, sensors);
    if (display_ready) display_ready = display_manager::update({}, scheduler::uptime_ms());
    if (system_config::default_config().logging_enabled) {
        telemetry::report_startup();
        telemetry::report_pump_initialization(pumps_ready);
        telemetry::report_sensor_initialization(sensors_ready);
        telemetry::report_display_status(display_ready);
        report_state(reactor.state(), reactor.reason());
    }
#ifdef ESP_PLATFORM
    calibration_console::start();
    std::printf("Reactor initialized: pump PWM=%s, sensors=%s, TFT=%s. Commands use native USB.\n",
                pumps_ready ? "ready" : "failed", sensors_ready ? "ready" : "check inputs",
                display_ready ? "ready" : "unavailable");
#endif
#if defined(ESP_PLATFORM) && defined(REACTOR_WEB_ENABLED)
    web_dashboard::start();
#endif
    // Hardware interlocks and electrolysis power control remain unimplemented.
}

// Continuously sample, store, evaluate the FSM, and update outputs.
[[noreturn]] void run()
{
    const auto config = system_config::default_config();
    while (true) {
#ifdef ESP_PLATFORM
        calibration_console::poll();
#endif
        // Timestamp before acquisition so a slow input cannot make older data look fresh.
        const auto sampled_at_ms = scheduler::uptime_ms();
        const auto cycle = process_readings(sensor_manager::sample(), sampled_at_ms);
        publish(cycle, config.logging_enabled);
        wait_for_sample(config.sample_interval_ms);
    }
}

} // namespace app
