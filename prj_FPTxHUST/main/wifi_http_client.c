#include "wifi_http_client.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "app_config.h"
#include "can_processor.h"

static const char *TAG = "WIFI_HTTP";

#define WIFI_CONNECTED_BIT BIT0

static EventGroupHandle_t s_wifi_events = NULL;
static volatile bool      s_connected   = false;

typedef struct {
    char   buf[256];
    size_t len;
} http_resp_ctx_t;

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        if (s_wifi_events != NULL) {
            xEventGroupClearBits(s_wifi_events, WIFI_CONNECTED_BIT);
        }
        ESP_LOGW(TAG, "Mat ket noi Wi-Fi, dang ket noi lai...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        s_connected = true;
        if (s_wifi_events != NULL) {
            xEventGroupSetBits(s_wifi_events, WIFI_CONNECTED_BIT);
        }
        ESP_LOGI(TAG, "Da ket noi Wi-Fi! IP: " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

esp_err_t wifi_client_init_and_start(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_wifi_events = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {0};
    snprintf((char *)wifi_config.sta.ssid, sizeof(wifi_config.sta.ssid), "%s", APP_WIFI_SSID);
    snprintf((char *)wifi_config.sta.password, sizeof(wifi_config.sta.password), "%s", APP_WIFI_PASSWORD);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Wi-Fi STA da khoi dong, ket noi toi \"%s\"...", APP_WIFI_SSID);
    return ESP_OK;
}

bool wifi_client_is_connected(void)
{
    return s_connected;
}

int wifi_client_get_rssi(void)
{
    if (!s_connected) {
        return -127;
    }
    wifi_ap_record_t ap_info;
    memset(&ap_info, 0, sizeof(ap_info));
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        return (int)ap_info.rssi;
    }
    return -127;
}

static bool extract_json_float(const char *json, const char *key, float *out_val)
{
    const char *pos = strstr(json, key);
    if (pos == NULL) {
        return false;
    }
    const char *colon = strchr(pos, ':');
    if (colon == NULL) {
        return false;
    }
    char *endptr = NULL;
    float val    = strtof(colon + 1, &endptr);
    if (endptr == colon + 1) {
        return false;
    }
    *out_val = val;
    return true;
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data != NULL && evt->data_len > 0) {
        http_resp_ctx_t *ctx = (http_resp_ctx_t *)evt->user_data;
        size_t avail = sizeof(ctx->buf) - 1U - ctx->len;
        size_t copy  = ((size_t)evt->data_len < avail) ? (size_t)evt->data_len : avail;
        if (copy > 0U) {
            memcpy(ctx->buf + ctx->len, evt->data, copy);
            ctx->len += copy;
            ctx->buf[ctx->len] = '\0';
        }
    }
    return ESP_OK;
}

esp_err_t http_client_post_json(const char *endpoint_path, const char *json_body)
{
    if (!s_connected || endpoint_path == NULL || json_body == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    char url[192];
    snprintf(url, sizeof(url), "http://%s:%d%s", APP_SERVER_HOST, APP_SERVER_PORT, endpoint_path);

    http_resp_ctx_t resp = {0};

    esp_http_client_config_t config = {
        .url           = url,
        .method        = HTTP_METHOD_POST,
        .timeout_ms    = 3000,
        .event_handler = http_event_handler,
        .user_data     = &resp,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_body, (int)strlen(json_body));

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        int status = esp_http_client_get_status_code(client);
        if (status >= 200 && status < 300) {
            float warn_c = 0.0f, crit_c = 0.0f, emerg_c = 0.0f;
            if (extract_json_float(resp.buf, "\"warning_threshold\"", &warn_c) &&
                extract_json_float(resp.buf, "\"critical_threshold\"", &crit_c) &&
                extract_json_float(resp.buf, "\"emergency_threshold\"", &emerg_c)) {
                can_processor_set_thresholds(warn_c, crit_c, emerg_c);
            }
        } else {
            ESP_LOGW(TAG, "POST %s tra ve HTTP %d: %s", endpoint_path, status, resp.buf);
            err = ESP_FAIL;
        }
    } else {
        ESP_LOGW(TAG, "Loi gui POST %s: %s", url, esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    return err;
}
