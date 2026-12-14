#pragma once

#include "esp_http_server.h"

namespace app::web_dashboard {

// Register the page, browser scripts, and read-only sensor endpoints.
esp_err_t start_http(httpd_handle_t& server);

} // namespace app::web_dashboard
