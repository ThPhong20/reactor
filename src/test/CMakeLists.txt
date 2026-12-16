cmake_minimum_required(VERSION 3.22)
project(reactor_host_tests LANGUAGES CXX)

enable_testing()
add_executable(timed_pump_test timed_pump_test.cpp
    ../application/hardware_test/controller.cpp ../common/system_config.cpp)
target_include_directories(timed_pump_test PRIVATE ..)
target_compile_features(timed_pump_test PRIVATE cxx_std_17)
target_compile_options(timed_pump_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario unavailable invalid single write_failure preflight_stop_failure
        busy rollback stop_failure external_failure deadline_command stop)
    add_test(NAME timed_${scenario} COMMAND timed_pump_test ${scenario})
endforeach()

add_executable(state_machine_test state_machine_test.cpp ../application/state_machine/state_machine.cpp)
target_include_directories(state_machine_test PRIVATE ..)
target_compile_features(state_machine_test PRIVATE cxx_std_17)
target_compile_options(state_machine_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario happy guards timeout sensor_failure pump_failure power_failure
        shutdown_failure reset init_failure stop_from_prime external_fault
        prime_sensor_failure stale_running interlock_running stop_blocked invalid_running
        missing_outputs start_power_off_failure clock_rollback lost_pump_running)
    add_test(NAME fsm_${scenario} COMMAND state_machine_test ${scenario})
endforeach()
add_executable(pump_control_test
    pump_control_test.cpp
    ../application/pump_manager/pump_manager.cpp
    ../driver/pump_pwm/pump_pwm.cpp
    ../common/system_config.cpp
)
target_include_directories(pump_control_test PRIVATE ..)
target_compile_features(pump_control_test PRIVATE cxx_std_17)
target_compile_options(pump_control_test PRIVATE -Wall -Wextra -Werror)

foreach(scenario healthy timer_failure init_failure_0 init_failure_1 init_failure_2
        write_failure_0 write_failure_1 write_failure_2 stop_failure reinit duplicate_pins)
    add_test(NAME pump_${scenario} COMMAND pump_control_test ${scenario})
endforeach()

# System integration simulation: real application loop, virtual peripheral HALs.
add_executable(system_simulation
    system_simulation.cpp
    ../application/app.cpp
    ../application/state_machine/state_machine.cpp
    ../application/scheduler/scheduler.cpp
    ../application/sensor_manager/sensor_manager.cpp
    ../application/pump_manager/pump_manager.cpp
    ../application/data_store/data_store.cpp
    ../application/display_manager/display_manager.cpp
    ../application/telemetry/telemetry.cpp
    ../driver/ph/ph.cpp
    ../driver/ec/ec.cpp
    ../driver/turbidity/turbidity.cpp
    ../application/turbidity_manager/turbidity_manager.cpp
    ../driver/pump_pwm/pump_pwm.cpp
    ../driver/tft/tft.cpp
    ../common/system_config.cpp
)
target_include_directories(system_simulation PRIVATE ..)
target_compile_features(system_simulation PRIVATE cxx_std_17)
target_compile_options(system_simulation PRIVATE -Wall -Wextra -Werror)
foreach(scenario normal faults slow_sensor)
    add_test(NAME simulation_${scenario}
        COMMAND system_simulation ${scenario} ${CMAKE_CURRENT_BINARY_DIR}/simulation/${scenario})
endforeach()

add_executable(sensor_test
    sensor_test.cpp
    ../application/sensor_manager/sensor_manager.cpp
    ../application/telemetry/telemetry.cpp
    ../driver/ph/ph.cpp
    ../driver/ec/ec.cpp
    ../driver/turbidity/turbidity.cpp
    ../application/turbidity_manager/turbidity_manager.cpp
    ../common/system_config.cpp
)
target_include_directories(sensor_test PRIVATE ..)
target_compile_features(sensor_test PRIVATE cxx_std_17)
target_compile_options(sensor_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario conversion calibration range_stability temperature invalid_readings partial_init pin_conflict telemetry invalid_output)
    add_test(NAME sensor_${scenario} COMMAND sensor_test ${scenario})
endforeach()

add_executable(display_test
    display_test.cpp
    ../application/data_store/data_store.cpp
    ../application/display_manager/display_manager.cpp
    ../driver/tft/tft.cpp
    ../common/system_config.cpp
)
target_include_directories(display_test PRIVATE ..)
target_compile_features(display_test PRIVATE cxx_std_17)
target_compile_options(display_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario storage format pins init_failure transfer_failure enable_failure render)
    add_test(NAME display_${scenario} COMMAND display_test ${scenario})
endforeach()

add_executable(hardware_session_test hardware_session_test.cpp
    ../application/hardware_test/session.cpp
    ../application/hardware_test/controller.cpp ../common/system_config.cpp)
target_include_directories(hardware_session_test PRIVATE ..)
target_compile_features(hardware_session_test PRIVATE cxx_std_17)
target_compile_options(hardware_session_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario missing invalid_start future fresh invalid_running stale pump_only)
    add_test(NAME hardware_${scenario} COMMAND hardware_session_test ${scenario})
endforeach()

add_executable(turbidity_test turbidity_test.cpp ../driver/turbidity/turbidity.cpp
    ../application/turbidity_manager/turbidity_manager.cpp
    ../application/display_manager/display_manager.cpp ../common/system_config.cpp)
target_include_directories(turbidity_test PRIVATE ..)
target_compile_features(turbidity_test PRIVATE cxx_std_17)
target_compile_options(turbidity_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario disabled divider errors voltage)
    add_test(NAME turbidity_${scenario} COMMAND turbidity_test ${scenario})
endforeach()

# Exercise the production normal console with bounded, deterministic SDK adapters.
add_executable(calibration_console_test calibration_console_test.cpp
    ../application/app.cpp ../application/state_machine/state_machine.cpp
    ../application/data_store/data_store.cpp ../application/telemetry/telemetry.cpp
    ../common/system_config.cpp
    ../application/calibration_console/calibration_console.cpp
    ../application/calibration_console/manual_pumps.cpp
    ../application/calibration_console/calibration.cpp
    ../application/pump_calibration/log.cpp
    ../driver/serial/serial.cpp ../hal/serial/serial.cpp)
target_compile_definitions(calibration_console_test PRIVATE ESP_PLATFORM=1)
target_include_directories(calibration_console_test PRIVATE console_fakes ..)
target_compile_features(calibration_console_test PRIVATE cxx_std_17)
target_compile_options(calibration_console_test PRIVATE -Wall -Wextra -Werror)
foreach(scenario timers stop fsm_stop disconnect expiry invalid calibration calibration_inputs queue_wait storage_failure stream ownership pump_failure web_timing web_calibration pump_calibration_log pump_calibration_run)
    add_test(NAME console_${scenario} COMMAND calibration_console_test ${scenario})
endforeach()

add_executable(ph_ec_reference_test ph_ec_reference_test.cpp
    ../driver/ph/ph.cpp ../driver/ec/ec.cpp)
target_include_directories(ph_ec_reference_test PRIVATE ..)
target_compile_features(ph_ec_reference_test PRIVATE cxx_std_17)
target_compile_options(ph_ec_reference_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME ph_ec_reference COMMAND ph_ec_reference_test)
