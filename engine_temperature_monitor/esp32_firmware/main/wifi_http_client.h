#ifndef WIFI_HTTP_CLIENT_H
#define WIFI_HTTP_CLIENT_H

#include <stdbool.h>
#include "esp_err.h"

esp_err_t wifi_client_init_and_start(void);

bool wifi_client_is_connected(void);

int wifi_client_get_rssi(void);

esp_err_t http_client_post_json(const char *endpoint_path, const char *json_body);

#endif /* WIFI_HTTP_CLIENT_H */
