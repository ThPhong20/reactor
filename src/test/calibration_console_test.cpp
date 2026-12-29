// Compile the production console with virtual USB, clock, NVS, and task adapters.
#include "application/calibration_console/calibration_console.h"
#include "application/calibration_console/manual_pumps.h"
#include "application/display_manager/display_manager.h"
#include "application/scheduler/scheduler.h"
#include "application/app.h"
#include "application/pump_manager/pump_manager.h"
#include "application/pump_calibration/log.h"
#include "application/sensor_manager/sensor_manager.h"
#include "sdk.h"
#include <stdexcept>
#include <iostream>
namespace
{
std::array<float, 3> outputs{};
bool write_ok = true;
int starts = 0;
int samples = 0, ph_updates = 0, cathode_updates = 0;
// Include the failed expression when a serial sequence produces an unexpected result.
#define REQUIRE(condition)                                                                                     \
    do {                                                                                                       \
        if (!(condition))                                                                                      \
            throw std::runtime_error(#condition);                                                              \
    } while (false)
void send(const char* text)
{
    fake::input = text;
    app::calibration_console::poll_input();
}
} // namespace
namespace app::scheduler
{
std::uint64_t uptime_ms() { return fake::now / 1000; }
void wait_for_next_tick(int ms) { fake::now += ms * 1000LL; }
} // namespace app::scheduler
namespace app::display_manager
{
bool init(const system_config::DisplayConfig&, const system_config::SensorConfig&) { return false; }
bool update(const sensor_data::Record&, std::uint64_t, const char*, const char*) { return false; }
} // namespace app::display_manager
namespace app::pump_manager
{
bool init() { return true; }
bool operating_duties_ready() { return true; }
bool start_all() { throw std::runtime_error("unexpected automatic pump start"); }
bool is_ready() { return true; }
bool stop_all()
{
    outputs.fill(0);
    return write_ok;
}
bool set_manual_duty(Pump pump, float duty)
{
    if (!write_ok)
        return false;
    if (duty > 0)
        ++starts;
    outputs[static_cast<unsigned>(pump)] = duty;
    return true;
}
} // namespace app::pump_manager
namespace app::sensor_manager
{
bool init(const system_config::SensorConfig&, const system_config::DisplayConfig&) { return true; }
sensor_data::Snapshot sample()
{
    ++samples;
    return {};
}
bool set_ph_calibration(system_config::PhProbe probe, const system_config::PhCalibration&)
{
    if (probe == system_config::PhProbe::Anode) ++ph_updates;
    else ++cathode_updates;
    return true;
}
} // namespace app::sensor_manager
// Exercise real command dispatch without invoking the infinite FreeRTOS task loop.
int main(int argc, char** argv)
{
    try {
        REQUIRE(argc == 2);
        using namespace app::calibration_console;
        app::init();
        poll_input(); // Establish a new USB session and flush stale RX.
        const std::string scenario = argv[1];
        if (scenario == "timers") {
            send("pump inlet 90 1\npump outlet1 65 2\npump outlet2 42 3\n");
            REQUIRE(outputs[0] == 90 && outputs[1] == 65 && outputs[2] == 42);
            // No monitoring poll: a stuck TFT/sensor cannot prevent these ticks.
            fake::now = 1000000;
            poll_input();
            REQUIRE(outputs[0] == 0 && outputs[1] == 65);
            fake::now = 2000000;
            poll_input();
            REQUIRE(outputs[1] == 0 && outputs[2] == 42);
            fake::now = 3000000;
            poll_input();
            REQUIRE(outputs[2] == 0);
        } else if (scenario == "stop") {
            send("pump inlet 90 10\npump outlet1 65 10\n");
            send("pump inlet stop\n");
            REQUIRE(outputs[0] == 0 && outputs[1] == 65);
            send("pump inlet 90 10\n!pump inlet 90 10\n");
            REQUIRE(outputs[1] == 0 && outputs[0] == 0 && starts == 2);
        } else if (scenario == "fsm_stop") {
            send("pump inlet 90 60\n");
            REQUIRE(busy());
            REQUIRE(app::command(app::state_machine::Event::Stop));
            REQUIRE(!busy() && outputs[0] == 0);
            send("cal read\n");
            poll();
            REQUIRE(samples == 1);
        } else if (scenario == "disconnect") {
            send("pump outlet1 65 10\npump inlet 90 ");
            fake::connected = false;
            poll_input();
            REQUIRE(outputs[1] == 0);
            fake::connected = true;
            fake::input = "5\n";
            poll_input();
            send("5\n");
            REQUIRE(outputs[0] == 0);
        } else if (scenario == "expiry") {
            send("pump inlet 90 ");
            fake::now = 5000000;
            send("5\n");
            REQUIRE(outputs[0] == 0);
            send("pump inlet 90 1\n");
            REQUIRE(outputs[0] == 90);
        } else if (scenario == "invalid") {
            send("pump inlet nan 1\npump inlet 101 1\npump inlet 90 0\n");
            REQUIRE(outputs[0] == 0);
            send("pump inlet 90 1\n");
            fake::now = 500000;
            send("pump inlet 90 60\n");
            fake::now = 1000000;
            poll_input();
            REQUIRE(outputs[0] == 0);
        } else if (scenario == "calibration") {
            send("cal ph 1500 2032\n");
            REQUIRE(ph_updates == 0 && busy());
            send("pump inlet 90 1\n");
            REQUIRE(outputs[0] == 0);
            poll();
            REQUIRE(ph_updates == 1 && !busy() && fake::records.count("ph_v1"));
            init();
            REQUIRE(ph_updates == 2 && cathode_updates == 0); // Legacy pH record belongs to the anode.
            send("cal cathode 1460 2070\n");
            poll();
            REQUIRE(cathode_updates == 1 && ph_updates == 2);
            REQUIRE(fake::records.at("ph_v1") != fake::records.at("cathode_ph_v1"));
            init();
            REQUIRE(ph_updates == 3 && cathode_updates == 2);
        } else if (scenario == "queue_wait") {
            poll(1000);
            REQUIRE(fake::now == 1000000 && samples == 0);
            send("cal read\n");
            poll(1000);
            REQUIRE(fake::now == 1000000 && samples == 1 && !busy());
        } else if (scenario == "calibration_inputs") {
            send("cal anode 1322 2032\ncal ec 0.5 1.0\ncal turb nan 2000\n");
            REQUIRE(!busy() && fake::records.empty());
            send("cal turb 0 1234\n");
            poll();
            REQUIRE(fake::records.count("turb_ref_v1") == 1 && ph_updates == 0 && cathode_updates == 0);
            send("cal show\n");
            poll();
            REQUIRE(fake::output.find("turb_ref_v1: 0.00000 1234.00000") != std::string::npos);
        } else if (scenario == "storage_failure") {
            fake::commit_ok = false;
            send("cal cathode 1460 2070\n");
            poll();
            REQUIRE(cathode_updates == 0 && !fake::records.count("cathode_ph_v1") && !busy());
        } else if (scenario == "stream") {
            REQUIRE(!streaming());
            send("stream on\n");
            REQUIRE(streaming());
            send("stream off\n");
            REQUIRE(!streaming());
            REQUIRE(fake::output.find("Sensor streaming ON") != std::string::npos);
        } else if (scenario == "ownership") {
            send("pump inlet 90 10\n");
            send("cal read\n");
            poll();
            REQUIRE(samples == 0);
            app::command(app::state_machine::Event::FaultDetected);
            poll_input();
            REQUIRE(outputs[0] == 0);
            send("pump inlet 90 10\n");
            REQUIRE(outputs[0] == 0);
        } else if (scenario == "web_timing") {
            using namespace app::manual_pumps;
            constexpr std::uint32_t browser = 42;
            fake::connected = false;
            poll_input();
            const auto generation = start_generation();
            REQUIRE(std::string_view(start_web("all", 70, 30, browser, generation, false)) == "Timed run started");
            REQUIRE(std::abs(outputs[0] - 83.96662f) < 0.001f && outputs[1] == 65 && outputs[2] == 42);
            fake::now = 2000000;
            poll_input();
            REQUIRE(std::abs(outputs[0] - 83.96662f) < 0.001f);
            REQUIRE(!renew_web(browser + 1));
            REQUIRE(renew_web(browser));
            fake::now = 6000000;
            REQUIRE(!renew_web(browser));
            poll_input();
            const std::array<float, 3> off{};
            REQUIRE(outputs == off);
            REQUIRE(std::string_view(start_web("inlet", 70, 1, browser, generation, false)).substr(0, 5) == "ERROR");
            REQUIRE(std::string_view(start_web("outlet1", 49, 1, browser, start_generation(), false)) == "Timed run started");
            REQUIRE(outputs[1] == 65);
            fake::now = 7000000;
            poll_input();
            REQUIRE(outputs == off);
        } else if (scenario == "web_inlet_calibration") {
            using namespace app::manual_pumps;
            const auto run = [](std::string_view pump, float flow) {
                return std::string_view(start_web(pump, flow, 5, 42, start_generation(), false));
            };
            REQUIRE(run("inlet", 38.4f).substr(0, 5) == "ERROR");
            REQUIRE(run("inlet", 96.7f).substr(0, 5) == "ERROR");
            REQUIRE(run("all", 97.0f).substr(0, 5) == "ERROR");
            REQUIRE(starts == 0);
            REQUIRE(run("inlet", 38.47482f) == "Timed run started");
            REQUIRE(std::abs(outputs[0] - 65.0f) < 0.001f);
            stop_web("all");
            REQUIRE(run("inlet", 96.64972f) == "Timed run started");
            REQUIRE(std::abs(outputs[0] - 100.0f) < 0.001f);
            REQUIRE(outputs[1] == 0 && outputs[2] == 0);
            stop_web("all");
            REQUIRE(run("all", 90.0f) == "Timed run started");
            REQUIRE(std::abs(outputs[1] - 83.57143f) < 0.001f);
            REQUIRE(std::abs(outputs[2] - 54.0f) < 0.001f);
        } else if (scenario == "web_calibration") {
            using namespace app::calibration;
            std::uint32_t ticket = 0;
            REQUIRE(submit({Action::Read}, &ticket) == nullptr && ticket != 0 && calibration_active());
            REQUIRE(samples == 0);
            send("pump inlet 90 1\n");
            REQUIRE(starts == 0);
            poll();
            const auto result = last_calibration();
            REQUIRE(result.ticket == ticket && result.has_sample && samples == 1 && !calibration_active());
            REQUIRE(submit({Action::CathodePh, 1460, 2070}, &ticket) == nullptr);
            poll();
            REQUIRE(last_calibration().ticket == ticket && cathode_updates == 1 && fake::records.count("cathode_ph_v1") == 1);
        } else if (scenario == "pump_calibration_log") {
            using namespace app::calibration;
            namespace log = app::pump_calibration;
            using system_config::Pump;
            std::uint32_t ticket = 0;
            log::Log history;
            const auto save = [&](Pump pump, float duty, float flow) {
                REQUIRE(submit({Action::PumpPoint, duty, flow, pump}, &ticket) == nullptr);
                poll();
                REQUIRE(last_calibration().ticket == ticket);
            };
            for (std::size_t i = 0; i <= log::capacity; ++i)
                save(i % 2 ? Pump::Outlet1 : Pump::Outlet2, 42.0f, static_cast<float>(i));
            log::snapshot(history);
            REQUIRE(history.size() == log::capacity);
            REQUIRE(history.sequence(0) == 2 && history.oldest(0).pump == Pump::Outlet1);
            REQUIRE(history.oldest(history.size() - 1).flow_ml_min == log::capacity);
            REQUIRE(fake::records.count("pump_log_v1") == 1);
            const auto stored = fake::records.at("pump_log_v1");
            fake::records.erase("pump_log_v1");
            app::calibration_console::init();
            log::snapshot(history);
            REQUIRE(history.size() == 0);
            fake::records["pump_log_v1"] = stored;
            app::calibration_console::init();
            log::snapshot(history);
            REQUIRE(history.sequence(0) == 2 && history.oldest(0).duty_percent == 42.0f);
            fake::commit_ok = false;
            save(Pump::Inlet, 90.0f, 70.0f);
            log::snapshot(history);
            REQUIRE(history.total == log::capacity + 1);
            REQUIRE(std::string_view(last_calibration().message).substr(0, 5) == "ERROR");
        } else if (scenario == "pump_calibration_run") {
            using namespace app::manual_pumps;
            REQUIRE(std::string_view(start_pwm_web("outlet2", 57.0f, 2, 73, start_generation(), false)) ==
                    "Timed run started");
            REQUIRE(outputs[0] == 0 && outputs[1] == 0 && outputs[2] == 57.0f);
            REQUIRE(submit({app::calibration::Action::PumpPoint, 57.0f, 39.1f, system_config::Pump::Outlet2}) != nullptr);
            fake::now = 2000000;
            poll_input();
            REQUIRE(outputs[2] == 0);
            REQUIRE(submit({app::calibration::Action::PumpPoint, 57.0f, 39.1f, system_config::Pump::Outlet2}) == nullptr);
            poll();
            REQUIRE(fake::records.count("pump_log_v1") == 1);
        } else if (scenario == "pump_failure") {
            write_ok = false;
            send("pump inlet 90 1\n");
            REQUIRE(app::reactor_state() == app::state_machine::State::Fault);
            write_ok = true;
            send("pump inlet 90 1\n");
            REQUIRE(outputs[0] == 0);
        } else
            REQUIRE(false);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
