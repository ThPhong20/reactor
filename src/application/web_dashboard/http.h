#pragma once

#include "esp_http_server.h"
#include "common/sensor_data.h"

namespace app::web_dashboard {

// Register the page, browser scripts, and read-only sensor endpoints.
esp_err_t start_http(httpd_handle_t& server);
esp_err_t control_request(httpd_req_t* request);
const char* sensor_status_text(const sensor_data::Reading& reading);

} // namespace app::web_dashboard
