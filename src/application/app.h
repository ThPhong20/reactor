#pragma once
#include <mutex>
#include "application/data_store/data_store.h"
#include "application/state_machine/state_machine.h"

namespace app {

// Serialize FSM transitions and manual PWM changes; never hold during sensor/TFT I/O.
std::recursive_mutex& control_mutex();

// Call once at boot, from the application task; initialize with pump outputs off.
void init();
// Handle an FSM command under the shared control lock.
bool command(state_machine::Event event);
// Return a synchronized copy of the current reactor state.
state_machine::State reactor_state();
// Copy readings under the control lock so network I/O can run after releasing it.
using HistorySnapshot = std::array<sensor_data::Record, data_store::Store::capacity>;
bool latest_reading(sensor_data::Record& out, state_machine::State& state);
std::size_t copy_history(HistorySnapshot& out);
// Continuously sample, store, evaluate the FSM, and update outputs.
[[noreturn]] void run();

} // namespace app
