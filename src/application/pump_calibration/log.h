#pragma once

#include "common/system_config.h"
#include "nvs.h"

#include <cstdint>
#include <string_view>

namespace app::pump_calibration {

inline constexpr std::array<std::string_view, system_config::pump_count> pump_names{
    "inlet", "outlet1", "outlet2"
};
inline constexpr std::size_t capacity = 120;

struct Point {
    system_config::Pump pump{};
    float duty_percent = 0;
    float flow_ml_min = 0;
};

struct Log {
    std::uint32_t total = 0;
    std::array<Point, capacity> points{};
    std::size_t size() const;
    const Point& oldest(std::size_t index) const;
    std::uint32_t sequence(std::size_t index) const;
};

// Boot loads the record before control tasks start. Appends run on the monitor.
void load(nvs_handle_t storage);
const char* append(nvs_handle_t storage, Point point);
void snapshot(Log& out);

} // namespace app::pump_calibration
