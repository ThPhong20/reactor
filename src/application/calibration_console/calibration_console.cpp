#include "application/calibration_console/calibration_console.h"

#include "application/app.h"
#include "application/calibration_console/calibration.h"
#include "application/calibration_console/manual_pumps.h"
#include "driver/serial/serial.h"
#include "application/scheduler/scheduler.h"
#include "hal/serial/serial.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace app::calibration_console
{
namespace
{
using drivers::serial::write_line;
constexpr int poll_interval_ms = 20;
constexpr int64_t input_timeout_us = 5000000;
QueueHandle_t requests = nullptr;
std::atomic<bool> stream_enabled{false};
std::atomic<bool> calibration_pending{false};
bool usb_ready = false;

// Only the USB task edits the input line. Invalid or expired lines consume through Enter.
char line[128];
std::size_t used = 0;
bool discard = false;
bool connected = false;
int64_t last_input_us = 0;

// Reserve sensor ownership until the monitoring task finishes the request.
void queue_calibration(const Arguments& args)
{
    calibration::Request request;
    if (const char* error = calibration::parse(args, request)) {
        write_line(error);
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(app::control_mutex());
    if (app::reactor_state() != state_machine::State::Idle || busy()) {
        write_line("ERROR: calibration requires IDLE, stopped pumps and no pending request");
        return;
    }
    calibration_pending = true;
    if (xQueueSend(requests, &request, 0) != pdTRUE) {
        calibration_pending = false;
        write_line("ERROR: calibration queue unavailable");
    }
}

// Parse the line once. Pump writes share the FSM lock and sensor work goes through the queue.
void dispatch()
{
    Arguments args;
    if (!args.parse(line)) {
        write_line("ERROR: too many arguments");
    } else if (!args.count) {
        return;
    } else if (args[0] == "cal") {
        queue_calibration(args);
    } else if (args[0] == "pump") {
        std::lock_guard<std::recursive_mutex> lock(app::control_mutex());
        manual_pumps::command(args, calibration_pending.load());
    } else if (args[0] == "stream" && args.count == 2) {
        if (args[1] != "on" && args[1] != "off") {
            write_line("Use stream on or stream off");
            return;
        }
        stream_enabled = args[1] == "on";
        write_line(stream_enabled ? "Sensor streaming ON" : "Sensor streaming OFF; sampling and TFT continue");
    } else if (args[0] == "help" && args.count == 1) {
        write_line(
            "pump inlet|outlet1|outlet2 DUTY SECONDS | pump NAME stop | pump stop | pump status | ! stops all");
        write_line("stream on/off | cal read | cal ph V7_mV V4_mV | cal ec Klow Khigh | cal turb NTU board_mV "
                   "| cal show");
    } else {
        write_line("Use help for calibration and pump commands");
    }
}

// Echo printable input and only dispatch complete lines.
void accept(char c)
{
    if (c == '\r' || c == '\n') {
        hal::serial::write("\r\n", 2);
        if (!discard && used) {
            line[used] = '\0';
            dispatch();
        }
        used = 0;
        discard = false;
    } else if (discard) {
        return;
    } else if (c == '\b' || c == 127) {
        if (used) {
            --used;
            hal::serial::write("\b \b", 3);
        }
    } else if ((c < 32 && c != '\t') || c > 126 || used + 1 >= sizeof(line)) {
        used = 0;
        discard = true;
        write_line("ERROR: invalid/long line; press Enter");
    } else {
        line[used++] = c;
        hal::serial::write(&c, 1);
    }
}

// Keep USB and timed pump stops runnable while the monitor waits on ADC, NVS or SPI.
void console_task(void*)
{
    TickType_t wake = xTaskGetTickCount();
    while (true) {
        poll_input();
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(poll_interval_ms));
    }
}
} // namespace

void init()
{
    usb_ready = hal::serial::init();
    calibration::init();
    if (usb_ready)
        write_line("Native USB console ready; streaming OFF; type help, then Enter");
}

void start()
{
    if (!usb_ready)
        return;
    requests = xQueueCreate(1, sizeof(calibration::Request));
    if (!requests) {
        write_line("ERROR: calibration queue unavailable; serial control disabled");
    } else if (xTaskCreate(console_task, "serial_control", 4096, nullptr, 3, nullptr) != pdPASS) {
        vQueueDelete(requests);
        requests = nullptr;
        write_line("ERROR: serial control task unavailable");
    }
}

bool streaming() { return stream_enabled.load(); }

bool busy() { return manual_pumps::active() || calibration_pending.load(); }

void poll_input()
{
    if (!usb_ready || !requests)
        return;
    const bool present = hal::serial::connected();
    {
        std::lock_guard<std::recursive_mutex> lock(app::control_mutex());
        manual_pumps::tick(present);
    }
    if (present != connected) {
        connected = present;
        used = 0;
        discard = false;
        hal::serial::discard_input();
        return;
    }
    if (!present)
        return;

    const auto now = esp_timer_get_time();
    if (used && now - last_input_us >= input_timeout_us) {
        used = 0;
        discard = true;
    }
    char bytes[128];
    const int count = hal::serial::read(bytes, sizeof(bytes));
    if (count <= 0)
        return;
    last_input_us = now;

    // A STOP anywhere in this read cancels earlier starts pasted in the same batch.
    if (std::memchr(bytes, '!', count)) {
        manual_pumps::request_stop();
        used = 0;
        discard = true;
        hal::serial::discard_input();
        return;
    }
    for (int i = 0; i < count; ++i)
        accept(bytes[i]);
}

void poll(int wait_ms)
{
    if (!requests) {
        if (wait_ms > 0)
            scheduler::wait_for_next_tick(wait_ms);
        return;
    }
    // Round short waits up to one tick so the monitoring task yields near its deadline.
    const TickType_t ticks = wait_ms > 0 ? std::max<TickType_t>(1, pdMS_TO_TICKS(wait_ms)) : 0;
    calibration::Request request;
    if (xQueueReceive(requests, &request, ticks) != pdTRUE)
        return;
    // The reservation blocks START through completion, even while NVS or ADC is slow.
    if (app::reactor_state() == state_machine::State::Idle)
        calibration::execute(request);
    else
        write_line("ERROR: calibration requires IDLE");
    calibration_pending = false;
}
} // namespace app::calibration_console
