#include "application/pump_calibration/log.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>

namespace app::pump_calibration {
namespace {
constexpr char key[] = "pump_log_v1";
Log saved;
std::mutex saved_mutex;

bool valid(Point point)
{
    return static_cast<std::size_t>(point.pump) < pump_names.size() &&
        std::isfinite(point.duty_percent) && point.duty_percent >= 0 && point.duty_percent <= 100 &&
        std::isfinite(point.flow_ml_min) && point.flow_ml_min >= 0;
}
} // namespace

std::size_t Log::size() const { return std::min<std::size_t>(total, capacity); }

std::uint32_t Log::sequence(std::size_t index) const
{
    return total - static_cast<std::uint32_t>(size() - index) + 1;
}

const Point& Log::oldest(std::size_t index) const
{
    return points[(sequence(index) - 1) % capacity];
}

void load(nvs_handle_t storage)
{
    std::lock_guard<std::mutex> lock(saved_mutex);
    std::size_t bytes = sizeof(saved);
    if (nvs_get_blob(storage, key, &saved, &bytes) != ESP_OK || bytes != sizeof(saved)) {
        saved = {};
        return;
    }
    for (std::size_t i = 0; i < saved.size(); ++i) {
        if (!valid(saved.oldest(i))) {
            saved = {};
            return;
        }
    }
}

void snapshot(Log& out)
{
    std::lock_guard<std::mutex> lock(saved_mutex);
    out = saved;
}

const char* append(nvs_handle_t storage, Point point)
{
    if (!valid(point)) return "ERROR: invalid pump calibration point";
    // Only the monitor writes. Readers can export the last committed copy while flash is busy.
    static Log next;
    snapshot(next);
    if (next.total == std::numeric_limits<std::uint32_t>::max())
        return "ERROR: pump calibration sequence exhausted";
    next.points[next.total % capacity] = point;
    ++next.total;
    if (nvs_set_blob(storage, key, &next, sizeof(next)) != ESP_OK || nvs_commit(storage) != ESP_OK)
        return "ERROR: pump calibration point could not be saved";
    std::lock_guard<std::mutex> lock(saved_mutex);
    saved = next;
    return "Pump calibration point saved";
}
} // namespace app::pump_calibration
