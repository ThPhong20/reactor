# Register the union of dependencies for ESP-IDF's early requirements pass.
# Only the selected entry point is called; test-specific sources are conditional.
if(REACTOR_HARDWARE_TEST)
    set(image_sources
        "../src/application/hardware_test/controller.cpp"
        "../src/application/hardware_test/session.cpp"
        "../src/application/hardware_test/hardware_test.cpp")
else()
    set(image_sources
        "../src/application/app.cpp"
        "../src/application/calibration_console/calibration_console.cpp"
        "../src/application/calibration_console/manual_pumps.cpp"
        "../src/application/calibration_console/calibration.cpp"
        "../src/application/pump_calibration/log.cpp"
        "../src/application/state_machine/state_machine.cpp"
        "../src/application/telemetry/telemetry.cpp"
        "../src/application/scheduler/scheduler.cpp")
endif()

idf_component_register(
    SRCS
        ${image_sources}
        "../src/main.cpp"
        "../src/application/data_store/data_store.cpp"
        "../src/application/display_manager/display_manager.cpp"
        "../src/common/system_config.cpp"
        "../src/application/sensor_manager/sensor_manager.cpp"
        "../src/application/pump_manager/pump_manager.cpp"
        "../src/driver/pump_pwm/pump_pwm.cpp"
        "../src/driver/ph/ph.cpp"
        "../src/driver/ec/ec.cpp"
        "../src/driver/turbidity/turbidity.cpp"
        "../src/application/turbidity_manager/turbidity_manager.cpp"
        "../src/driver/serial/serial.cpp"
        "../src/driver/tft/tft.cpp"
        "../src/hal/timers_watchdog/timers_watchdog.cpp"
        "../src/hal/pwm/pwm.cpp"
        "../src/hal/adc/adc.cpp"
        "../src/hal/serial/serial.cpp"
        "../src/hal/lcd/lcd.cpp"
    INCLUDE_DIRS "../src"
    PRIV_REQUIRES
        esp_wifi
        esp_event
        esp_netif
        esp_http_server
        nvs_flash
        esp_adc
        esp_lcd
        esp_driver_spi
        heap
        esp_driver_gpio
        esp_driver_ledc
        esp_driver_usb_serial_jtag
        esp_timer
        esp_system
        freertos
        log
)

if(REACTOR_HARDWARE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE REACTOR_HARDWARE_TEST=1)
endif()

if(CONFIG_REACTOR_WEB_DASHBOARD AND NOT REACTOR_HARDWARE_TEST)
    set(web_dir "${CMAKE_CURRENT_SOURCE_DIR}/../src/application/web_dashboard")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE REACTOR_WEB_ENABLED=1)
    target_sources(${COMPONENT_LIB} PRIVATE "${web_dir}/dashboard.cpp" "${web_dir}/http.cpp" "${web_dir}/control.cpp")
    foreach(asset dashboard.html dashboard.js control.html control.js)
        target_add_binary_data(${COMPONENT_LIB} "${web_dir}/${asset}" TEXT)
    endforeach()
endif()
